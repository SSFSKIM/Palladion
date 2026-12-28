"""A figure that goes on four legs, or on more: a horse, a dog, a fox, a beetle.

**Everything is a function of `q`, the rounds gone so far**: in a round every foot is put down once. As on two legs (`walk`), a foot
on the ground stays where it was put whatever ease or pause `q` follows, and it is worked out once, in numpy, as one table.

A `Paces` says when in a round each foot lands and how much of the round it stays; the rest follows from the feet. The body goes
its way evenly, each foot is put down where it will have the middle of its stand under its own hip, the hips and the shoulders
sink and rise over the feet that carry them, and where the two pairs come together under the belly and go apart again, as in a
gallop, the back rounds and stretches. So a walk, a trot and a gallop are the same few lines, and between two of them there is a
third (`mix`)."""

from __future__ import annotations

import math
from dataclasses import dataclass, fields, replace
from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X

from .skeleton import Moves, Reach, Skeleton
from .stance import breathing
from .walk import GAITS, SOFT, Gait, Limbs, Sole, Walk, _Down, _smooth, _through

#: Rounds after the last foot has come down in which the body comes to rest.
SETTLE = .5
#: The share of a leg's stand in which its foot rolls off.
ROLLS = .45
#: By how many seconds one who goes along with another is behind; from how many legs a second it breaks into a run for that, and when it is all in one.
LATE, RUNS = .25, (2.0, 3.2)
#: How far apart in height the lowest ends of two pairs of limbs may be, in legs, for both to be legs.
ALIKE = .22


@dataclass(frozen=True)
class Paces:
    """A way of going on four legs. Lengths are shares of the leg's height, angles radians, times shares of a round, in which every foot
    comes down once."""

    stride: float = 1.45  #: how far it goes in a round
    pace: float = .95  #: rounds a second
    down: float = .64  #: how much of a round each foot is on the ground
    hind: tuple = (0.0, .5)  #: when the left and the right hind foot come down
    fore: tuple = (.25, .75)  #: and the fore feet
    lift: float = .13  #: how high a foot comes in the air
    fold: float = .75  #: how far the paw folds behind there
    toes_off: float = .5  #: how steep the foot stands as it leaves
    reach: float = 0.0  #: how far a foot in the air is flung behind where it left, and before where it lands
    bounce: float = -.012  #: how far hips and shoulders give over the feet that carry them; below 0 they rise over them
    rock: float = 0.0  #: how far the hips go up as the fore feet are down, and the shoulders over the hind feet, where a pair lands together
    arch: float = 0.0  #: how far the back rounds as the feet come together under the belly, and stretches as they part
    crouch: float = 0.0  #: how much lower the body goes all along
    neck: float = 0.0  #: how far the neck is lowered; below 0 it is raised
    head: float = 0.0  #: the head's own bow
    nod: float = .055  #: how far the neck goes down over each fore foot
    slide: float = .16  #: how much of a fore foot's way its shoulder blade goes along

    def but(self, **changes) -> "Paces":
        return replace(self, **changes)

    def pushed(self, by: float) -> "Paces":
        """The same said louder (above 1) or quieter."""
        grown = {n: by * getattr(self, n) for n in ("lift", "fold", "bounce", "rock", "arch", "crouch", "neck", "head", "nod", "slide", "reach")}
        return replace(self, **grown, toes_off=min(by * self.toes_off, 1.2), stride=self.stride * by ** .35)


NATURAL = Paces()
TROT = Paces(stride=2.05, pace=1.75, down=.43, hind=(0.0, .5), fore=(.5, 0.0), lift=.22, fold=1.0, toes_off=.6, bounce=.045, neck=-.06, nod=.02, slide=.18)
GALLOP = Paces(stride=4.0, pace=2.35, down=.25, hind=(0.0, .11), fore=(.43, .55), lift=.36, fold=1.25, toes_off=.9, reach=.2, bounce=.06, rock=.085, arch=.56,
               crouch=.05, neck=.22, head=-.12, nod=.05, slide=.26)
