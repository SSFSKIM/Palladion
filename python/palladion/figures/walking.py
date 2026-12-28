"""A solid figure that walks: `self.play(P.Walk(girl, to=door))`.

The steps are those of the drawn figures (`rig.walk` for two legs, `rig.paces` for four and more), worked out from the side for legs as long as
these. Here they get what a picture from the side has not: a way over the ground, straight or curved, with the turns before and after it; the feet
beside one another, each put down where it stays, turned to where it goes; the weight from one leg to the other; hips and shoulders that turn and
tilt against each other; and arms that swing where a pose lets them hang.

As there, all of it is a function of `q`, the steps taken so far, worked out once in numpy as one table. The walk moves the figure's own node over
the ground, and tells the body where its feet are against that; when it has stopped, nothing of it is left but the figure's new place."""

from __future__ import annotations

import dataclasses
import functools
import math
import zlib
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.mobject.handle import Mobject
from palladion.rate import linear
from palladion.rig import acting
from palladion.rig import walk as G
from palladion.rig.paces import LATE, PACES, Going, Paces, as_fast
from palladion.rig.paces import Legs as Pairs
from palladion.rig.reads import now
from palladion.rig.skeleton import Skeleton, _list
from palladion.rig.walk import blurred as _blurred
from palladion.timeline.animation import Animation, Change, Parallel, Sequential
from palladion.timeline.rests import GoesOn

from . import going
from . import turns as T
from .words import Goal

SIDES = ("left", "right")
#: Rows a second of a walk's table.
RATE = 120
SITS = "{!r} sits while it is to walk: have it stand up first, `P.Act(..., {{1.0: {{\"hips\": {{\"at\": None}}}}}})`, and sit down once it has come"
#: The farthest that a figure on two legs turns within a step that takes it somewhere, and in a step on the spot, in radians.
ALONG, ON_SPOT = .8, 1.0
#: The farthest that it turns in the first two steps of a way instead.
SETS_OUT = 1.25
#: How much nearer to its middle line a foot is put down in a long step than where it stands.
NARROW = .5
#: How far the hips go over to the leg that carries them, as a share of its way aside, and by how much they hang on the other side, in radians.
OVER, HANGS = .75, .055
#: How far the head nods after the body as that goes up and down, in radians for each leg's length in a step.
NODS = 4.0
#: And at most, however hard a body comes down whose hind legs are shorter than its stride asks.
NODS_MOST = .22
#: What a body does in a step that turns it where it stands: it goes down into the knee that carries it round, in legs, bows into the turn, in radians, and goes over that leg and hangs from it so much more.
DIPS, INTO, MORE_OVER = .040, .05, (.35, .9)
#: In how many steps' time a body on four legs begins to sink for a leg that will be at its longest.
SINKS_IN = .08
#: How much of a way of walking is left in a step on the spot.
STILL = {"swing": .35, "twist": .3, "lean": .3, "bounce": .45, "flex": .5, "lift": .8, "toes_up": .3, "pace": 1.2}
#: How much of a drawn figure's a walk has that is seen from everywhere: what reads as spring in a drawing is a march in the round.
SOLID = {"lift": .75, "bounce": .75}
#: How much of a drawn figure's swing an arm has that is seen from everywhere, and how much of its way forward: seen from the side a hand far before the body reaches for something.
ARMS, FORWARD = {"arm": 1.0, "elbow": .6, "hand": 1.5}, .7
#: How the hips go over a leg that carries: where in a step they are lowest and highest, how far a gait's `bounce` brings them below where they are as the foot
#: lands on a straight leg, and how far they keep from as high as that leg reaches, in legs.
LOWEST, HIGHEST, GIVES, KEEPS = .15, .54, .42, .003
#: The seconds in which one who stands brings the weight over the foot that stays, before the other leaves the ground.
READY = .28
#: How high the first foot comes, for its gait; and how far apart the feet are put down in a step on the spot, for how they stand.
FIRST, WIDER = .5, 1.3
#: By how much of itself the first step is shorter that goes straight to its side.
ASIDE = .55
#: How far the body falls forward as it sets out, in legs.
FALLS = .058
#: How far hips and chest go on as the feet have stopped, in legs and in radians.
ON, BOWED = .030, .045
#: By how many steps the chest is ahead of the hips in a turn, and how much of that shows.
TWISTS, AHEAD = .45, .45
#: How many steps after the last one's landing it has come to rest.
SETTLES = 1.6
#: What a room is left between a figure and a thing that it goes to, in legs, and to another figure.
ROOM, APART = .45, 1.15
#: And how far before the middle of its seat one stands who is to sit on it.
BEFORE = .46
#: How much further off it stops than that and turns, in legs, so that no knee is in the seat: with its back to it, it comes back the rest of the way as it turns.
CLEAR = .24
#: How far head and chest go round to look back at the seat, in radians, how far the head bows for it, and how far the eyes go on aside and down, of what they reach.
LOOKS_BACK = 1.15, .32, .30, (.95, -.6)
#: How many times its gait's stride a step may be, in a walk of one gait, and how long the one that arrives is against the others.
EVEN, ARRIVES = 1.06, .80
#: While one rises a walk may begin: as this much of it is on the seat at most, and by how many seconds later none.
RISES = .5, .45
#: The seconds in which one who sets out leaves what the walk before it left coming to rest.
LEFT = .35
#: So near its seat, in legs, one who has its back to it goes there backward.
NEAR = 1.3


class Leg(NamedTuple):
    name: str
    side: int  #: 0 left, 1 right
    top: np.ndarray
    end: np.ndarray
    long: float
    low: float  #: how high the ground is that it stands on
    heel: float  #: from under its end back to the heel, and forward to where it rolls off and to its tip
    ball: float
    tip: float


def legs_of(F) -> tuple:
    """What a figure (`figure.Figure`) stands on: its feet, and those of the limbs its card names that stand; as they are at rest."""
    B, c, out = F.rig.bones, F.card, []
    at = lambda b: np.asarray(B[b]["rest"], float)[:3, 3]  # noqa: E731
    ends = []
    if "foot" in c.body:
        for i, s in enumerate(SIDES):
            joints = [at(c.side(c.body[k], s)) for k in ("leg", "shin", "foot") if k in c.body]
            toes = at(c.side(c.body["toes"], s)) if "toes" in c.body else None
            ends.append((f"{s} foot", i, joints[0], joints[-1], sum(float(np.linalg.norm(b - a)) for a, b in zip(joints, joints[1:])), toes))
    for name, chain in F.chains.items():
        if chain.limb.stands and chain.limb.side:
            ends.append((name, SIDES.index(chain.limb.side), at(chain.limb.bones[0]), np.asarray(chain.end, float), chain.long, None))
    if not ends:
        return ()
    skin = F.points
    for name, i, top, end, long, toes in ends:
        apart = min((float(np.hypot(*(e[3] - end)[:2])) for e in ends if e[0] != name), default=2 * long)
        near = skin[(np.abs(skin[:, 0] - end[0]) < .5 * apart + 1e-9) & (np.abs(skin[:, 1] - end[1]) < .4 * long) & (skin[:, 2] < end[2] + .02 * long)]
        near = near if len(near) else end[None]
        tip, heel = float(end[1] - near[:, 1].min()), float(near[:, 1].max() - end[1])
        out.append(Leg(name, i, top, end, long, float(near[:, 2].min()), max(heel, .02 * long), float(end[1] - toes[1]) if toes is not None else .68 * max(tip, .02 * long), tip))
    return tuple(out)


def _pairs(legs) -> list:
    """The legs two and two, the hindmost first."""
    by: dict = {}
    for leg in legs:
        by.setdefault(leg.name.removeprefix(SIDES[leg.side]), []).append(leg)
    pairs = [sorted(two, key=lambda x: x.side) for two in by.values()]
    if not pairs or any(len(two) != 2 for two in pairs):
        raise ValueError("a figure walks on legs, or its card says in [goes] how else it gets along, by wheels, in hops, through the air: it names `leg` and `foot` in [body], or in [limbs] ones "
                         f"that stand, \"* front foot\" with `stands = true`; this one stands on {_list(leg.name for leg in legs) or 'nothing'}. `figure.animate.shift(...)` moves it as it is")
    return sorted(pairs, key=lambda two: -two[0].top[1])


def _knee(top, end, long):
    """Of a leg of two equal bones, seen from its right side: where its joint is, before it."""
    d = end - top
    half = math.hypot(*d) / 2
    out = math.sqrt(max((long / 2) ** 2 - half ** 2, (.004 * long) ** 2))
    n = np.array([-d[1], d[0]]) / (2 * half)
    return (top + end) / 2 + (n if n[0] > 0 else -n) * out


def _under_it(leg) -> np.ndarray:
    """From where a foot stands to under where its leg hangs."""
    return np.array([0.0, leg.top[1] - leg.end[1], 0.0])


def _rolls(leg) -> float:
    """How far a foot rolls off over its toes: one that is put down out at the side of its body, as a gecko's, whose toes go out all round, is lifted as it lies."""
    aside = abs(leg.end[0] - leg.top[0]) / max(leg.top[2] - leg.end[2], 1e-9)
    return float(1.0 - G._smooth((aside - .5) / .4))


