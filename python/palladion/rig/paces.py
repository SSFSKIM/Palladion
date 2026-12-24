"""A figure that goes on four legs, or on more: a horse, a dog, a fox, a beetle.

**Everything is a function of `q`, the rounds gone so far**: in a round every foot is put down once. As on two legs (`walk`), a foot
on the ground stays where it was put whatever ease or pause `q` follows, and it is worked out once, in numpy, as one table.

A `Paces` says when in a round each foot lands and how much of the round it stays; the rest follows from the feet. The body goes
its way evenly, each foot is put down where it will have the middle of its stand under its own hip, the hips and the shoulders
sink and rise over the feet that carry them, and where the two pairs come together under the belly and go apart again, as in a
gallop, the back rounds and stretches. So a walk, a trot and a gallop are the same few lines, and between two of them there is a
third (`walk.mix`)."""

from __future__ import annotations

import math
from dataclasses import dataclass, fields, replace
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X

from .skeleton import SIDES, Moves, Reach, Skeleton
from .stance import breathing
from .walk import SOFT, Limbs, Sole, Walk, _Down, _smooth, _through

#: Rounds after the last foot has come down in which the body comes to rest.
SETTLE = .5
#: The share of a leg's stand in which its foot rolls off.
ROLLS = .45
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
        grown = {n: by * getattr(self, n) for n in ("lift", "fold", "bounce", "rock", "arch", "crouch", "neck", "head", "nod", "slide")}
        return replace(self, **grown, toes_off=min(by * self.toes_off, 1.2), stride=self.stride * by ** .35)


NATURAL = Paces()
TROT = Paces(stride=2.05, pace=1.75, down=.43, hind=(0.0, .5), fore=(.5, 0.0), lift=.22, fold=1.0, toes_off=.6, bounce=.045, neck=-.06, nod=.02, slide=.18)
GALLOP = Paces(stride=4.0, pace=2.35, down=.25, hind=(0.0, .11), fore=(.43, .55), lift=.34, fold=1.25, toes_off=.8, bounce=.05, rock=.075, arch=.34, crouch=.05,
               neck=.22, head=-.12, nod=.05, slide=.22)