#: Ways of going on four legs by name; the names of a walk on two legs that mean the same are the same.
PACES: dict[str, Paces] = {
    "usual": NATURAL.pushed(1.3),
    "natural": NATURAL,
    "walk": NATURAL,
    "trot": TROT,
    "jog": TROT,
    "canter": Paces(stride=2.7, pace=1.6, down=.37, hind=(0.0, .28), fore=(.30, .58), lift=.27, fold=1.1, toes_off=.7, reach=.08, bounce=.05, rock=.07, arch=.2, neck=0.0,
                    nod=.07, slide=.2),
    "gallop": GALLOP,
    "run": GALLOP,
    "bound": Paces(stride=2.9, pace=1.9, down=.30, hind=(0.0, .03), fore=(.47, .53), lift=.34, fold=1.1, toes_off=.9, reach=.12, bounce=.08, rock=.14, arch=.5, neck=-.05,
                   nod=.04, slide=.2),
    "proud": TROT.but(stride=1.5, pace=1.25, down=.44, lift=.42, fold=1.35, bounce=.07, neck=-.32, head=.22, nod=.03),
    "happy": TROT.but(stride=1.8, pace=1.95, down=.38, lift=.32, fold=1.2, bounce=.09, neck=-.22, head=.05, nod=.07),
    "hurried": TROT.but(stride=1.8, pace=2.5, down=.46, lift=.17, bounce=.03, neck=.05),
    "tired": NATURAL.but(stride=1.0, pace=.7, down=.70, lift=.05, fold=.4, toes_off=.3, crouch=.05, neck=.8, head=-.1, nod=.13, bounce=.015),
    "sneaky": NATURAL.but(stride=1.15, pace=.55, down=.70, lift=.24, fold=1.2, crouch=.24, neck=.62, head=-.5, nod=.02, slide=.34, bounce=0.0),
}


class _Step(NamedTuple):
    """A foot's way through the air, from `off` to `on` along q, and how it stands before and after."""

    off: float
    on: float
    a: tuple  #: x, y and turn as it leaves
    b: _Down
    rolls: float  #: how long before `off` it begins to roll off
    high: float
    fold: float
    leave: float
    reach: float


class _Stands(dict):
    """How each foot stands, as it was drawn."""

    @property
    def drawn(self) -> bool:
        """On a level place, as high as it was drawn there."""
        heights = [y for _, y, _ in self.values()]
        return max(heights) - min(heights) < 1e-9 and not any(slope for *_, slope in self.values())