def from_the_side(F, legs):
    """The figure's legs and back as a drawn one's that looks to the right: forward is x there, and up y."""
    B, c = F.rig.bones, F.card
    flat = lambda p: np.array([-p[1], p[2]])  # noqa: E731
    pairs = _pairs(legs)
    hips = flat(np.asarray(B[c.body["hips"]]["rest"], float)[:3, 3]) if "hips" in c.body else flat(sum(x.top for x in pairs[0]) / 2) + (0, .02)
    joints, chains, sides = {"hips": hips}, {}, []
    own = "stride" in c.data
    high = flat(np.asarray(B[c.body["chest"]]["rest"], float)[:3, 3]) if "chest" in c.body else hips + (0, .5 * pairs[0][0].long)
    if len(pairs) == 1:
        joints |= {"chest": high, "head": high + (0, .4 * pairs[0][0].long)}
        chains["back"] = "hips chest head"
    else:
        joints |= {"chest": np.array([flat(pairs[-1][0].top)[0], high[1]]), "neck": np.array([flat(pairs[-1][0].top)[0] + .3 * pairs[-1][0].long, high[1]])}
        joints["head"] = joints["neck"] + (.3 * pairs[-1][0].long, 0)
        chains["back"] = "hips chest neck head"
    for k, two in enumerate(pairs):
        top, end, long = flat(sum(x.top for x in two) / 2), flat(sum(x.end + (_under_it(x) if own else 0.0) for x in two) / 2), sum(x.long for x in two) / 2
        long = max(long, 1.0005 * math.hypot(*(end - top)))
        name, on = f"leg {k}", "hips" if k < max(len(pairs) - 1, 1) else "chest"
        joints |= {f"hip{k}": top, f"knee{k}": _knee(top, end, long), f"foot{k}": end}
        low, ball = min(x.low for x in two), sum(x.ball for x in two) / 2
        joints[f"toes{k}"] = np.array([end[0] + (ball if len(pairs) == 1 else .9 * ball), low + (.35 * (end[1] - low) if len(pairs) == 1 else 0.0)])
        chains[name] = f"{on} hip{k} knee{k} foot{k} toes{k}"
        sides.append(name)
    skeleton = Skeleton({n: tuple(map(float, p)) for n, p in joints.items()}, chains, sides, profile="right")
    return skeleton, pairs


def _wrapped(a):
    return (a + math.pi) % (2 * math.pi) - math.pi


def _ahead(turn):
    """Which way a figure looks that is turned so far to its left from how it stands."""
    return np.stack([np.sin(turn), -np.cos(turn)], -1)


def _round(turn, p):
    c, s = np.cos(turn), np.sin(turn)
    return np.stack([c * p[..., 0] - s * p[..., 1], s * p[..., 0] + c * p[..., 1]], -1)


class Path:
    """A way over the ground, in the figure's own space as it stands at its start: a curve through points, or along them where they are `dense`."""

    def __init__(self, points, dense: bool = False):
        p = np.asarray(points, float)
        p = p[np.r_[True, np.hypot(*np.diff(p, axis=0).T) > 1e-9]]
        if len(p) == 2 or dense:
            at = p
        else:
            far = np.hypot(*np.diff(p, axis=0).T)
            ways = np.zeros_like(p)  # how it goes through each, for as long as the parts beside it are
            ways[1:-1] = (np.diff(p, axis=0)[:-1] / far[:-1, None] * far[1:, None] + np.diff(p, axis=0)[1:] / far[1:, None] * far[:-1, None]) / (far[:-1] + far[1:])[:, None]
            ways[0], ways[-1] = (p[1] - p[0]) / far[0], (p[-1] - p[-2]) / far[-1]
            ways[0], ways[-1] = 1.5 * ways[0] - .5 * ways[1], 1.5 * ways[-1] - .5 * ways[-2]
            u, at = np.linspace(0, 1, 200)[:, None], []
            for a, b, m, n, L in zip(p, p[1:], ways, ways[1:], far):
                at.append(a * (1 + 2 * u) * (1 - u) ** 2 + L * m * u * (1 - u) ** 2 + b * u * u * (3 - 2 * u) + L * n * u * u * (u - 1))
            at = np.concatenate(at)
            at = at[np.r_[True, np.hypot(*np.diff(at, axis=0).T) > 1e-9]]
        steps = np.diff(at, axis=0)
        self._at, self._s = at, np.r_[0.0, np.cumsum(np.hypot(*steps.T))]
        self.long = float(self._s[-1])
        #: How far along it the places are that it was made to go through, where that is known (`driven`), and how far to its left who comes to its end is turned.
        self.stations = self.comes_in = None
        turns = np.unwrap(np.arctan2(steps[:, 0], -steps[:, 1]))
        turns += _wrapped(turns[0]) - turns[0]
        self._turns, self._middles = turns, (self._s[1:] + self._s[:-1]) / 2

    def turn(self, s):
        """How far to its left who goes along it is turned."""
        return np.interp(s, self._middles, self._turns)

    def place(self, s):
        s = np.asarray(s, float)
        at = np.stack([np.interp(s, self._s, self._at[:, i]) for i in (0, 1)], -1)
        beyond = np.minimum(s, 0.0)[..., None] * _ahead(np.array(self._turns[0])) + np.maximum(s - self.long, 0.0)[..., None] * _ahead(np.array(self._turns[-1]))
        return at + beyond


class Backward(Path):
    """A way that one goes back along, through places given in the order in which it comes to them; `turns`: how far to its left it is turned at each. So far along it is below 0, as it is of any
    who goes backward."""

    def __init__(self, points, turns):
        super().__init__(points, dense=True)
        self._round = np.asarray(turns, float)

    def turn(self, s):
        return np.interp(-np.asarray(s, float), self._s, self._round)

    def place(self, s):
        return super().place(-np.asarray(s, float))


#: How narrow a bend may get, against the usual one, that spares a wheeled figure a detour, and how much longer a way may be before a narrower one is taken.
NARROWS, DETOUR = (1.0, .85, .7, .55), 1.25


def _bends(at, h: float, to, r: float, s: int, last=None, e: int = 1):
    """From a place, looking so far to one's left, round a bend of a radius to one side (`s`: 1 left, -1 right) and straight on to another place; where one is to look so far to
    one's left there, `last`, a number or many, by a bend to the side `e`. How long it is, how far it goes round, which way straight, and how far round the second bend; the
    first is infinite where there is none such."""
    side = lambda a: np.stack([np.cos(a), np.sin(a)], -1)  # noqa: E731  what is to the left of who is turned by a
    v = to - at - s * r * side(h) + (0 if last is None else e * r * side(last))
    far, lies = np.hypot(v[..., 0], v[..., 1]), s * r if last is None else (s - e) * r
    there = far >= abs(lies) + 1e-12
    a = np.arctan2(v[..., 0], -v[..., 1]) + np.arcsin(np.clip(lies / np.maximum(far, 1e-12), -1, 1))
    round_ = lambda a: np.where((a := a % (2 * math.pi)) > 2 * math.pi - 1e-6, 0.0, a)  # noqa: E731
    one, two = round_(s * (a - h)), 0 * a if last is None else round_(e * (last - a))
    return np.where(there, r * (one + two) + np.sqrt(np.maximum(far * far - lies * lies, 0.0)), np.inf), one, a, two


def _widest(at, h, to, R: float) -> float:
    """The radius of a bend from a place to another: as told, and less where that lies inside of it."""
    d = to - at
    across = abs(float(d @ (math.cos(h), math.sin(h))))
    return min(R, .45 * float(d @ d) / across) if across > 1e-9 else R


def _shortest(ways: list):
    """Of `(how long, the radius of its bends, ...)` the shortest one of the widest bends that spares no great detour."""
    least = min((w[0] for w in ways), default=np.inf)
    return min((w for w in ways if w[1] == max(v[1] for v in ways if v[0] <= DETOUR * least)), key=lambda w: w[0]) if least < np.inf else None


def driven(points, R: float, ends=None, narrows=(1.0,), by=None) -> Path:
    """The way of a body that can't turn where it stands: from where it is and looks through the points, round bends of a radius `R`, or less where the next place
    is too near for that, and straight between them; at last, where told, turned so far to its left. `narrows`: by how much the bends of the last piece may be narrower
    than `R`, so that it needn't go all round to come in as told. `by`: that piece's bends where they are known, `(radius, side, side)`."""
    side = lambda a: np.array([math.cos(a), math.sin(a)])  # noqa: E731
    points = [np.asarray(p, float) for p in points]
    at, h, out, comes = points[0], 0.0, [points[0]], [0]

    def bend(C, s, r, a, much):
        k = np.linspace(0, much, max(math.ceil(much / .04), 1) + 1)[1:]
        out.extend(C - s * r * side(a + s * v) for v in k)

    for i, to in enumerate(points[1:]):
        last = ends if i == len(points) - 2 else None
        r = _widest(at, h, to, R)
        kinds = [(r, s, 1) for s in (1, -1)] if last is None else [by] if by is not None else [(r * k, s, e) for k in narrows for s in (1, -1) for e in (1, -1)]
        best = _shortest([(float(way[0]), *kind, *map(float, way[1:])) for kind in kinds for way in [_bends(at, h, to, kind[0], kind[1], last, kind[2])]])
        if best is None:
            raise ValueError(f"the place {tuple(float(x) for x in to)} is too near for a figure that turns as it goes to come to it turned as it is to be")
        _, r, s, e, one, a, two = best
        bend(at + s * r * side(h), s, r, h, one)
        if last is not None:
            D = to + e * r * side(last)
            out.append(D - e * r * side(a))
            bend(D, e, r, a, two)
        out.append(to)
        comes.append(len(out) - 1)
        at, h = to, a if last is None else last
    path = Path(out, dense=True)
    path.stations, path.comes_in = np.r_[0.0, np.cumsum(np.hypot(*np.diff(out, axis=0).T))][comes], h
    return path