#: Ways of going on four legs by name; the names of a walk on two legs that mean the same are the same.
PACES: dict[str, Paces] = {
    "usual": NATURAL.pushed(1.3),
    "natural": NATURAL,
    "walk": NATURAL,
    "trot": TROT,
    "jog": TROT,
    "canter": Paces(stride=2.7, pace=1.6, down=.37, hind=(0.0, .28), fore=(.30, .58), lift=.27, fold=1.1, toes_off=.7, bounce=.05, rock=.07, arch=.13, neck=0.0,
                    nod=.07, slide=.2),
    "gallop": GALLOP,
    "run": GALLOP,
    "bound": Paces(stride=2.9, pace=1.9, down=.30, hind=(0.0, .03), fore=(.47, .53), lift=.34, fold=1.1, toes_off=.9, bounce=.08, rock=.14, arch=.36, neck=-.05,
                   nod=.04, slide=.2),
    "proud": TROT.but(stride=1.5, pace=1.25, down=.44, lift=.42, fold=1.35, bounce=.07, neck=-.32, head=.22, nod=.03),
    "happy": TROT.but(stride=1.8, pace=1.95, down=.38, lift=.32, fold=1.2, bounce=.09, neck=-.22, head=.05, nod=.07),
    "hurried": TROT.but(stride=1.8, pace=2.5, down=.46, lift=.17, bounce=.03, neck=.05),
    "tired": NATURAL.but(stride=1.0, pace=.7, down=.70, lift=.05, fold=.4, toes_off=.3, crouch=.05, neck=.55, head=-.05, nod=.13, bounce=.015),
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


class _Stands(dict):
    """How each foot stands, as it was drawn."""

    drawn = True


class _Way:
    """From standing to standing, along its own q."""

    def __init__(self, walk: "Going", by: float, gait: Paces, a: dict, start: float):
        self.walk, self.gait, self.a, self.x0 = walk, gait, a, start
        L, stride = walk.leg, gait.stride * walk.leg
        self.falls = np.array([start, start + by])
        self.ramp = .9 + .2 * max(gait.stride - 2, 0)
        self.round = max(abs(by) / stride + self.ramp, 1.0)
        self.ramp = min(self.ramp, self.round / 2)
        self.way = 1 if by >= 0 else -1
        self.steps, self.loud = max(1, round(self.round)), min(1.0, abs(by) / (self.round - self.ramp) / stride)
        when = walk.when(gait)
        lifts = lambda foot, k: k + when[foot] - (1 - self._down_for(k + when[foot]))  # noqa: E731
        free = min(when, key=lambda f: (lifts(f, 1) % 1 - lifts(walk.feet[0], 1) % 1) % 1) if walk.first is None else walk.first
        late = .04 - (lifts(free, 1) - 1)  # the first foot leaves at once
        self.swings = {}
        for i, foot in enumerate(walk.feet):
            out, at = [], a[foot]
            for k in range(-2, 4 * self.steps + 8):
                on = k + when[foot] + late
                down = self._down_for(on)
                off = on - (1 - down)
                if off < .039 if not out else off < out[-1].on:
                    continue
                x = float(self.along(on + down / 2))
                last = abs(self.falls[1] - x) < .2 * stride * self.loud
                b = walk.lands(foot, self.falls[1] if last else x)
                far = min(1.0, abs(b.x - at[0]) / stride)
                if last and far < 1e-9 and abs(b.y - at[1]) < 1e-9:
                    break
                much = .35 + .65 * far
                out.append(_Step(off, on, at, b, min(ROLLS * down, off), gait.lift * L * much, gait.fold * much, gait.toes_off * much))
                at = (b.x, b.y, b.slope)
                if last:
                    break
            self.swings[foot] = out
        self.closed = max([self.round, *(s[-1].on for s in self.swings.values() if s)])
        self.end = self.closed + SETTLE
        self.b = _Stands({f: (s[-1].b.x, s[-1].b.y, s[-1].b.slope) if s else a[f] for f, s in self.swings.items()})

    def fast(self, q):
        """How fast it goes, 1 at the most."""
        return _smooth(np.asarray(q, float) / self.ramp) * _smooth((self.round - np.asarray(q, float)) / self.ramp)

    def _down_for(self, q) -> float:
        """How much of the round a foot that lands at `q` stays: slow, two feet and more are down."""
        v, slow = float(self.fast(np.clip(q + .2, 0, self.round))) * self.loud, max(self.gait.down, .62)
        return slow + (self.gait.down - slow) * v

    def along(self, q):
        """How far the body is."""
        gone = lambda c: self.ramp * (lambda u: u ** 3 - u ** 4 / 2)(np.clip(c / self.ramp, 0, 1)) + np.maximum(c - self.ramp, 0)  # noqa: E731
        q = np.clip(np.asarray(q, float), 0, self.round)
        half = self.round / 2
        s = np.where(q <= half, gone(np.minimum(q, half)), 2 * gone(half) - gone(np.minimum(self.round - q, half)))
        return self.falls[0] + (self.falls[1] - self.falls[0]) * s / (2 * gone(half))

    def seconds(self, q: np.ndarray) -> np.ndarray:
        middle = (q[1:] + q[:-1]) / 2
        slow = (1 + .7 * (1 - self.fast(middle)) * (middle < self.ramp)) / self.gait.pace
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
            x[up] = s.a[0] + (s.b.x - s.a[0]) * _through([0, .5, 1], [0, .54, 1], u, [.5, 1.5, .1])
            y[up] = s.a[1] + (s.b.y - s.a[1]) * _smooth(1.4 * u if s.b.y > s.a[1] else 1.4 * u - .4) + s.high * _through([0, .42, .78, 1], [0, 1, .5, 0], u, [2.4, 0, -1.7, -.8])
            tilt[up] = s.a[2] + (s.b.slope - s.a[2]) * _smooth(u)
            roll[up] = _through([0, .30, .66, .9, 1], [s.leave, s.leave + s.fold, .3 * s.fold, -.06 * s.fold, 0], u, [1.5 * s.fold, 0, -2.2 * s.fold, 0, 0])
            air[up] = np.minimum(q[up] - s.off, s.on - q[up])
            after = q >= s.on
            x[after], y[after], tilt[after], roll[after] = *s.b, 0.0
        return x, y, tilt, -self.walk.s * roll, air

    def rows(self, q: np.ndarray) -> dict[str, np.ndarray]:
        walk, g, L, s = self.walk, self.gait, self.walk.leg, self.walk.s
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
                    middle = (begins + ends) / 2 if a and b else ends - g.down / 2 if b else begins + g.down / 2
                    d = np.abs(q - middle)
                    down += np.where(d < .25, np.cos(2 * math.pi * d) ** 2, 0)
            carried[p] = down
            z = sum(np.exp(2j * math.pi * (when[f] + g.down / 2)) for f in pair) / len(pair)
            together[p] = abs(z), float(np.angle(z)) / (2 * math.pi)
        late = next((w[0].on - when[f] for f, w in self.swings.items() if w), 0.0)
        beat = lambda p: together[p][0] * np.cos(2 * math.pi * (q - late - together[p][1]))  # noqa: E731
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
        self.back = back if back is not None else next((c for c, js in s.chains.items() if js[0] == s.root and not c.startswith(SIDES)), None)
        self.long = {f: sum(math.hypot(*s.bone(j)) for j in chains[f][1:3]) for f in self.feet}
        self.leg = float(np.mean([s.rest[chains[f][0]][1] - s.rest[chains[f][3]][1] for f in self.feet]))
        #: Whether a leg's upper joint is its own and can slide.
        self.free = {f: chains[f][0] in s.own[f] and s.parent[chains[f][0]] is not None for f in self.feet}
        spine = [j for j in s.own[self.back] if s.parent[j]] if self.back else []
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
        return {f: float(t) for pair, times in zip(self.pairs, pairs) for f, t in zip(pair, times)}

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
            reaches.append(Reach(ankle, (x + row[f"{f} x"], y + row[f"{f} y"]), weight=row["held"], bend=float(s.bends(ankle) or s.drawn_side(ankle)),
                                 soft=SOFT * row["slack"], turn=row[f"{f} turn"], cut=-math.pi))
            if self.free[f]:
                shift[hip] = (row[f"{f} slide"], 0.0)
        out = Moves(turn, swing, {}, shift, tuple(reaches), (row["x"], row["y"]))
        if alive is not None and self.back:
            out = out + breathing(s, alive, much * row["still"], back=self.back, m=m)
        return out


class Going(Legs, Walk):
    """The way of a figure on four legs: `by` a distance (below 0 backwards, as it looks) at its `gait`, one of `PACES` or a `Paces`. Used
    as a `walk.Walk` is."""

    def __init__(self, legs: Legs, by: float, gait: Paces | str = "usual", *, ground: Callable[[float], float] | None = None, sole: Sole | None = None,
                 first: str | None = None, row: dict | None = None, **_):
        self.__dict__.update(legs.__dict__)
        self.ground, self._row, self.first, self.parts, self.stance = ground, row, None, (), None
        if first is not None:
            hits = [f for f in self.feet if f == first or f.startswith(first + " ")]
            if not hits:
                raise ValueError(f"first: a foot that begins, one of {', '.join(map(repr, self.feet))}, not {first!r}")
            self.first = hits[0]
        self._go(by, gait)

    def then(self, by: float, gait: Paces | str = "usual", **_) -> "Going":
        out = object.__new__(Going)
        out.__dict__.update(self.__dict__)
        out._made = None
        out._go(by, gait)
        return out

    def _go(self, by, gait) -> None:
        if isinstance(gait, str):
            gait = PACES[gait]
        if not isinstance(gait, Paces):
            raise TypeError(f"a figure on four legs goes at a `Paces`, not at {gait!r}")
        if not math.isfinite(by):
            raise ValueError(f"a walk goes a distance that is a number, not {by!r}")
        most = .92 * min(self.long[f] / self.leg for f in self.feet) * 2 / max(gait.down, .2)
        if gait.stride > most:
            raise ValueError(f"a round {gait.stride:g} legs long, each foot down for {gait.down:g} of it, is too long for these legs: `stride` {most:.2g} at the most, or a smaller `down`")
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
        self._add(_Way(self, float(by), gait, a, start), None)

    def lands(self, foot: str, x: float) -> _Down:
        """How a foot stands x from where it was drawn."""
        if self.ground is None:
            return _Down(x, 0.0, 0.0)
        at = self.of.rest[self.legs_of[foot][3]][0]
        return _Down(x, float(self.ground(at + x)) - float(self.ground(at)), 0.0)


def mix(a: Paces, b: Paces, share: float) -> Paces:
    """The way on the way from `a` (0) to `b` (1)."""
    def of(x, y):
        return tuple(of(p, q) for p, q in zip(x, y)) if isinstance(x, tuple) else (1 - share) * x + share * y

    return Paces(**{f.name: of(getattr(a, f.name), getattr(b, f.name)) for f in fields(Paces)})


__all__ = ["Paces", "PACES", "Legs", "Going"]