class _Way:
    """From standing to standing, along its own q."""

    def __init__(self, walk: "Going", by: float, gaits: Sequence[Paces], a: dict, start: float):
        self.walk, self.gaits, self.a, self.x0 = walk, tuple(gaits), a, start
        L = walk.leg
        self.falls, self.way = np.array([start, start + by]), 1 if by >= 0 else -1
        self.ramps = [.9 + .2 * max(g.stride - 2, 0) for g in (gaits[0], gaits[-1])]
        # As many rounds as its strides take for the way, one at the least; then the strides are what the way leaves for them.
        few, many = 1.0, 1.0
        self._pace(many)
        while self._gone[-1] * L < abs(by):
            many *= 2
            self._pace(many)
        for _ in range(40 if many > 1 else 0):
            self._pace((few + many) / 2)
            few, many = (self.round, many) if self._gone[-1] * L < abs(by) else (few, self.round)
        self._pace(many)
        self.steps, self.loud = max(1, round(self.round)), min(1.0, abs(by) / (self._gone[-1] * L))
        lifts = lambda foot, k: k - 1 + self._when(foot, k) + self._down_for(k - 1 + self._when(foot, k))  # noqa: E731
        free = min(walk.feet, key=lambda f: (lifts(f, 1) % 1 - lifts(walk.feet[0], 1) % 1) % 1) if walk.first is None else walk.first
        self.late = .04 - (lifts(free, 1) - 1)  # the first foot leaves at once
        self.swings = {}
        for foot in walk.feet:
            out, at = [], a[foot]
            for k in range(-2, 4 * self.steps + 8):
                on = k + self._when(foot, k) + self.late
                off = on - 1 + self._down_for(on - 1)
                if off < .039 if not out else off < out[-1].on:
                    continue
                g, down = self.at(on), self._down_for(on)
                q = np.linspace(min(out[-1].on + .1, off) if out else .04, off, 200)
                near = np.abs(self.along(q) - at[0]) <= .6 * self._span(g)  # it has stood where it is, and not under the middle of its way
                off = float(q[max(int(near.sum()) - 1, 0)])
                x = float(self.along(on + down / 2))
                last = abs(self.falls[1] - x) <= min(.2 * g.stride * self.loud, .4) * L and abs(self.falls[1] - self.along(on)) < .6 * self._span(g)
                b = walk.lands(foot, self.falls[1] if last else x)
                far = min(1.0, abs(b.x - at[0]) / (g.stride * L))
                if last and far < 1e-9 and abs(b.y - at[1]) < 1e-9:
                    break
                much, stood = .35 + .65 * far, off - (out[-1].on if out else 0)
                rolls = min(ROLLS * down, stood)
                out.append(_Step(off, on, at, b, rolls, g.lift * L * much, g.fold * much, g.toes_off * much * min(rolls / (.8 * ROLLS * down), 1.0),
                                 self.way * g.reach * L * far * self.loud))
                at = (b.x, b.y, b.slope)
                if last:
                    break
            self.swings[foot] = out
        self.closed = max([self.round, *(s[-1].on for s in self.swings.values() if s)])
        self.end = self.closed + SETTLE
        self.b = _Stands({f: (s[-1].b.x, s[-1].b.y, s[-1].b.slope) if s else a[f] for f, s in self.swings.items()})

    def _pace(self, rounds: float) -> None:
        """Has it take so many rounds; `_gone`: how far it has come then, in legs, at each of `_q`."""
        self.round = rounds
        self.ramp, self.halt = (r * min(1.0, rounds / sum(self.ramps)) for r in self.ramps)
        self._q = np.linspace(0, rounds, max(round(480 * rounds), 960) + 1)
        v = self.fast(self._q) * self.at(self._q).stride
        self._gone = np.r_[0.0, np.cumsum((v[1:] + v[:-1]) / 2 * np.diff(self._q))]

    def at(self, q) -> Paces:
        """How it goes at `q`: of several ways one after the other, each an equal share of the rounds, on the way from one to the next."""
        return over(self.gaits, np.clip(np.asarray(q, float) / self.round, 0, 1))

    def _when(self, foot: str, q) -> float:
        return self.walk.when(self.at(q))[foot]

    def _span(self, g: Paces) -> float:
        """How far the body goes while a foot stands, at the most."""
        return 1.08 * self.walk.leg * max(g.stride * g.down, .8)

    def fast(self, q):
        """How fast it goes, 1 at the most."""
        return _smooth(np.asarray(q, float) / self.ramp) * _smooth((self.round - np.asarray(q, float)) / self.halt)

    def _down_for(self, q) -> float:
        """How much of a round a foot that lands at `q` stays: slow, two feet and more are down; and it leaves before the body has gone
        farther past it than the leg reaches."""
        g = self.at(q)
        v, slow = float(self.fast(np.clip(q + 1.2, 0, self.round))) * self.loud, max(float(g.down), .62)
        d = np.linspace(.15, slow + (float(g.down) - slow) * v, 80)
        gone = np.abs(self.along(q + d) - self.along(q)) <= self._span(g)
        return float(d[gone][-1]) if gone[0] else .15

    def along(self, q):
        """How far the body is."""
        return self.falls[0] + (self.falls[1] - self.falls[0]) * np.interp(np.asarray(q, float), self._q, self._gone) / self._gone[-1]

    def seconds(self, q: np.ndarray) -> np.ndarray:
        middle = (q[1:] + q[:-1]) / 2
        slow = (1 + .7 * (1 - self.fast(middle)) * (middle < self.ramp)) / self.at(middle).pace
        return np.r_[0.0, np.cumsum(np.diff(q) * slow)]

    def _foot(self, foot: str, q: np.ndarray) -> tuple:
        """Where the end of a leg is from where it was drawn (x, y), its pitch, and how far it is in time from the ground."""
        a = self.a[foot]
        x, y, tilt, roll, air = a[0] + 0 * q, a[1] + 0 * q, a[2] + 0 * q, 0 * q, 0 * q
        for s in self.swings[foot]:
            before = (q >= s.off - s.rolls) & (q < s.off)
            roll[before] = s.leave * _smooth((q[before] - s.off + s.rolls) / s.rolls) ** 1.3
            up = (q >= s.off) & (q < s.on)
            u = (q[up] - s.off) / (s.on - s.off)
            flung = _through([0, .2, .5, .82, 1], [0, -.8, 0, 1, 0], u, [0, 0, 5, 0, 0])
            x[up] = s.a[0] + (s.b.x - s.a[0]) * _through([0, .5, 1], [0, .54, 1], u, [.5, 1.5, .1]) + s.reach * flung
            y[up] = s.a[1] + (s.b.y - s.a[1]) * _smooth(1.4 * u if s.b.y > s.a[1] else 1.4 * u - .4) + s.high * _through([0, .42, .78, 1], [0, 1, .5, 0], u, [2.4, 0, -1.7, -.8])
            tilt[up] = s.a[2] + (s.b.slope - s.a[2]) * _smooth(u)
            roll[up] = _through([0, .30, .66, .9, 1], [s.leave, s.leave + s.fold, .3 * s.fold, -.06 * s.fold, 0], u, [1.5 * s.fold, 0, -2.2 * s.fold, 0, 0])
            air[up] = np.minimum(q[up] - s.off, s.on - q[up])
            after = q >= s.on
            x[after], y[after], tilt[after], roll[after] = *s.b, 0.0
        return x, y, tilt, -self.walk.s * roll, air

    def rows(self, q: np.ndarray) -> dict[str, np.ndarray]:
        walk, g, L, s = self.walk, self.at(q), self.walk.leg, self.walk.s
        manner = _smooth(np.minimum(q / .8, (self.closed + .25 - q) / .9)) * (.45 + .55 * self.loud)  # all of it under way
        run = self.fast(q) * self.loud
        out = {"x": self.along(q)}
        feet = {f: self._foot(f, q) for f in walk.feet}
        rest = walk.of.rest
        # -- what each pair does under its end of the body
        carried, together = {}, {}
        when = walk.when(g)
        for p, pair in enumerate(walk.pairs):
            down = np.zeros_like(q)
            for foot in pair:
                for a, b in zip([None, *self.swings[foot]], [*self.swings[foot], None]):
                    begins, ends = (-.4 if a is None else a.on), (self.closed + .8 if b is None else b.off)
                    half = self.at(ends if b else begins).down / 2
                    middle = (begins + ends) / 2 if a and b else ends - half if b else begins + half
                    d = np.abs(q - middle)
                    down += np.where(d < .25, np.cos(2 * math.pi * d) ** 2, 0)
            carried[p] = down
            z = sum(np.exp(2j * math.pi * (when[f] + g.down / 2)) for f in pair) / len(pair)
            together[p] = abs(z), np.angle(z) / (2 * math.pi)
        beat = lambda p: together[p][0] * np.cos(2 * math.pi * (q - self.late - together[p][1]))  # noqa: E731
        ends = {}
        for p, pair in enumerate(walk.pairs):
            fore = p == len(walk.pairs) - 1
            other = beat(0 if fore else len(walk.pairs) - 1)
            want = manner * L * (-g.crouch - g.bounce * (carried[p] - .5)) + run * L * g.rock * other
            ground = self._ground(pair, q)
            tops, slack = [want + ground], _smooth(q / .3) * _smooth((self.end - q) / .4)
            for foot in pair:
                x, y, tilt, roll, air = feet[foot]
                hip, _, ankle, _ = walk.legs_of[foot]
                slide = np.clip((x - out["x"]) * g.slide * manner * (1.0 if fore else .35), -.3 * L, .3 * L) if walk.free[foot] else 0 * q
                out[f"{foot} slide"] = slide
                dx, dy = walk.ankle(foot, tilt + roll)
                out[f"{foot} x"], out[f"{foot} y"], out[f"{foot} turn"] = x + dx, y + dy, tilt + roll
                across = rest[ankle][0] + x + dx - (rest[hip][0] + out["x"] + slide)
                reach = (1 - SOFT * slack) * walk.long[foot] - .001 * L * slack
                top = rest[ankle][1] + y + dy + np.sqrt(np.maximum(reach ** 2 - across ** 2, (.3 * reach) ** 2)) - rest[hip][1]
                tops.append(top + .6 * L * _smooth(air / .12))
            ease = .02 * L * np.maximum(slack, 1e-3)
            least = np.minimum.reduce(tops)
            ends[p] = least - ease * np.log(sum(np.exp(-(t - least) / ease) for t in tops))
        hips, chest = ends[0], ends[len(walk.pairs) - 1]
        out["y"] = hips
        pitch = np.arcsin(np.clip((chest - hips) / walk.back_long, -.8, .8)) if walk.back_long else 0 * q
        offset = lambda pair: np.mean([feet[f][0] for f in pair], axis=0) - out["x"]  # noqa: E731
        arch = -s * g.arch * run * np.tanh(self.way * -(offset(walk.pairs[0]) - offset(walk.pairs[-1])) / (.8 * L))
        out["pitch"], out["arch"] = s * pitch, arch
        nod = carried[len(walk.pairs) - 1] - .5
        out["neck"] = -s * manner * (g.neck + g.nod * nod) - .6 * s * pitch
        out["head"] = -s * manner * g.head
        still = _smooth(1 - q / .5) + _smooth((q - self.closed + .1) / .6)
        out["still"], out["slack"], out["held"] = np.clip(still, 0, 1), _smooth(q / .3) * _smooth((self.end - q) / .4), 1 + 0 * q
        return out

    def _ground(self, pair, q) -> np.ndarray:
        """The ground's height as the body goes over it, under one end of it."""
        if self.walk.ground is None:
            return 0 * q
        knots, heights = [0.0], [np.mean([self.a[f][1] for f in pair])]
        for s in sorted((s for f in pair for s in self.swings[f]), key=lambda s: s.on):
            if s.on > knots[-1] + 1e-3:
                knots.append(s.on)
                heights.append(.5 * heights[-1] + .5 * s.b.y)
        knots.append(knots[-1] + .5)
        heights.append(np.mean([self.b[f][1] for f in pair]))
        return _through(knots, heights, q)