def _set_apart(way, waits: float, until: float) -> None:
    """Has a way (`Way`, `going.Way`) set out so much later, and its rows go on to a second after that at which it still stands."""
    ends = max(way.seconds + waits, until)
    at = np.linspace(0, ends, math.ceil(ends * RATE) + 1)
    way.rows = {n: np.interp(at - waits, way.times, v) for n, v in way.rows.items()}
    way.times, way.seconds, way.there = at, ends, way.there + waits


def _under(v, wide):
    """A height that stays under `v` and has none of its corners: a body sinks before a leg is at its longest, and not in the moment in which that foot comes down."""
    n = max(int(3 * wide), 1)
    low = np.lib.stride_tricks.sliding_window_view(np.pad(v, n, mode="edge"), 2 * n + 1).min(1)
    return _blurred(low, wide)


def _stride(F) -> float:
    """How long the strides on four legs are that a figure's own legs reach, against the usual ones: what its card says, `stride = .6`."""
    return F.card.data.get("stride", 1.0)


def _own_stride(F, gait):
    return gait.but(stride=_stride(F) * gait.stride) if isinstance(gait, Paces) else gait


class Way:
    """A walk of a figure `F`, in its own space as it stands at the start. `path`: the way, or None for a turn on the spot. `by`: how far along it, below 0 backward.
    `ends`: how far to its left it is turned at last. `seat`: where the seat is to which it turns its back there. `lies`: how far each foot has gone round with a look as it begins, `{leg: (x, y, turn)}`. `keeps`: how far it is to be along the way at which seconds, of one that goes along with another. `how`: its gaits, one after the other. `ground`: the height at a place, in its own space.

    `rows`: what the body and its place are at each of `seconds`, by their names in `Figure.said`."""

    def __init__(self, F, path: Path | None, by: float, how: list, *, ends: float | None = None, first: str | None = None, ground=None, seat=None, lies: dict | None = None, keeps=None):
        self.F, self.seat, self.lies, self.keeps = F, None if seat is None else np.asarray(seat, float), lies or {}, keeps
        legs = F.legs
        self.side, self.pairs = from_the_side(F, legs)
        self.path = path if path is not None else Path([(0, 0), (0, -1.0)])
        self.leg = min(x.long for x in legs)
        self.under: dict = {}  # how far ahead of where it stands a foot is put down on the way
        self._bends = by > 0 or isinstance(self.path, Backward)  # whether its way says how it is turned
        last = float(self.path.turn(by)) if self._bends else 0.0
        self.ends = last if ends is None else last + _wrapped(ends - last) if path is not None else ends
        self.ground = ground
        height = None if ground is None else lambda s: float(ground(*self.path.place(s)))
        (self._two if len(self.pairs) == 1 else self._more)(by, how, first, height)
        self._work_out(height)

    # -- its steps ---------------------------------------------------------------------------
    def _two(self, by, how, first, ground):
        leg = self.pairs[0][0]
        sole = G.Sole(leg.end[2] - leg.low, leg.heel, leg.ball)
        begins, last = (float(self.path.turn(0.0)), float(self.path.turn(by))) if self._bends else (0.0, 0.0)
        if not by:
            begins, last = 0.0, 0.0
        how = [g.but(**{k: much * getattr(g, k) for k, much in SOLID.items()}) for g in how]
        on_spot = lambda a: 0 if abs(a) <= ALONG else math.ceil((abs(a) - .5 * ALONG) / ON_SPOT)  # noqa: E731
        more = self.ends - last
        n0, n1 = 0 if abs(begins) <= SETS_OUT else on_spot(begins), on_spot(more)
        # The foot on the side that it turns to at last is the first that steps there, since the other one would cross it.
        opens = first or (SIDES[begins < 0] if n0 or abs(begins) > .3 else None)
        turns_to = SIDES[more < 0] if n1 and abs(more) > .3 else None
        fits = lambda steps: turns_to is None or opens is None or ((n0 + steps) % 2 == 0) == (opens == turns_to)  # noqa: E731
        if by:
            limbs = G.Limbs(self.side)
            clear = CLEAR * self.leg * min(1.0, abs(more) / 2) if self.seat is not None and n1 and by > 3 * CLEAR * self.leg else 0.0
            gaits = acting.by_step(how, limbs.leg, sole, abs(by) - clear)
            short = 0.0 if n0 else ASIDE * abs(math.sin(begins))  # a first step to the side is a short one, or it stands astride
            if len(gaits) == 1:
                strides = (abs(by) - clear) / (gaits[0].stride * limbs.leg)
                many = max(1, round(strides), math.ceil(strides / G.LONGEST - 1e-9))
                gaits = gaits * (many if many == 1 else max(many, math.ceil(strides / EVEN + short + (1 - ARRIVES) - 1e-9)))  # none is a lunge
                gaits = gaits if fits(len(gaits)) else [*gaits, gaits[-1]]
            strides = np.array([g.stride for g in gaits], float)
            if len(strides) > 1:
                strides[0] *= 1 - short
                strides[-1] *= ARRIVES
            share = np.cumsum(strides)
            falls = (by - clear) * share / share[-1]
        else:
            gaits, falls, n1, clear = [], np.zeros(0), max(n1, 1), 0.0
        if turns_to and opens is None:
            first = turns_to if (n0 + len(gaits)) % 2 == 0 else SIDES[1 - SIDES.index(turns_to)]
        falls = np.r_[np.zeros(n0), falls, by - clear * (1 - np.arange(1, n1 + 1) / max(n1, 1))]
        turns = [begins * k / (n0 + .6) for k in range(1, n0 + 1)] + [float(self.path.turn(s)) if self._bends else 0.0 for s in falls[n0:len(falls) - n1]]
        if not n0 and by and len(turns) > 1 and abs(begins) > .5 * ALONG:  # it goes into its way over two steps
            turns[0] -= .4 * begins
        if by and more:  # the step that arrives turns already
            turns[-1] += more * (.4 / (n1 + .4) if n1 else 1.0)
        start = .4 if by else 0.0
        turns += [last + more * (start + k) / (n1 + start) for k in range(1, n1 + 1)]
        round_ = turns[0] if abs(turns[0]) > .3 else 0.0
        self.dips = [(k + 1, min(abs(b - a) / ON_SPOT, 1.0)) for k, (a, b) in enumerate(zip([0.0, *turns], turns)) if k < n0 or k >= len(turns) - n1]
        gaits = [gaits[0].but(lift=FIRST * gaits[0].lift), *gaits[1:]] if gaits and not n0 else gaits
        still = lambda g: g.but(**{k: much * getattr(g, k) for k, much in STILL.items()})  # noqa: E731
        self.turns_away = n1
        self.walk = G.Walk(self.side, None, [still(how[0])] * n0 + gaits + [still(how[-1])] * n1, falls=falls, sole=sole, facing="right", ground=ground, first=first or (None if not round_ else SIDES[round_ < 0]))
        part = self.walk.parts[-1]
        long, n = np.r_[np.abs(np.diff(np.r_[0.0, falls])), 0.0], len(falls)
        self.feet = {}
        for side, leg in enumerate(self.pairs[0]):
            self.feet[leg.name] = [(s.off, s.on, s.a.x, s.b.x, turns[min(round(s.on), n) - 1], WIDER - (WIDER - 1 + NARROW) * min((long[round(s.on) - 1] + long[round(s.on)]) / (1.1 * self.leg), 1.0) if s is not part.swings[side][-1] else 1.0)
                                   for s in part.swings[side]]
        knots = np.r_[.1, np.arange(1, len(turns) + 1) + .3]
        self.turning = lambda q: G._through(knots, np.r_[0.0, turns], q)

    def _more(self, by, how, first, ground):
        if not by:
            raise ValueError("a figure on four legs turns as it goes: give the walk a place too, `to=`")
        rolls = min(_rolls(leg) for two in self.pairs for leg in two)
        how = [g.but(fold=rolls * g.fold, toes_off=rolls * g.toes_off) for g in how] if rolls < 1 else how
        limbs = Pairs(self.side, [(f"left leg {k}", f"right leg {k}") for k in range(len(self.pairs))], "back")
        self.walk = Going(limbs, by, how, first=None if first is None else next((f"{SIDES[x.side]} leg {k}" for k, two in enumerate(self.pairs) for x in two if x.name == first or x.name.startswith(first + " ")), first), ground=ground)
        part = self.walk.parts[-1]
        if "stride" in self.F.card.data:  # its legs may stand apart as it was made: it walks with each foot as far ahead of where its leg hangs as behind
            self.under = {leg.name: _under_it(leg)[:2] for two in self.pairs for leg in two}
        ahead = .25 * self.leg
        self.turning = lambda q: self.path.turn(np.clip(part.along(q) + ahead * np.minimum(q, 1), 0, None)) + (self.ends - self.path.turn(by)) * G._smooth(q / part.closed) if by > 0 else self.path.turn(part.along(q)) if self._bends else 0.0 * q
        self.feet = {}
        for k, two in enumerate(self.pairs):
            for leg in two:
                swings = part.swings[f"{SIDES[leg.side]} leg {k}"]
                self.feet[leg.name] = [(s.off, s.on, s.a[0], s.b.x, float(self.turning(np.array([min(s.on + .3, part.closed + .3)]))[0]), 1.0 - .2 * rolls if s is not swings[-1] else 1.0) for s in swings]

    # -- what they come to -------------------------------------------------------------------
    def _work_out(self, ground):
        part, two = self.walk.parts[-1], len(self.pairs) == 1
        q = np.linspace(0, part.end, max(round(part.end * G.ROWS), 8) + 1)
        a_step = (len(q) - 1) / part.end
        rows = {n: np.broadcast_to(np.asarray(v, float), q.shape) for n, v in part.rows(q).items()}
        if not two and (back := self.walk.back_long):  # each end of its back
            hips, chest = (_under(v, SINKS_IN * a_step) for v in (rows["y"], rows["y"] + back * np.sin(rows["pitch"])))
            pitch = np.arcsin(np.clip((chest - hips) / back, -.8, .8))
            rows |= {"y": hips, "pitch": pitch, "neck": rows["neck"] - .6 * (pitch - rows["pitch"])}
        turn, s, out = np.broadcast_to(self.turning(q), q.shape), rows["x"], {}
        place, zero = self.path.place(s), 0 * q
        high = zero
        if ground is not None:
            at = float(ground(0.0))
            high = _blurred(np.array([ground(float(v)) for v in s]) - at, .35 * a_step)
            edge = np.minimum(q, part.end - q) / .7
            exact = np.where(q < part.end / 2, 0.0, ground(float(s[-1])) - at)
            high = exact + (high - exact) * G._smooth(edge)
        going = G._smooth(np.minimum(q / .7, (part.closed + .4 - q) / 1.1))

        # -- the feet, each where it was put
        carried, air, feet = {}, {}, {}
        for k, pair in enumerate(self.pairs):
            for leg in pair:
                name = SIDES[leg.side] + (" foot" if two else f" leg {k}")
                x, up, pitch = rows[f"{name} x"], rows[f"{name} y"], rows[f"{name} turn"]
                rest = leg.end[:2]
                at, yaw, along, off_ground, own = np.repeat(rest[None], len(q), 0), 0 * q, 0 * q, 0 * q, 0 * q
                stood, was, higher = rest, 0.0, 0.0
                if len(self.feet[leg.name]) > 1:  # how it was set as it stood is the walk's from its first step to its last
                    (first, there, *_), (leaves, comes, *_) = self.feet[leg.name][0], self.feet[leg.name][-1]
                    out[leg.name, "own"] = G._smooth((q - first) / (there - first)) - G._smooth((q - leaves) / (comes - leaves))
                    lifts, back = 1.0 - G._smooth((q - first) / (there - first)), 1.0 - G._smooth((q - leaves) / (comes - leaves))
                else:
                    lifts = back = G._smooth((part.end - q) / .5)
                if two:  # and so is how far it had gone round with a look: from the first moment on as it lay then, and in its last step as it looks by then
                    out[leg.name, "looks"] = G._smooth(q / .2) * back
                    x0, y0, round0 = (v * G._smooth(q / .2) * lifts for v in self.lies.get(leg.name, (0.0, 0.0, 0.0)))
                for k_, (off, on, a, b, to, narrow) in enumerate(self.feet[leg.name]):
                    put = self.path.place(b) + _round(np.array(to), rest * (narrow, 1.0) + (self.under.get(leg.name, 0.0) if k_ < len(self.feet[leg.name]) - 1 else 0.0))
                    beside = float(self.ground(*put) - self.ground(*self.path.place(b))) if ground is not None and k_ < len(self.feet[leg.name]) - 1 else 0.0  # standing it is level
                    go = q >= off
                    u = np.clip((q[go] - off) / (on - off), 0, 1)
                    by = G._through([0, .5, 1], [0, .53, 1], u, [.35, 1.55, .12])
                    at[go] = stood + (put - stood) * by[:, None]
                    yaw[go], along[go] = was + (to - was) * G._smooth(u), a + (b - a) * by
                    own[go] = higher + (beside - higher) * G._smooth(u)
                    off_ground[go] = np.maximum(np.minimum(q[go] - off, on - q[go]), 0)
                    stood, was, higher = put, to, beside
                at = at + (x - along)[:, None] * _ahead(yaw)
                rel = _round(-turn, at - place) - rest
                if two:
                    rel, yaw = rel + _round(-turn, np.stack([x0, y0], 1)), yaw + round0
                feet[leg.name] = np.stack([rel[:, 0], rel[:, 1], up + own - high], 1)
                out |= {(leg.name, i): feet[leg.name][:, j] for j, i in enumerate("xyz")} | {(leg.name, "turn"): yaw - turn, (leg.name, "nod"): pitch}
                if f"{name}s" in rows or two:
                    out[leg.name, "toes"] = rows[f"{SIDES[leg.side]} toes"] if two else zero
                carried[leg.name], air[leg.name] = _blurred((off_ground <= 0) * 1.0, .16 * a_step), off_ground

        dips = sum((much * G._through([0, .42, 1.0], [0, 1, 0], np.clip((q - k + 1.12) / 1.45, 0, 1)) for k, much in self.dips), 0 * q) if two else zero
        # -- the weight goes over the leg that carries it
        whole = sum(carried.values())
        lie = {x.name: x.end[0] + feet[x.name][:, 0] for x in self.F.legs}
        aside = (OVER + MORE_OVER[0] * dips) * _blurred(sum(carried[n] / whole * lie[n] for n in lie), .12 * a_step)
        lefts = sum((1 if x.side == 0 else -1) * carried[x.name] for x in self.F.legs) / whole
        hang = HANGS * (1 + MORE_OVER[1] * dips) * _blurred(lefts, .06 * a_step) * going
        if two:
            twist, lean, curve = rows["twist"], rows["lean"], rows["curve"]
            # What was under way goes on a little as the feet stop, and to set out it lets itself fall forward.
            on = G._through([0, .42, .95, SETTLES], [0, 1, -.22, 0], np.clip(q - part.steps - .75, 0, SETTLES)) * min(float(np.abs(np.diff(part.falls)).mean()) / (.5 * self.leg), 1.0)
            sets = G._through([0, .3, 1.1], [0, 1, 0], np.clip(q, 0, 1.1)) * min(abs(float(np.diff(part.falls)[0])) / (.5 * self.leg), 1.0) if part.steps and part.falls[1] != part.falls[0] else zero
            goes = -1.0 if part.steps and part.falls[-1] < part.falls[0] else 1.0  # who goes backward sits back into it, and bows over that
            on, bow = goes * (on + FALLS / ON * sets), goes * on + FALLS / ON * sets
            hips, chest = (.5 * twist, .2 * lean, hang), (-1.25 * twist, .8 * lean + curve + rows["neck"] - BOWED * bow - INTO * dips, -1.5 * hang)
            head = rows["head"] - .8 * lean - .9 * curve
            out["fist", ""] = rows["fist"]
            for side in SIDES:
                out |= {(f"{side} hand", k): much * rows[f"{side} {k}"] for k, much in ARMS.items()}
                arm = out[f"{side} hand", "arm"]
                out[f"{side} hand", "arm"] = arm - (1 - FORWARD) * np.maximum(arm, 0)
        else:
            hips, chest = (zero, rows["pitch"], hang), (zero, rows["arch"], -.6 * hang)
            out["neck", "nod"] = rows["neck"] - rows["arch"]
            head, on, bow = rows["head"] - .75 * (rows["neck"] + rows["pitch"]), zero, zero
        # -- as high as the legs reach that carry it, and lower where they give
        from .figure import turned

        middle = np.asarray(self.F.rig.bones[self.F.card.body["hips"]]["rest"], float)[:3, 3] if "hips" in self.F.card.body else sum(x.top for x in self.pairs[0]) / 2
        R, most = turned(*hips), {}
        for leg in self.pairs[0] if not two else self.F.legs:
            top, end = middle + np.einsum("nij,j->ni", R, leg.top - middle) + np.stack([aside, -ON * self.leg * on, zero], 1), leg.end + feet[leg.name]
            reach = max(leg.long, float(np.linalg.norm(leg.top - leg.end))) * (1 - .002)
            most[leg.name] = end[:, 2] - top[:, 2] + np.sqrt(np.maximum(reach ** 2 - ((top - end)[:, :2] ** 2).sum(-1), (.3 * reach) ** 2))
        up = self._carried(q, part, most) if two and all(g.double >= 0 for g in part.gaits) else rows["y"] - high
        up = up - DIPS * self.leg * dips
        ease = .006 * self.leg * np.maximum(going, .02)
        up = up - ease * np.log(1 + sum(np.exp((up - v - .5 * self.leg * G._smooth(air[n] / .3)) / ease) for n, v in most.items()))
        if not two:
            up = _under(up, SINKS_IN * a_step)

        early, late = lambda by: np.interp(q + by, q, turn), lambda v, by: np.interp(q - by, q, v)  # noqa: E731
        bobs = NODS * (late(up, .12) - late(up, .24)) / self.leg * going  # a head comes after the body that carries it
        bobs = bobs / (1 + (bobs / NODS_MOST) ** 4) ** .25
        ahead = AHEAD * np.clip(_blurred(early(TWISTS) - turn, .1 * a_step), -.7, .7) if two else zero  # a body turns from the head down
        chest = chest[0] + ahead, *chest[1:]
        out |= {("hips", k): v for k, v in zip(("turn", "nod", "tilt"), hips)} | {("chest", k): v for k, v in zip(("turn", "nod", "tilt"), chest)}
        out |= {("head", "turn"): .8 * np.clip(_blurred(early(.8) - turn, .15 * a_step), -.8, .8) - ahead - .85 * late(hips[0] + chest[0] - ahead, .14), ("head", "nod"): head + bobs + .5 * BOWED * late(bow, .12), ("head", "tilt"): -.7 * late(hips[2] + chest[2], .14)}
        if self.seat is not None and two:  # back over the shoulder to where it is to sit, as it turns, and down
            to = self.seat - place
            round_ = np.unwrap(np.arctan2(to[:, 0], -to[:, 1]) - turn)
            round_ += _wrapped(round_[0]) - round_[0]
            looks = G._smooth((q - part.steps + self.turns_away + .5) / .9) * G._smooth((part.closed + .25 - q) / .9)
            on_it = LOOKS_BACK[0] * np.tanh(round_ / LOOKS_BACK[0])
            out["head", "turn"] = out["head", "turn"] + looks * (on_it - out["head", "turn"])
            out["head", "nod"] = out["head", "nod"] - looks * LOOKS_BACK[2]
            much = looks * np.tanh(round_ / LOOKS_BACK[0])
            out["chest", "turn"] = out["chest", "turn"] + LOOKS_BACK[1] * much
            out |= {("eyes", "x"): LOOKS_BACK[3][0] * much, ("eyes", "y"): LOOKS_BACK[3][1] * looks}
        settle = up[-1] * G._smooth((q - part.closed) / (part.end - part.closed)) + up[0] * (1 - G._smooth(q / .5))
        out |= {("hips", "x"): aside, ("hips", "y"): -ON * self.leg * on, ("hips", "z"): up - settle, ("place", "x"): place[:, 0], ("place", "y"): place[:, 1], ("place", "z"): high, ("place", "turn"): turn,
                ("held", ""): G._smooth(q / .2) * G._smooth((part.end - q) / .5)}
        ready, wait = READY if two else 0.0, 0.0
        t = part.seconds(q)
        if self.keeps is not None:
            t, wait = G.in_time(q, np.abs(s), t, self.keeps, self.walk.parts[-1].steps, ready, a_step)
        self.seconds = float(t[-1]) + ready + wait
        self.times = np.linspace(0, self.seconds, math.ceil(self.seconds * RATE) + 1)
        gone = self.times - wait
        at = np.interp(gone - ready, t, q)
        sooner = np.interp(gone - ready * G._smooth(gone / (2.5 * READY)), t, q)  # the weight goes over before the first foot leaves
        self.q, self.steps = at, part.steps
        self.there = float(np.interp(part.closed, q, t)) + ready + wait
        self.rows = {n: np.interp(sooner if n in (("hips", "x"), ("hips", "y"), ("chest", "nod"), ("hips", "tilt"), ("chest", "tilt"), ("head", "tilt")) else at, q, v) for n, v in out.items() if np.ptp(v) > 1e-9 or abs(v[0]) > 1e-9}
        for n, v in self.rows.items():  # it stands at last as it stood
            if n[0] != "place":
                v -= v[-1] * np.linspace(0, 1, len(v)) ** 8 + v[0] * np.linspace(1, 0, len(v)) ** 8
        self.far = np.array([out["place", k][-1] for k in "xyz"]), float(turn[-1])

    def _carried(self, q, part, most):
        """How high the hips are over two legs that walk: the one that lands is straight and gives as the weight comes onto it, then carries them over itself as high
        as it is long. `most`: how high each leg lets them be, by its name."""
        L, at, up = self.leg, [0.0, .3], [0.0, -.1 * part.gaits[0].bounce * self.leg]
        lands = {round(on): n for n, feet in self.feet.items() for _, on, *_ in feet}
        for k in range(1, part.steps + 1):
            g, high = part.gaits[k - 1], lambda x, n=lands[k]: float(np.interp(x, q, most[n]))
            first, least = high(k) - .4 * g.crouch * L, high(k + LOWEST)
            low = min(first, least) - (.6 * g.crouch + GIVES * g.bounce) * L
            at += [float(k), k + LOWEST, k + HIGHEST]
            up += [first, low, max(high(k + HIGHEST) - (KEEPS + g.crouch + .1 * g.bounce) * L, low)]
        at += [part.closed + .12, part.closed + .9]
        up += [min(-.3 * GIVES * part.gaits[-1].bounce * L, up[-1]), 0.0]
        return G._through(at, up, q)


class Walk(Animation):
    """What `P.Walk` is for a solid figure (`rig.acting.Walk`)."""

    _SETS_PLACE = True  # a line after it reads where the figure stands then (`ScriptState._decide`)
    _known = False
    _late_ones: frozenset = frozenset()  # what of its body goes on after its end
    _during = None, 0.0  # in which play of the script it is, and how many seconds after that begins

    def __init__(self, figure, to=None, *, by: float | None = None, facing=None, through=(), before: float | None = None, mood="usual", push: float = 1.0, first: str | None = None, ground=None, flies: bool | None = None, lands: bool | None = None,
                 along=None, late: float | None = None, run_time=None, rate_func=linear, key: str | None = None, **gait):
        self._figure = f = figure._itself
        self._along, self._with = along, None
        if along is not None and (not isinstance(along, Walk) or along._figure is f):
            raise TypeError(f"along: the walk of another figure that this one goes along with, `go = P.Walk(mom, to=door)` and `P.Walk(girl, along=go)`, not {along!r}")
        if along is not None and (to is not None or by is not None or through or before is not None or run_time is not None):
            raise ValueError("a walk `along` another's goes where that one does and takes as long: `to`, `by`, `through`, `before` and `run_time` are that one's")
        if along is not None and flies:
            raise ValueError("flies: a walk `along` another's is on the ground: tell one that flies beside another its own way, `to=` and `through=`")
        if along is None and (to is not None and by is not None or to is None and by is None and facing is None):
            raise ValueError("a walk goes `to` a place or a thing, or `by` a distance, or turns on the spot to what it is `facing`: say one of them")
        if late is not None and not 0 <= late < math.inf:
            raise ValueError(f"late: so many seconds after it is played it sets off, not {late!r}")
        through = tuple(through)  # what is read more than once
        waits = [w for w in f._walks if not w._known]
        stands = waits[-1].after if waits else f._stands_at()
        only = going.never_lands(f.plain)
        if only and (lands or flies is False):
            raise ValueError(going.aloft_for_good(f.plain.name))
        self._air, self._lands = self._through_air(f, stands, to, through, ground, flies), not only if lands is None else lands
        if not self._lands and not (self._air or only):
            raise ValueError("lands: only one that walks and flies goes on in the air at the end of its way, and this walk is on the ground")
        self._own = self._air or going.of_its_own(f.plain)
        ways, kind = (going.TRAVELS, going.Travel) if self._own else (PACES, Paces) if len(_pairs(f.plain.legs)) > 1 else (G.GAITS, G.Gait)
        if isinstance(mood, (list, tuple)) and not mood:
            raise ValueError("mood: a list of ways of walking, one after the other, names one at least")
        how = [acting.Walk._manner(m, ways, kind) for m in (mood if isinstance(mood, (list, tuple)) else [mood])]
        if odd := set(gait) - {x.name for x in dataclasses.fields(kind)}:
            raise TypeError(f"Walk({sorted(odd)[0]}=...): a walk takes to, by, facing, through, before, along, late, mood, push, first, ground, flies, lands, run_time, rate_func and {_list(x.name for x in dataclasses.fields(kind))}")
        self._how = [_own_stride(f.plain, h if push == 1 else h.pushed(push)).but(**gait) for h in how]
        self._gait, self._late, self._apart_by, self._made = gait, late, (late or 0.0 if along is None else 0.0, 0.0), None
        self._whole_in_it = rate_func is not linear or isinstance(facing, str)  # what sits down as it has come is over when it does
        self._goes = dict(to=to, by=by, facing=facing, through=through, before=before, first=first, ground=ground)
        self._lies = f._feet_now()
        self._was = self._left_by(waits[-1] if waits else None)
        self._begin(stands)
        f._walks.append(self)
        for n in self._way.rows:
            if n[0] != "place":
                f._step(n)
        super().__init__(figure, run_time=self.seconds if run_time is None else run_time, rate_func=rate_func, key=key)
        self.suspend_mobject_updating = False
        self.__dict__["_made"] = self.length if run_time is None else None

    @staticmethod
    def _through_air(f, stands, to, through, ground, flies) -> bool:
        """Whether one that walks and flies takes this way through the air: where it says so, or where a place on it is higher or lower than it stands."""
        F = f.plain
        if not going.takes_off(F):
            if flies and not going.says(F).get("flies"):
                raise ValueError(f"flies: {F.name} has nothing that it flies with: a creature that is asked for with `wings=2` has, or one whose card says it in [goes]")
            return False
        if flies is not None:
            return bool(flies)
        A, b = (np.asarray(v, float) for v in stands)
        size = float(np.linalg.norm(A[:, 0])) * going.size_of(F)[1]
        points = [tuple(p) for p in (*through, to) if p is not None and not hasattr(p, "get_center") and not hasattr(p, "_looked_at")]
        level = lambda p: float(ground(p[0], p[1])) if ground is not None else float(b[2])  # noqa: E731
        return any(len(p) > 2 and isinstance(p[2], (int, float, np.number)) and abs(p[2] - level(p)) > .05 * size for p in points)

    def _begin(self, stands) -> None:
        """Works the walk out from where it stands."""
        A, b = (np.asarray(v, float) for v in stands)
        if self._along is not None:
            return self._goes_beside(A, b)
        if self._own:
            return self._goes_on(A, b)
        inward, size, F, g = np.linalg.inv(A), float(np.linalg.norm(A[:, 0])), self._figure.plain, self._goes
        own = lambda p: (inward @ (np.asarray(p, float) - b))[:2]  # noqa: E731
        path, by, at, away = None, g["by"], np.zeros(2), isinstance(g["facing"], str)
        if away and (g["facing"] != "away" or g["to"] is None):
            raise ValueError(f"facing: a place or a thing that it looks to at last, so many radians to its left, or \"away\" from what it goes to, not {g['facing']!r}")
        if g["to"] is not None:
            points = [np.zeros(2)]
            for p in (own(_where(p)) for p in g["through"]):  # where it is already it needn't go
                if np.hypot(*(p - points[-1])) > .02 * min(x.long for x in F.legs):
                    points.append(p)
            points.append(own(_where(g["to"])))
            d = points[-1] - points[-2]
            far = float(np.hypot(*d))
            room = (_room(g["to"], A @ np.array([*d, 0.0]), F, size, away) if g["before"] is None else g["before"]) / size
            if far <= room + 1e-6:
                if len(points) == 2 and g["facing"] is None:
                    raise ValueError(f"the walk's end is {far * size:.3g} away and it stops {room * size:.3g} before it, so there is nowhere to go: `before=` is how far it stays away")
                points = points[:-1]
            else:
                points[-1] = points[-1] - d / far * room
            at = points[-1]
            back = math.atan2(-points[-1][0], points[-1][1]) if len(points) == 2 else math.pi  # how far round it would be with its back to where it goes
            if away and abs(back) < .6 and np.hypot(*points[-1]) < NEAR * min(x.long for x in F.legs) and len(_pairs(F.legs)) == 1:  # it stands before its seat already: a step back
                path, by = Path([np.zeros(2), -points[-1]]), -float(np.hypot(*points[-1]))
            elif len(points) > 1:
                turns = len(_pairs(F.legs)) > 1
                facing = self._facing(g["facing"], own, at) if not away else math.atan2(-d[0], d[1])
                path = driven(points, self._bend(), facing) if turns else Path(points)
                by = path.long
        elif by is not None:
            by, at = float(by) / size, np.array([0.0, -float(by) / size])
            path = Path([(0, 0), (0, -1.0)])
            four = len(_pairs(F.legs)) > 1
            if four and by <= 0 and g["facing"] is not None:
                raise ValueError("facing: a figure on four legs turns as it goes ahead, and not backward: walk it back first, and turn it by a walk `to=` a place")
            if by > 0:
                path = driven([np.zeros(2), at], self._bend(), self._facing(g["facing"], own, at)) if four else Path([(0, 0), at])
                by = path.long
        ends = self._facing(g["facing"], own, at) if not away else math.atan2(-d[0], d[1])
        ground = None if g["ground"] is None else lambda x, y: (float(g["ground"](*(A @ np.array([x, y, 0.0]) + b)[:2])) - b[2]) / size
        how = [h.backward().but(**self._gait) if isinstance(h, G.Gait) else h for h in self._how] if by is not None and by < 0 else self._how
        way = Way(F, path, by or 0.0, how, ends=ends, first=g["first"], ground=ground, seat=own(_where(g["to"])) if away else None, lies=self._lies)
        if any((goes := going.says(F))[k] for k in ("beats", "waves")):
            far = np.r_[0.0, np.cumsum(np.hypot(*np.diff(np.stack([way.rows.get(("place", k), 0 * way.times) for k in "xy"]))))]
            way.rows |= {n: v for n, v in going.cycles(F, goes, going.Travel(), way.times, far).items() if np.ptp(v)}
        self._comes(way, A, b)

    def _goes_beside(self, A, b) -> None:
        """The same beside another who walks: it stays where it stands from that one now, wherever that goes and turns, and comes a little after it."""
        lead, F, g = self._along, self._figure.plain, self._goes
        self.__dict__["_with"] = lead._way
        whole = lead.length[1] if lead.length[0] == "fixed" else lead.seconds
        t = np.linspace(0.0, whole, max(math.ceil(whole * 60), 2) + 1)
        stands, (A0, b0), inward = [lead.stands(float(x)) for x in t], lead.stood, np.linalg.inv(A)
        R = np.array([M @ np.linalg.inv(A0) for M, _ in stands])
        round_ = _blurred(np.unwrap(np.arctan2(R[:, 1, 0], R[:, 0, 0])), 9)
        off, c, s = b - b0, np.cos(round_), np.sin(round_)
        at = np.array([p for _, p in stands]) + np.stack([c * off[0] - s * off[1], s * off[0] + c * off[1], 0 * c + off[2]], 1)
        own = (at - at[0]) @ inward.T
        fore = inward @ A0 @ np.array([0.0, -1.0, 0.0])
        turns = _wrapped(math.atan2(fore[0], -fore[1])) + round_ - round_[0]
        far = np.r_[0.0, np.cumsum(np.hypot(*np.diff(own[:, :2], axis=0).T))]
        leg = min((x.long for x in F.legs), default=going.size_of(F)[1])
        if far[-1] < .05 * leg:
            raise ValueError(f"along: beside {lead._figure!r} it has nowhere to go: that one turns on the spot, or it stands where that one turns about")
        here = np.r_[True, np.diff(np.maximum.accumulate(far)) > 1e-7 * far[-1]]
        behind = LATE if self._late is None else float(self._late)
        times, back = t[here] + behind, bool((np.diff(own[here, :2], axis=0) * _ahead(turns[here][1:])).sum() < 0)
        if back:
            path = Backward(own[here, :2], turns[here])
        else:
            path = Path(own[here, :2], dense=True)
            path._middles, path._turns = path._s, turns[here]
        fast = np.gradient(far, t)
        fast = far[-1] / max(float((fast > .3 * fast.max()).sum()) * t[1], 1e-6) / leg  # legs a second, while it goes
        ends = turns[here][-1] if g["facing"] is None else self._facing(g["facing"], lambda p: (inward @ (np.asarray(p, float) - b))[:2], own[-1, :2])
        level = self._level()
        ground = None if level is None else lambda x, y: (float(level(*(A @ np.array([x, y, 0.0]) + b)[:2])) - b[2]) / float(np.linalg.norm(A[:, 0]))
        if self._own:
            much, points = 1.0, own[np.unique(np.searchsorted(far, np.linspace(0, far[-1], max(math.ceil(far[-1] / leg / 2), 1) + 1)).clip(0, len(far) - 1))] + (*going.guide(F, going.says(F, self._air)), 0.0)
            for _ in range(3):
                way = going.Way(F, points if not back else points[:1], -float(far[-1]) if back else None, [h.but(pace=much * h.pace) for h in self._how], ends=float(ends), ground=ground, was=self._was, air=self._air, lands=self._lands, back=path if back else None, seed=self._seed(A, b))
                much *= way.seconds / (whole + behind)
            way.in_time(far[here], times)
        else:
            way = Way(F, path, -path.long if back else path.long, [as_fast(h, fast, back, self._gait, _stride(F)) for h in self._how], ends=float(ends), first=g["first"], ground=ground, lies=self._lies, keeps=(far[here], times))
        self._comes(way, A, b)

    def _seed(self, A, b) -> int:
        """What tells the wingbeats of this walk from those of another of its kind: where it sets out."""
        return zlib.crc32((np.round(np.concatenate([b, A[:, 1]]), 3) + 0.0).tobytes())

    def _level(self):
        """How high the ground is at a place of the scene, where that is told: of one who goes along with another, by that one unless it is told itself."""
        return self._along._level() if self._goes["ground"] is None and self._along is not None else self._goes["ground"]

    def _comes(self, way, A, b) -> None:
        p, turn = way.far
        c = np.array([[math.cos(turn), -math.sin(turn), 0], [math.sin(turn), math.cos(turn), 0], [0, 0, 1.0]])
        # Its feet stand and it is where it was to come: from there on (`_stood`, a share of the whole) its body comes to rest by itself.
        waits, rests = self._apart_by
        if self._whole_in_it:
            stands = way.seconds + waits
        else:
            goes = [way.times[np.flatnonzero(np.abs(v - v[-1]) > 1e-5)[-1] + 1] for n, v in way.rows.items() if n[0] == "place" and np.ptp(v) > 1e-5]
            stands = max([way.there, *goes]) + waits + rests
        if waits or rests:
            _set_apart(way, waits, stands)
        stood = min(stands / way.seconds, 1.0)
        i = round(stood * (len(way.times) - 1))
        for n, v in way.rows.items():
            if n[0] == "place" and stood < 1:
                way.rows[n] = np.r_[v[:i], np.full(len(v) - i, v[-1])]
        late = {n for n, v in way.rows.items() if stood < 1 and n[0] != "place" and np.ptp(v[i:]) > 1e-9}
        takes = {n for w in self._figure._walks if w is not self for n in w._late_ones}
        # What the script or the compile finds out, and no edit of a walk that is played.
        self.__dict__.update(_way=way, stood=(A, b), after=(A @ c, A @ p + b), seconds=way.seconds * stood, steps=way.steps, _down=way.there, _stood=stood, _late_ones=late, _takes=takes)

    def _goes_on(self, A, b) -> None:
        """The same of one that gets along some other way than on pairs of legs."""
        inward, size, F, g = np.linalg.inv(A), float(np.linalg.norm(A[:, 0])), self._figure.plain, self._goes
        own = lambda p: inward @ (np.asarray(p, float) - b)  # noqa: E731
        if isinstance(g["facing"], str):
            raise ValueError(f"facing: a place or a thing that it looks to at last, or so many radians to its left, not {g['facing']!r}: it sits on nothing")
        goes = going.says(F, self._air)
        flies, by = bool(goes.get("flies")), g["by"]
        if by is not None and by < 0 and g["facing"] is not None and (flies or goes["rolls"] or goes["follows"]):
            raise ValueError(f"facing: {F.name} turns as it goes ahead, and not backward: walk it back first, and turn it by a walk `to=` a place")
        points = [np.array([*going.guide(F, goes), 0.0])]
        apart = lambda p, q: float(np.linalg.norm(np.nan_to_num(p - q)[:3 if flies else 2]))  # noqa: E731
        # A place that was said without a height has the ground's, and one that is flown over has none.
        free = lambda p, over: flies and (g["ground"] is not None or over and self._air) and not hasattr(p, "get_center") and not hasattr(p, "_looked_at") and len(tuple(p)) == 2  # noqa: E731
        at = lambda p, over=False: own(_where(p)) + (0, 0, np.nan if free(p, over) else 0)  # noqa: E731
        if g["to"] is not None:
            top = self._air and hasattr(g["to"], "get_center") and g["before"] is None and (half := Goal(g["to"]).across()) is not None
            points += [at(p, True) for p in g["through"]] + [own(_where(g["to"]) + (0, 0, float(half[2]))) if top else at(g["to"])]  # on a thing, and not before it
            d = np.nan_to_num(points[-1] - points[-2])
            flat = float(np.hypot(*d[:2]))
            room = 0.0 if top else _before(g["to"], A @ np.array([*d[:2], 0.0]), F, size) / size if g["before"] is None else g["before"] / size
            points[-1] = points[-1] - d * min(room / max(flat, 1e-9), 1.0) * (1, 1, 0)
            points = [p for i, p in enumerate(points) if not i or apart(p, points[i - 1]) > 1e-6]
            if len(points) < 2 and g["facing"] is None:
                raise ValueError(f"the walk's end is {flat * size:.3g} away and it stops {room * size:.3g} before it, so there is nowhere to go: `before=` is how far it stays away")
        elif by is not None and by > 0:
            points.append(points[0] - (0.0, float(by) / size, np.nan if flies and g["ground"] is not None else 0.0))
        ground = None if g["ground"] is None else lambda x, y: (float(g["ground"](*(A @ np.array([x, y, 0.0]) + b)[:2])) - b[2]) / size
        way = going.Way(F, points, float(by) / size if by is not None and by < 0 else None, self._how, ends=self._facing(g["facing"], lambda p: own(p)[:2], points[-1][:2]), ground=ground, was=self._was, air=self._air, lands=self._lands, seed=self._seed(A, b))
        self._comes(way, A, b)

    def _left_by(self, walk) -> dict:
        """How its wheels and what follows it are turned after another walk of it, or at this line of the script."""
        return {} if not self._own else self._figure._turned_now() if walk is None else getattr(walk._way, "left", {})

    def _as_planned(self, stands, was) -> bool:
        """Whether it begins as it was worked out to."""
        if self._along is not None and self._with is not self._along._way:
            return False
        same = lambda a, b: np.abs(np.asarray(a, float) - b).max() <= 1e-9  # noqa: E731
        return all(map(same, stands, self.stood)) and all(same(was.get(n, 0.0), self._was.get(n, 0.0)) for n in {*was, *self._was})

    @property
    def there(self) -> float:
        """At what second of it its last foot is down: from then on it may sit, in the same play."""
        whole = self.seconds if self._made is not None or self.length[0] != "fixed" else self.length[1]
        return whole * self._when(self._down / self.seconds)

    def _when(self, share: float) -> float:
        """What part of its time is gone when it has first come so far: with a `rate_func` of its own it isn't the same."""
        if self.rate_func is linear:
            return share
        p = np.linspace(0.0, 1.0, 2001)
        return float(p[int(np.argmax(np.array([float(self.alpha(float(x))) for x in p]) >= share - 1e-9))])

    def _bend(self) -> float:
        """How wide a bend a body on four legs makes: wide enough that no foot is left far beside it while it stands."""
        two = [two[0].top[1] for two in _pairs(self._figure.plain.legs)]
        return 1.3 * abs(two[0] - two[-1]) + min(x.long for x in self._figure.plain.legs)

    @staticmethod
    def _facing(what, own, at):
        """How far to its left it is turned that looks to something from a place."""
        if what is None or isinstance(what, (int, float)):
            return None if what is None else float(what)
        d = own(_where(what)) - at
        if not np.hypot(*d) > 1e-6:
            raise ValueError("facing: it stands at the very place that it is to look to")
        return math.atan2(d[0], -d[1])

    def _in_play(self, play: int, later: float, about) -> None:
        """The script has come to the play of it (`Act._in_play`)."""
        self.__dict__["_during"] = play, later

    @property
    def lasts(self) -> float:
        """How many seconds of its play it takes."""
        return self.length[1] if self.length[0] == "fixed" else self.seconds

    def does(self, name, seconds) -> np.ndarray:
        """What it has one part of the body do, `(the part, its way)` of its rows, so many seconds after it begins, and after its end (`changes`)."""
        row, on = self._way.rows[name], name in self._late_ones
        p = np.maximum(np.asarray(seconds, float) / self.lasts, 0.0)
        share = np.array([float(self.alpha(min(float(v), 1.0))) for v in p]) * self._stood
        out = np.interp(np.where(p > 1, p * self._stood, share) if on else share, np.linspace(0.0, 1.0, len(row)), row)
        return np.where(p > (1 / self._stood if on else 1), row[-1] if name[0] == "bone" or not self._lands else 0.0, out)

    def stands(self, second: float) -> tuple:
        """The figure's size and turn, and its place in the scene, so many seconds after the walk begins."""
        share, rows = float(self.alpha(min(max(second / self.lasts, 0.0), 1.0))) * self._stood, self._way.rows
        at = lambda k: float(np.interp(share, np.linspace(0.0, 1.0, len(v)), v)) if (v := rows.get(("place", k))) is not None else 0.0  # noqa: E731
        (A, b), turn = self.stood, at("turn")
        return A @ np.array([[math.cos(turn), -math.sin(turn), 0], [math.sin(turn), math.cos(turn), 0], [0, 0, 1.0]]), A @ np.array([at("x"), at("y"), at("z")]) + b

    def _starts_here(self, state) -> None:
        """The script has come to where the walk starts (`ScriptState`)."""
        if self._along is not None and not self._along._known:  # whichever of the two is said first
            self._along._starts_here(state)
        now, f, apart = self._figure._stands_at(), self._figure, self._set_apart(state.together(self))
        lies, was = f._feet_now([(x, x._told_at(went / (x.length[1] if x.length[0] == "fixed" else x.seconds))) for x, went in state.beside(self) if isinstance(x, acting.Act) and x._rig is f]), self._left_by(None)
        if apart or not self._as_planned(now, was) or lies != self._lies:
            self.__dict__.update(_lies=lies, _was=was)
            self._again(now)
            may = self is state._play or type(state._play) in (Parallel, Sequential) and any(x is self for x in state._play.items)
            if may and self._made is not None and self.length == self._made and self._until is None:  # it is as long as its steps take from there
                self.__dict__.update(length=(length := ("fixed", self.seconds)), _made=length)
        sits = [c for c, v in self._figure._starts([]).items() if c[0] == "hips" and isinstance(c[1], tuple) and c[1][0] == "on" and v > .02]
        beside = [leaf.item for leaf in state._acting[0]]
        if any(not any(isinstance(x, acting.Act) and x is not self and c in getattr(x, "_ways", ()) for x in beside) for c in sits):  # what rises in the same play is looked at once it is timed (`_check`)
            raise ValueError(SITS.format(self._figure))
        self.__dict__["_known"] = True

    _set_apart = acting.Walk._set_apart

    def _beat(self) -> float:
        """The seconds that a step of it takes, as long as it isn't set apart from another."""
        whole = self.length[1] if self._made is None and self.length[0] == "fixed" else self.seconds - sum(self._apart_by)
        return whole / (self.steps + 1)

    def _again(self, stands) -> None:
        self._begin(stands)
        for n in self._way.rows:
            if n[0] != "place":
                self._figure._step(n)
        self._figure._settle()

    def _plan(self, compiler) -> None:
        """In a timeline written as one what comes before it is known only now: its other walks, and nothing else that moves it."""
        if self._known or id(self) not in compiler.intervals:
            return
        if self._along is not None:
            compiler.plan(self._along)
        f, mine, stands, latest = self._figure, compiler.solved_frame(self, "start"), None, None
        nodes, node = {id(self.mobjects[0].node)}, self.mobjects[0].node
        while node.parent is not None:
            node = node.parent
            nodes.add(id(node))
        for item, _ in compiler.leaves:
            if item is self or compiler.solved_frame(item, "start") >= mine:
                continue
            if isinstance(item, Walk):
                if item._figure is f and (latest is None or compiler.solved_frame(item, "start") > compiler.solved_frame(latest, "start")):
                    latest = item
                continue
            try:
                moves = not getattr(type(item), "_SETS_VALUES", False) and any(id(c.node) in nodes and c.prop in ("translation", "angle", "rotation", "scale") for c in item.changes())
            except (TypeError, ValueError, NotImplementedError, AttributeError, KeyError):  # it says why where it is carried out
                moves = False
            if moves:
                raise NotImplementedError(f"in a timeline written as one, {f!r} walks after {type(item).__name__} at {item.site[0]}:{item.site[1]} has moved it, and where it stands then isn't known: "
                                          "play the two one after the other, `scene.play(...)` each, or place it before the timeline")
        if latest is not None:
            compiler.plan(latest)
            stands = latest.after
        else:
            stands = f._stands_at()
        if not self._as_planned(stands, was := self._left_by(latest)):
            self.__dict__["_was"] = was
            self._again(stands)

    def _check(self, compiler) -> None:
        super()._check(compiler)
        f, begins, ends = self._figure, compiler.solved_frame(self, "start"), compiler.solved_frame(self, "end")
        stops = begins + (ends - begins) * self._when(self._down / self.seconds)
        for c, value in f._said.items():
            if c[0] != "hips" or not (isinstance(c[1], tuple) and c[1][0] == "on"):
                continue
            held = compiler.held(value.node, "value", at=self)
            sits, room = held is not None and held[0] > .02, RISES[1] * (ends - begins) / self.seconds
            for act in compiler.writers(value.node, "value"):
                if isinstance(act, acting.Act) and c in act._ways:
                    a, b = compiler.solved_frame(act, "start"), compiler.solved_frame(act, "end")
                    rests = a + (b - a) * (act._whole / act.seconds if act.rate_func is linear else 1)  # what of it goes on after its end
                    if rests < begins or a >= stops:
                        continue
                    t = np.linspace(max(a, begins), min(rests, stops), 40)
                    over = max(float(act._ways[c](act._told_at(float(x - a) / max(b - a, 1)))) - RISES[0] * max(1.0 - (x - begins) / room, 0.0) for x in t) > .05
                    sits = over or sits and a > begins  # one that rises already is up as it goes
            if sits:
                raise ValueError(SITS.format(f))

    def _handles(self) -> list:
        return [self.mobjects[0], *(self._figure._step(n) for n in self._way.rows if n[0] != "place"), *(self._figure._step(("gone", k)) for k in "xyz")]

    def changes(self) -> list[Change]:
        from palladion.mobject.membership import scene_affine

        f, way, node = self._figure, self._way, self.mobjects[0].node
        A = self.stood[0]
        if (above := scene_affine(f)) is not None:
            A = np.linalg.inv(np.asarray(above[0], float)) @ A
        zero = 0 * way.times
        moved = np.stack([way.rows.get(("place", k), zero) for k in "xyz"], 1) @ A.T
        steps, stood = {n: v for n, v in way.rows.items() if n[0] != "place"}, self._stood
        columns, fades = [*moved.T, way.rows.get(("place", "turn"), zero), *steps.values()], {}
        if self._takes & steps.keys():  # what the walk before it left coming to rest is gone once its first foot is on its way
            held = np.maximum.accumulate(steps.get(("held", ""), zero))
            fades = {True: len(columns), False: len(columns) + 1}
            columns += [1 - held / (held[-1] or 1.0), 1 - G._smooth(np.maximum(way.times - self._apart_by[0], 0) / LEFT)]
        table = X.SampledTable(0.0, 1.0, np.stack(columns, axis=1))
        at = lambda p, i: X.sampled(table, self.alpha(p) * stood if stood < 1 else self.alpha(p), i)  # noqa: E731
        out = [Change(node, "translation", lambda p, cur: tuple(cur[i] + at(p, i) for i in range(3))), Change(node, "angle", lambda p, cur: (cur[0] + at(p, 3),))]
        out += [Change(f._step(("gone", k)).node, "value", lambda p, cur, i=i: (cur[0] + at(p, i), 0.0)) for i, k in enumerate("xyz")]
        for i, n in enumerate(steps):
            there = float(steps[n][-1]) if n[0] == "bone" or not self._lands else 0.0, 0.0  # wheels stay as they have come to stand, and what follows as it lies; what hasn't landed stays in the air
            takes = n in self._takes

            def value(s, cur, i=i, was=float(steps[n][0]), fade=fades.get(n[0] == "held") if takes else None):
                v = X.sampled(table, s, 4 + i)
                return (v if fade is None or cur is None else v + (cur[0] - was) * X.sampled(table, s, fade)), 0.0

            on = None if self._whole_in_it else GoesOn(lambda p, cur, value=value: value(p * stood, cur), 1 / stood if n in self._late_ones else 1.0)
            out.append(Change(f._step(n).node, "value", lambda p, cur, value=value: value(self.alpha(p), cur), destination=there, goes_on=on, takes=takes, finish=on and (lambda _, there=there: there)))
        return out