class Legs(Limbs):
    """Who is who in a figure on four legs or more: its pairs of legs, the hindmost first, and its back. A leg is the limb of a chain;
    what follows it there, a paw or a hoof, is what it stands on."""

    def __init__(self, of: Skeleton, pairs: Sequence[tuple[str, str]], back: str | None = None):
        self.of = s = of
        if not s.profile:
            raise ValueError("a figure on four legs is seen from the side as it goes: say `profile=\"right\"` or \"left\", the way it looks")
        self.s = s.profile
        chains = {c: (*s.limb(c), s.chains[c][-1]) for pair in pairs for c in pair}
        pairs = sorted(pairs, key=lambda pair: self.s * s.rest[chains[pair[0]][0]][0])
        self.pairs, self.legs_of = tuple(pairs), chains
        self.feet = tuple(c for pair in pairs for c in pair)
        self.legs, self.arms, self.arm_chains, self.hips = tuple(chains[f][:3] for f in self.feet), (), (), 0.0
        self.back = back if back is not None else s.back
        self.long = {f: sum(math.hypot(*s.bone(j)) for j in chains[f][1:3]) for f in self.feet}
        self.leg = float(np.mean([s.rest[chains[f][0]][1] - s.rest[chains[f][3]][1] for f in self.feet]))
        #: Whether a leg's upper joint is its own and can slide.
        self.free = {f: chains[f][0] in s.own[f] and s.parent[chains[f][0]] is not None for f in self.feet}
        spine = [j for j in s.find(self.back) if s.parent[j]] if self.back else []
        carrier = next((j for j in reversed(spine) if any(self._hangs(chains[f][0], j) for f in pairs[-1])), None)
        #: The joints of the back between the two girdles, and those after it.
        self.trunk = spine[:spine.index(carrier) + 1] if carrier else []
        self.after = spine[len(self.trunk):]
        self.back_long = abs(s.rest[carrier][0] - s.rest[s.root][0]) if carrier else 0.0

    def _hangs(self, joint: str, on: str) -> bool:
        while joint is not None and joint != on:
            joint = self.of.parent[joint]
        return joint == on

    @staticmethod
    def of_figure(of: Skeleton) -> "Legs | None":
        """The legs of a figure that stands on four or more; None for one that stands on two."""
        pairs, ends = [], []
        for c in of.chains:
            other = "right " + c.removeprefix("left ")
            if c.startswith("left ") and other in of.chains:
                try:
                    top, *_ = of.limb(c), of.limb(other)
                except ValueError:
                    continue
                pairs.append((c, other))
                ends.append((of.rest[of.chains[c][-1]][1], of.rest[top[0]][1]))
        if len(pairs) < 2:
            return None
        low = min(e for e, _ in ends)
        high = max(t - e for e, t in ends if e == low)
        down = [p for p, (e, _) in zip(pairs, ends) if e - low < ALIKE * high]
        return Legs(of, down) if len(down) > 1 and of.profile else None

    def ankle(self, foot: str, turn) -> tuple:
        """How far the ankle is moved as the foot is turned about what it stands on."""
        _, _, ankle, paw = self.legs_of[foot]
        (ax, ay), (px, py) = self.of.rest[ankle], self.of.rest[paw]
        x, y, c, s = ax - px, ay - py, np.cos(turn), np.sin(turn)
        return c * x - s * y - x, s * x + c * y - y

    def when(self, g: Paces) -> dict[str, float]:
        """When in a round each foot lands; of more than four, every other pair with the hind feet and the rest across from them."""
        pairs = [g.hind, g.fore] if len(self.pairs) == 2 else [(.5 * (k % 2), .5 - .5 * (k % 2)) for k in range(len(self.pairs))]
        return {f: t for pair, times in zip(self.pairs, pairs) for f, t in zip(pair, times)}

    def still(self) -> dict[str, float]:
        out = dict.fromkeys(("x", "y", "slack", "held", "pitch", "arch", "neck", "head"), 0.0) | {"still": 1.0}
        for f in self.feet:
            out |= dict.fromkeys((f"{f} {n}" for n in ("x", "y", "turn", "slide")), 0.0)
        return out

    def said(self, row, m=X, *, alive=None, much: float = 1.0) -> Moves:
        s, turn, swing, shift, reaches = self.of, {}, {}, {}, []
        n = len(self.trunk)
        for k, j in enumerate(self.trunk):  # the bones from the hips to the shoulders: up, and down again, as the back rounds
            share = 1.0 if n == 1 else 1 - 2 * k / (n - 1)
            swing[j] = (row["pitch"] if k == 0 else 0.0) + (.5 * row["arch"] * share if n > 1 else 0.0)
        if n == 1:
            turn[self.trunk[0]] = row["arch"]
        for k, j in enumerate(self.after):
            swing[j] = row["neck"] - (row["arch"] if n == 1 else 0.0) if k == 0 else 0.0
        if self.after:  # the head looks where it looked
            turn[self.after[-1]] = row["head"] - .75 * (row["neck"] + row["pitch"])
        for f, (hip, _, ankle) in zip(self.feet, self.legs):
            x, y = s.rest[ankle]
            reaches.append(Reach(ankle, (x + row[f"{f} x"], y + row[f"{f} y"]), weight=row["held"], bend=float(s.drawn_side(ankle)),
                                 soft=SOFT * row["slack"], turn=row[f"{f} turn"], cut=-math.pi))
            if self.free[f]:
                shift[hip] = (row[f"{f} slide"], 0.0)
        out = Moves(turn, swing, {}, shift, tuple(reaches), (row["x"], row["y"]))
        if alive is not None and self.back:
            out = out + breathing(s, alive, much * row["still"], back=self.back, m=m)
        return out


class Going(Legs, Walk):
    """The way of a figure on four legs: `by` a distance (below 0 backwards, as it looks) at its `gait`, one of `PACES` or a `Paces`, or
    several, one after the other. Used as a `walk.Walk` is."""

    def __init__(self, legs: Legs, by: float, gait: Paces | str | Sequence = "usual", *, ground: Callable[[float], float] | None = None, sole: Sole | None = None,
                 first: str | None = None, row: dict | None = None, **_):
        self.__dict__.update(legs.__dict__)
        self.ground, self._row, self.parts, self.stance = ground, row, (), None
        self._go(by, gait, first)

    def then(self, by: float, gait: Paces | str | Sequence = "usual", *, first: str | None = None, **_) -> "Going":
        out = object.__new__(Going)
        out.__dict__.update(self.__dict__)
        out._made = None
        out._go(by, gait, first)
        return out

    def _go(self, by, gait, first: str | None) -> None:
        self.first = None if first is None else next((f for f in self.feet if f == first or f.startswith(first + " ")), None)
        if first is not None and self.first is None:
            raise ValueError(f"first: a foot that begins, one of {', '.join(map(repr, self.feet))}, not {first!r}")
        gaits = [PACES[g] if isinstance(g, str) else g for g in ([gait] if isinstance(gait, (str, Paces)) else gait)]
        if not math.isfinite(by):
            raise ValueError(f"a walk goes a distance that is a number, not {by!r}")
        for g in gaits:
            most = .92 * min(self.long[f] / self.leg for f in self.feet) * 2 / max(g.down, .2)
            if g.stride > most:
                raise ValueError(f"a round {g.stride:g} legs long, each foot down for {g.down:g} of it, is too long for these legs: `stride` {most:.2g} at the most, or a smaller `down`")
        if self.parts:
            start, a = float(self.parts[-1].falls[-1]), self.parts[-1].b
        elif self._row is not None:
            r = self._row
            start, a = float(r["x"]), {}
            for f in self.feet:
                dx, dy = self.ankle(f, float(r[f"{f} turn"]))
                a[f] = float(r[f"{f} x"]) - dx, float(r[f"{f} y"]) - dy, float(r[f"{f} turn"])
        else:
            start, a = 0.0, {f: (d.x, d.y, d.slope) for f in self.feet for d in [self.lands(f, 0.0)]}
        self._add(_Way(self, float(by), gaits, a, start), None)

    def lands(self, foot: str, x: float) -> _Down:
        """How a foot stands x from where it was drawn."""
        if self.ground is None:
            return _Down(x, 0.0, 0.0)
        at = self.of.rest[self.legs_of[foot][3]][0]
        return _Down(x, float(self.ground(at + x)) - float(self.ground(at)), 0.0)