def _where(of):
    """A place that a walk goes to or that it is to look to, at this line of the script."""
    from .stage import goal_now

    if hasattr(of, "_looked_at"):
        return np.asarray(of._stands_now() if hasattr(of, "_stands_now") else now(tuple(of.get_center())[:3], "a place"), float)
    if isinstance(of, Mobject) or hasattr(of, "get_center"):
        return np.asarray(goal_now(Goal(of)), float)
    p = tuple(of)
    return np.asarray(goal_now(Goal((*p, 0.0) if len(p) == 2 else p)), float)


def _room(of, way, F, size, away=False) -> float:
    """How far before a thing one stops who goes to it: at its edge, with room for the knees, and at a talk's distance from another figure. `away`: with its back
    to it, where its knees are once it sits there."""
    from .stage import Figure, Part

    leg = size * min(x.long for x in F.legs)
    if isinstance(of, (Figure, Part)):
        return APART * leg
    half = Goal(of).across() if hasattr(of, "get_center") else None
    if half is None or not any(half):
        return 0.0
    d = np.abs(way[:2]) / max(np.hypot(*way[:2]), 1e-9)
    if away:
        return min(max(h - .2 * size, 0.0) / x for h, x in zip(half, d) if x > 1e-6) + BEFORE * leg
    return min(h / x for h, x in zip(half, d) if x > 1e-6) + ROOM * leg