def mix(a: Gait | Paces, b: Gait | Paces, share: float) -> Gait | Paces:
    """The way of going between `a` (0) and `b` (1)."""
    if not isinstance(a, (Gait, Paces)) or type(a) is not type(b):
        raise TypeError(f"two of one kind mix, poses, `Gait`s or `Paces`, and not {a!r} and {b!r}")
    return blend([(a, 1 - share), (b, share)])


def as_fast(gait: Gait | Paces, fast: float, back: bool = False, told: Mapping = {}, stride: float = 1.0) -> Gait | Paces:
    """A way of going for one that is to go so many legs a second, `back`ward or ahead: longer steps and quicker ones, and a run where that is no walk any more. `told`: the numbers of it that stay.
    `stride`: how long the strides are that its four legs reach, against the usual ones."""
    if isinstance(gait, Paces):
        gait = min((gait, *(PACES[k].but(stride=stride * PACES[k].stride) for k in ("trot", "canter", "gallop"))), key=lambda g: abs(math.log(g.stride * g.pace / fast)) + .3 * (g is not gait))
    elif (runs := min(max((fast - RUNS[0]) / (RUNS[1] - RUNS[0]), 0.0), 1.0)) > 0:
        gait = mix(gait, GAITS["jog"], runs)
    gait = gait.backward() if back and isinstance(gait, Gait) else gait
    much = math.sqrt(fast / (gait.stride * gait.pace))
    return gait.but(**{"stride": gait.stride * much, "pace": gait.pace * much} | dict(told))


def over(gaits: Sequence[Gait | Paces], u) -> Gait | Paces:
    """The way of going at `u` of the way, from 0 to 1, which begins in the first and goes over into each of the others in turn, an equal part
    of the way for each."""
    n = len(gaits)
    if n == 1:
        return gaits[0]
    into = [1.0, *(_smooth((n * u - k) / .8 + .5) for k in range(1, n)), 0.0]
    return blend([(g, into[k] - into[k + 1]) for k, g in enumerate(gaits)])


def blend(parts: Sequence[tuple[Gait | Paces, float]]) -> Gait | Paces:
    """The way of going that has so much of each. When a foot comes down is a place in a round: from one to another it goes the short way."""
    kind, first = type(parts[0][0]), parts[0][0]

    def of(name):
        v = [getattr(g, name) for g, _ in parts]
        if not isinstance(v[0], tuple):
            return sum(x * share for x, (_, share) in zip(v, parts))
        return tuple(sum((x[k] - round(x[k] - at)) * share for x, (_, share) in zip(v, parts)) for k, at in enumerate(getattr(first, name)))

    return kind(**{f.name: of(f.name) for f in fields(kind)})


__all__ = ["Paces", "PACES", "Legs", "Going"]