def _before(of, way, F, size) -> float:
    """The same for one that stands on no pairs of legs: its foremost point at the thing's edge, and a little air."""
    from .stage import Figure, Part

    _, tall, front = going.size_of(F)
    front = max(front + float(going.guide(F)[1]), 0.0)  # before what of it goes along the way
    half = Goal(of).across() if hasattr(of, "get_center") else None
    if isinstance(of, (Figure, Part)) or half is None or not any(half):
        return size * (front + .6 * tall) if isinstance(of, (Figure, Part)) else 0.0
    if np.hypot(*way[:2]) < 1e-9:  # it lies straight over it, or under it
        return 0.0
    d = np.abs(way[:2]) / max(np.hypot(*way[:2]), 1e-9)
    return min(h / x for h, x in zip(half, d) if x > 1e-6) + size * (front + .08 * tall)


# -- what the body does with it (`Figure.said`) -------------------------------------------------
def swung(F, side: str, arm, elbow, n: int):
    """An arm that hangs and swings: from where the wrist hangs to where it is, which way the lower arm goes, and how much of it swings at all. `arm` and `elbow`: how far forward each is turned."""
    _, above, below = _arm(F, side)
    x = 1.0 if side == "left" else -1.0
    hang = F._hanging(x) / np.linalg.norm(F._hanging(x))
    from .tape import np as N

    def turned_(by):
        c, s = N.cos(by)[:, None], N.sin(by)[:, None]
        fore = hang * (0, 1, 1)
        out = c * fore + s * np.array([0.0, float(fore[2]), -float(fore[1])]) + hang * (1, 0, 0)
        return out - N.maximum(s, 0.0) * np.array([.10 * x, 0, 0])  # before the body a hand comes in a little

    upper, lower = T.unit(turned_(arm)), T.unit(turned_(arm + elbow))
    straight = 1.0 + .10 * N.exp(-(elbow / .12) * (elbow / .12))[:, None]
    return (above * upper + below * lower) * straight - 1.10 * (above + below) * hang, lower, 1.0 - N.exp(-(arm * arm + elbow * elbow) / .02)[:, None]


@functools.lru_cache(None)
def _arm(F, side):
    B, c = F.rig.bones, F.card
    at = [np.asarray(B[c.side(c.body[k], side)]["rest"], float)[:3, 3] for k in ("arm", "forearm", "hand") if k in c.body]
    long = float(np.linalg.norm(at[-1] - at[0]))
    a, b = (float(np.linalg.norm(at[1] - at[0])), float(np.linalg.norm(at[2] - at[1]))) if len(at) == 3 else (.5 * long, .5 * long)
    return long, a, b
