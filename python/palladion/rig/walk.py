"""A figure that walks: steps along a line or over a ground, for any figure with two legs.

**Everything is a function of `q`, the steps taken so far**, and of nothing else: 0 standing, `k` as the k-th step lands, `steps
+ 1` when the feet are closed and `end` when the arms have come to rest. So whatever ease, pause or live value `q` follows, a
foot on the ground stays where it was put. The foot is held by its sole, not by its ankle: it lands on the heel, rolls flat,
stands, and rolls off over the ball.

A `Gait` says how one walks, in numbers that don't know the figure: lengths are shares of the leg. Between any two gaits
there are others (`mix`), and one gait can be pushed.

A walk is worked out once, in numpy, as one table along q (`Walk.table`); in a frame a figure reads its row. What it says is
said in the skeleton's own controls, to be added to a pose, so that a figure can walk and wave."""

from __future__ import annotations

import math
from dataclasses import dataclass, fields, replace
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X

from .skeleton import SIDES, Reach, Skeleton, _list

#: Rows of the table a step: what lies between two is right to a thousandth of what the walk moves a joint by.
ROWS = 96
#: The share of a leg before straight in which it can't quite reach: the hips keep out of it while the foot is down.
SOFT = .004
#: Steps after the feet have closed, in which arms and back come to rest.
SETTLE = 1.5
#: How far a shoulder and a hip go forwards when the body is turned about its back by a radian, in legs.
SHOULDERS, HIPS = .19, .08


@dataclass(frozen=True)
class Gait:
    """A way of walking. Lengths are shares of the leg's, angles radians and positive forwards, places in a step shares of it."""

    stride: float = .74  #: the length of a step
    pace: float = 1.9  #: steps a second
    double: float = .22  #: the share of a step with both feet down; below 0 both are in the air for as much, and it is a run
    lift: float = .13  #: how high the sole comes in a swing
    toes_up: float = .40  #: the foot's pitch as the heel lands
    toes_off: float = .85  #: how steep it stands on its toes when it leaves
    bounce: float = .05  #: how far the knees give after a landing
    low: float = .22  #: where in a step the hips are lowest
    crouch: float = 0.0  #: how much lower the hips stay all along
    lean: float = .07  #: the back's slant
    rock: float = .03  #: how far it goes to and fro about that in a step
    curve: float = 0.0  #: a rounded back, from the hips to the neck; below 0 the chest is out
    head: float = 0.0  #: the head's own bow
    nod: float = .03  #: and its going up and down in a step
    swing: float = .46  #: the arms' swing, to either side of `arms`
    arms: float = -.02  #: where they swing about
    elbow: float = .24  #: the bend the elbows keep
    flex: float = .42  #: how much more they bend in front
    drag: float = .13  #: how much later the elbow comes than the shoulder, and the hand than the elbow
    twist: float = .30  #: the shoulders' turn about the back; the hips turn half as far the other way

    def but(self, **changes) -> "Gait":
        return replace(self, **changes)

    def pushed(self, by: float) -> "Gait":
        """The same walk said louder (above 1) or quieter: every swing, lift and slant `by` times as large."""
        grown = {n: by * getattr(self, n) for n in ("lift", "bounce", "lean", "rock", "curve", "head", "nod", "swing", "flex", "twist", "toes_up")}
        return replace(self, **grown, toes_off=min(by * self.toes_off, 1.35), stride=self.stride * by ** .35, drag=self.drag * by ** .5)


def mix(a: Gait, b: Gait, share: float) -> Gait:
    """The gait on the way from `a` (0) to `b` (1)."""
    return Gait(**{f.name: (1 - share) * getattr(a, f.name) + share * getattr(b, f.name) for f in fields(Gait)})


NATURAL = Gait()
#: Ways of walking by name.
GAITS: dict[str, Gait] = {
    "natural": NATURAL,
    "proud": Gait(stride=.80, pace=1.7, lift=.17, toes_up=.5, bounce=.045, lean=-.03, rock=.03, curve=-.16, head=-.10, swing=.62,
                  elbow=.30, flex=.50, twist=.36),
    "tired": Gait(stride=.50, pace=1.25, double=.34, lift=.05, toes_up=.12, toes_off=.55, bounce=.075, low=.28, crouch=.045, lean=.13,
                  rock=.05, curve=.42, head=.30, nod=.09, swing=.20, arms=.10, elbow=.10, flex=.12, drag=.24, twist=.16),
    "sneaky": Gait(stride=.66, pace=1.05, double=.10, lift=.34, toes_up=-.30, toes_off=1.0, bounce=.05, low=.30, crouch=.17, lean=.30,
                   rock=.07, curve=.34, head=-.30, nod=.04, swing=.30, arms=.55, elbow=1.25, flex=.30, drag=.10, twist=.30),
    "happy": Gait(stride=.72, pace=2.1, double=.12, lift=.22, toes_up=.55, toes_off=1.1, bounce=.115, low=.24, lean=.02, rock=.05,
                  curve=-.08, head=-.06, nod=.07, swing=.78, elbow=.45, flex=.75, drag=.17, twist=.44),
    "run": Gait(stride=1.35, pace=2.9, double=-.36, lift=.42, toes_up=.22, toes_off=1.15, bounce=.13, low=.32, crouch=.04, lean=.26,
                rock=.05, curve=.05, head=-.10, nod=.05, swing=.85, arms=.05, elbow=1.45, flex=.35, drag=.06, twist=.50),
}


def _smooth(u):
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


def _through(x, y, at, slopes=None):
    """The smooth curve through the points (x, y) that never passes beyond them; `slopes` where they are known."""
    x, y, at = np.asarray(x, float), np.asarray(y, float), np.asarray(at, float)
    h, m = np.diff(x), np.diff(y) / np.diff(x)
    if slopes is None:
        slopes = np.zeros_like(y)
        for i in range(1, len(y) - 1):
            if m[i - 1] * m[i] > 0:
                a, b = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
                slopes[i] = (a + b) / (a / m[i - 1] + b / m[i])
    slopes, u = np.asarray(slopes, float), np.clip(at, x[0], x[-1])
    i = np.clip(np.searchsorted(x, u, "right") - 1, 0, len(h) - 1)
    v = (u - x[i]) / h[i]
    return (y[i] * (1 + 2 * v) * (1 - v) ** 2 + h[i] * slopes[i] * v * (1 - v) ** 2 + y[i + 1] * v * v * (3 - 2 * v)
            + h[i] * slopes[i + 1] * v * v * (v - 1))


@dataclass(frozen=True)
class Sole:
    """A foot's shape as the ground meets it: the ankle's height over the sole, and from under the ankle back to the heel and
    forward to the ball."""

    ankle: float
    heel: float
    ball: float


class Moves(NamedTuple):
    """What a walk adds to a pose, for `Skeleton.solve`: controls by joint, the feet's reaches, and how far the root goes."""

    turn: dict
    swing: dict
    shift: dict
    reaches: tuple
    at: tuple


def together(*moves: Moves) -> Moves:
    """Walks that follow one another, each standing still while another goes: what they add in all. The feet's places are how
    far they are from their rest, so each walk is made as if it began where the figure was drawn."""
    first, *more = moves
    turn, swing, shift, feet, at = dict(first.turn), dict(first.swing), dict(first.shift), list(first.reaches), first.at
    for m in more:
        for into, add in ((turn, m.turn), (swing, m.swing)):
            for j, v in add.items():
                into[j] = into[j] + v if j in into else v
        for j, (x, y) in m.shift.items():
            shift[j] = (shift[j][0] + x, shift[j][1] + y) if j in shift else (x, y)
        for i, (a, b) in enumerate(zip(feet, m.reaches)):
            if a.end != b.end:
                raise ValueError("the walks are of two figures, or of other legs")
            feet[i] = replace(a, to=(a.to[0] + b.to[0] - b.rest[0], a.to[1] + b.to[1] - b.rest[1]), weight=a.weight + b.weight,
                              turn=a.turn + b.turn)
        at = at[0] + m.at[0], at[1] + m.at[1]
    return Moves(turn, swing, shift, tuple(feet), at)


@dataclass(frozen=True)
class Step(Reach):
    """A foot's reach, which knows where the foot stands at rest."""

    rest: tuple = (0.0, 0.0)


class Walk:
    """The steps of a figure. It goes `by` a distance (below 0: to the left), or puts its feet down at `falls`, how far each
    step has brought it, one after another. `ground` is the ground's height at a place x of the figure's own space.
    `legs`, `arms` and `back` name the chains when they are not the ones that hang lowest, the other pair and the one from the
    root. `first`: the foot that begins. `facing`: the side the figure looks to, 1 or -1, when it isn't the way it goes."""

    def __init__(self, of: Skeleton, by: float | None = None, gait: Gait | str = NATURAL, *, falls: Sequence[float] | None = None,
                 ground: Callable[[float], float] | None = None, sole: Sole | None = None, first: str = "left",
                 legs: str | None = None, arms: str | None = None, back: str | None = None, facing: int | None = None):
        if isinstance(gait, str):
            if gait not in GAITS:
                raise ValueError(f"no way of walking is called {gait!r}; there are {_list(GAITS)}")
            gait = GAITS[gait]
        if first not in SIDES:
            raise ValueError(f"first: a figure begins with its left foot or its right one, not {first!r}")
        if (by is None) == (falls is None):
            raise ValueError("a walk is given a distance, or where its steps fall")
        self.of, self.gait, self.first = of, gait, first
        self.legs, self.arms, self.back = self._limbs(legs, arms, back)
        self.leg = min(self._long(c) for c in self.legs)
        if falls is None:
            n = max(1, round(abs(by) / (gait.stride * self.leg)))
            falls = [by * (k + 1) / n for k in range(n)]
        self.falls = np.r_[0.0, np.asarray(falls, dtype=float)]
        if len(self.falls) < 2 or not np.all(np.isfinite(self.falls)):
            raise ValueError("a walk takes at least one step, to a place that is a number")
        self.steps = len(self.falls) - 1
        self.way = 1 if self.falls[-1] >= 0 else -1
        self.facing = facing or self.way
        self.closed = self.steps + 1.0
        self.end = self.closed + SETTLE
        self.sole = sole or Sole(.10 * self.leg, .07 * self.leg, .15 * self.leg)
        self.ground = ground
        self._made: X.SampledTable | None = None

    # -- who is who ------------------------------------------------------------------------
    def _limbs(self, legs, arms, back):
        s = self.of
        pairs = {c.removeprefix("left "): (c, "right " + c.removeprefix("left ")) for c in s.chains
                 if c.startswith("left ") and "right " + c.removeprefix("left ") in s.chains}
        reaching = {n: p for n, p in pairs.items() if len(s.chains[p[0]]) >= 3}

        def named(what, name, among):
            if name not in among:
                raise ValueError(f"{what}: the figure has no such pair of limbs as {name!r}; there are {_list(among) or 'none'}")
            return among[name]

        if legs is None:
            down = {n: s.rest[s.chains[p[0]][-1]][1] for n, p in reaching.items()}
            if not down:
                raise ValueError("a figure walks on two legs: name a chain of at least two bones in `sides`")
            legs = min(down, key=down.get)
        out = named("legs", legs, reaching)
        rest = {n: p for n, p in reaching.items() if n != legs}
        if arms is None and rest:
            arms = max(rest, key=lambda n: s.rest[s.chains[rest[n][0]][-1]][1])
        if back is None:
            back = next((c for c, js in s.chains.items() if js[0] == s.root and not c.startswith(SIDES)), None)
        elif back not in s.chains:
            raise ValueError(f"back: there is no chain {back!r}; there are {_list(s.chains)}")
        return out, named("arms", arms, rest) if arms else (), back

    def _side(self, chain: str) -> int:
        """The side a chain's last bend goes to at rest, 1 left of the way along it; 0 where it is straight."""
        (ax, ay), (bx, by) = (self.of.bone(j) for j in self.of.chains[chain][-2:])
        turned = bx * ay - by * ax
        return int(np.sign(turned)) if abs(turned) > 1e-6 * (ax * ax + ay * ay) else 0

    def _long(self, chain: str) -> float:
        return sum(math.hypot(*self.of.bone(j)) for j in self.of.chains[chain][-2:])

    @property
    def seconds(self) -> float:
        """How long it takes at the gait's pace, the arms' coming to rest included."""
        return self.end / self.gait.pace

    # -- the feet --------------------------------------------------------------------------
    def _height(self, x) -> np.ndarray:
        if self.ground is None:
            return np.zeros(np.shape(x))
        return np.vectorize(lambda v: float(self.ground(float(v))), otypes=[float])(x)

    def _amount(self, q) -> np.ndarray:
        """How much of the walk's manner there is: none standing, all of it from the first landing to the last."""
        return _smooth(np.minimum(q, self.closed - q))

    def _foot(self, side: int, q: np.ndarray) -> tuple[np.ndarray, ...]:
        """The foot of a side through q: how far its ankle is from its place at rest (x, y), its pitch, counterclockwise, and how
        far it is in time from the ground, in steps."""
        g, f, L, n = self.gait, self.sole, self.leg, self.steps
        end = self.of.chains[self.legs[side]][-1]
        x_rest = self.of.rest[end][0]
        level = float(self._height(x_rest))
        lands = [k for k in range(1, n + 2) if (k % 2 == 1) == (SIDES[side] == self.first)]
        mine = [0, *lands]  # the steps by which it stands anew, 0 where it stood
        go = [float(self.falls[min(k, n)]) for k in mine]
        up = [float(self._height(x_rest + x)) - level for x in go]
        d = .01 * L
        slope = [math.atan2(float(self._height(x_rest + x + d) - self._height(x_rest + x - d)), 2 * d) if i else 0.0
                 for i, x in enumerate(go)]
        x, y, roll, tilt, air = go[0] + 0 * q, up[0] + 0 * q, 0 * q, slope[0] + 0 * q, 0 * q
        step = np.abs(np.diff(self.falls)).mean()
        rise = min(.27 + g.double, .49 * (1 + g.double)) if g.double > 0 else .6 * (1 + g.double)  # so long before it leaves the heel goes up
        for i, k in enumerate(lands):
            far = abs(go[i + 1] - go[i]) / max(2 * step, 1e-9)  # the first swing and the last are shorter
            much = .35 + .65 * min(far, 1.0)
            off, on = k - 1 + max(g.double, -.45), float(k)
            if k == 1:
                off = max(off, .18)
            leave, land = -g.toes_off * much, (g.toes_up * much if k <= n else 0.0)
            took = min(rise, off - .05) if k == 1 else rise
            before = (q >= off - took) & (q < off)
            u = (q[before] - off + took) / took
            roll[before] = np.minimum(roll[before], 0) + leave * _smooth(u) ** 1.2
            s = (q >= off) & (q < on)
            u = (q[s] - off) / (on - off)
            e = _through([0, .5, 1], [0, .53, 1], u, [.35, 1.55, .12])
            x[s] = go[i] + (go[i + 1] - go[i]) * e
            tilt[s] = slope[i] + (slope[i + 1] - slope[i]) * _smooth(u)
            # A foot first folds away behind, then opens towards the ground.
            roll[s] = _through([0, .22, .62, .86, 1], [leave, leave * (1.05 if g.double >= 0 else 1.25), leave * .12, land, land], u)
            high = g.lift * L * (.45 + .55 * min(far, 1.0)) * _through([0, .36, .74, 1], [0, 1, .42, 0], u, [2.2, 0, -1.6, -.9])
            line = up[i] + (up[i + 1] - up[i]) * _smooth(1.4 * u if up[i + 1] > up[i] else 1.4 * u - .4)
            if self.ground is not None:
                # What stands in its way it steps over, heel to ball.
                shape = _smooth(np.minimum(u, 1 - u) / .3)
                under = np.max([self._height(x_rest + x[s] + self.facing * d) for d in np.linspace(-f.heel, f.ball, 4)], axis=0)
                over = np.where((u > .1) & (u < .92), (under - level - line - high) / np.maximum(shape, 1e-3), 0.0)
                line = line + shape * max(float(over.max(initial=0.0)), 0.0)
            y[s] = line + high
            air[s] = np.minimum(q[s] - off, on - q[s])
            after = q >= on
            x[after], y[after], tilt[after] = go[i + 1], up[i + 1], slope[i + 1]
            roll[after] = land * np.clip(1 - (q[after] - on) / .2, 0, 1) ** 2
        # The sole turns about the heel while the toes are up and about the ball while the heel is. In the air it goes from
        # the one to the other with its pitch, smoothly.
        about = np.where(roll > 0, -f.heel, f.ball)
        c, s = np.cos(roll), np.sin(roll)
        ax, ay = about - about * c - f.ankle * s, -about * s + f.ankle * c
        ax = self.facing * ax
        c, s = np.cos(tilt), np.sin(tilt)
        return x + c * ax - s * ay, y + s * ax + c * ay - f.ankle, self.facing * roll + tilt, air

    # -- the body --------------------------------------------------------------------------
    def _along(self, values: np.ndarray, q: np.ndarray) -> np.ndarray:
        """What is midway between the two feet as each lands and at rest at both ends, `values` one a fall."""
        early = max(-self.gait.double, 0) / 2  # a runner's foot lands nearer to under the body, which is over it halfway through
        knots = np.r_[0.0, np.arange(1, self.steps + 1) - early, self.closed]
        mid = np.r_[values[0], (values[:-1] + values[1:]) / 2, values[-1]]
        return _through(knots, mid, q, np.r_[0.0, np.diff(values), 0.0])

    def rows(self, q) -> dict[str, np.ndarray]:
        """The walk in numbers at each of `q`."""
        q = np.atleast_1d(np.asarray(q, dtype=float))
        g, L, w = self.gait, self.leg, self.facing
        at, manner, beat = np.minimum(q, self.closed), self._amount(q), math.pi * (q - (self.first == "right"))
        # The arms and the shoulders go on a little after the feet have closed.
        rest = _smooth(q) * np.where(q > self.steps, np.exp(-1.5 * np.maximum(q - self.steps, 0) ** 1.5), 1) * _smooth((self.end - q) / SETTLE * 1.5)
        to_fro = lambda late=0.0: np.cos(beat - math.pi * late)  # noqa: E731  1 as the right foot lands in front
        out: dict[str, np.ndarray] = {}
        root = self.of.rest[self.of.root]
        x = self._along(self.falls, at)
        out["x"] = x
        turned = self.way * g.twist * rest * to_fro(.04)
        tops, feet = [], []
        for side, chain in enumerate(self.legs):
            fx, fy, pitch, air = self._foot(side, q)
            feet.append((fx, fy, pitch))
            js = self.of.chains[chain]
            hip, foot = self.of.rest[js[-3]], self.of.rest[js[-1]]
            hip_x = hip[0] + x + (-HIPS if side == 0 else HIPS) * L * turned
            reach = (1 - SOFT) * self._long(chain) - .001 * L
            across = foot[0] + fx - hip_x
            top = foot[1] + fy + np.sqrt(np.maximum(reach * reach - across * across, (.3 * reach) ** 2)) - (hip[1] - root[1])
            tops.append(top + .5 * L * _smooth(air / .3))
        ground = np.zeros_like(q)
        if self.ground is not None:
            place = root[0] + self.falls
            ground = self._along(self._height(place) - self._height(root[0]), at)
        stand = root[1] + ground - manner * L * (g.crouch + g.bounce * (1 + np.cos(2 * math.pi * (q - g.low))) / 2)
        ease = .012 * L * np.maximum(manner, .02)
        least = np.minimum.reduce([stand, *tops])
        y = least - ease * np.log(sum(np.exp(-(t - least) / ease) for t in (stand, *tops)))
        # Standing it is the figure as drawn, straight legs and all: the reach takes over before a foot has moved, and gives
        # back once both have closed.
        out["held"] = held = _smooth(q / .05) * _smooth((self.closed + .1 - q) / .1)
        out["y"] = ground + held * (y - root[1] - ground)
        for name, chain in zip(SIDES, self.legs):  # and the knees go to the side it walks to
            out[f"{name} knee"] = self._side(chain) + (w - self._side(chain)) * _smooth(q / .3) * _smooth((self.closed + .1 - q) / .3)
        for name, (fx, fy, pitch) in zip(SIDES, feet):
            out[f"{name} foot x"], out[f"{name} foot y"], out[f"{name} foot turn"] = fx, fy, pitch
        step = 2 * math.pi * q
        early = _smooth(1.25 * at) * _smooth(1.1 * (self.closed - at))
        settle = -.6 * g.lean * _smooth((q - self.steps) / .8) * _smooth((self.end - q) / 1.2)  # back over the feet, and past
        out["lean"] = -w * (early * g.lean + manner * g.rock * np.cos(step - .2 * math.pi) + settle)
        out["curve"] = -w * early * g.curve
        out["head"] = -w * (early * g.head + manner * g.nod * np.cos(step - .75 * math.pi))
        out["twist"] = turned
        for name, sign in zip(SIDES, (self.way, -self.way)):  # an arm goes with the leg across from it
            out[f"{name} arm"] = sign * g.swing * rest * to_fro() + w * early * g.arms
            out[f"{name} elbow"] = w * (early * g.elbow + g.flex * rest * (.5 + .5 * sign * w * to_fro(g.drag)))
            out[f"{name} hand"] = sign * .35 * g.swing * rest * to_fro(2 * g.drag)
        return out

    # -- in a scene ------------------------------------------------------------------------
    def table(self) -> X.SampledTable:
        """The walk as one table along q."""
        if self._made is None:
            q = np.linspace(0, self.end, round(self.end * ROWS) + 1)
            rows = self.rows(q)
            self._names = tuple(rows)
            self._made = X.SampledTable(0.0, self.end, np.stack(list(rows.values()), axis=1))
        return self._made

    def moves(self, q, m=X) -> Moves:
        """What the walk adds to a pose at `q`, a number (`m=numpy`) or an expression."""
        if m is X:
            table = self.table()
            row = {n: X.sampled(table, q, i) for i, n in enumerate(self._names)}
        else:
            row = {n: float(v[0]) for n, v in self.rows(q).items()}
        s, turn, swing, shift, reaches = self.of, {}, {}, {}, []
        if self.back:
            spine = [j for j in s.own[self.back] if j != s.root]
            for k, j in enumerate(spine):
                swing[j] = row["curve"] * (1 / len(spine)) + (row["lean"] if k == 0 else 0.0)
            # The head looks where it looked: it takes back most of what the back does.
            turn[spine[-1]] = row["head"] - .8 * row["lean"] - .9 * row["curve"]
        for name, chain in zip(SIDES, self.arms):
            js = s.chains[chain][-3:]
            sign = s.side[js[0]]
            turn[js[0]] = sign * (row[f"{name} arm"] - .7 * row["lean"] - .5 * row["curve"])
            turn[js[1]] = sign * row[f"{name} elbow"]
            turn[js[2]] = sign * row[f"{name} hand"]
            shift[js[0]] = ((sign if name == "left" else -sign) * SHOULDERS * self.leg * row["twist"], 0.0)
        for name, chain in zip(SIDES, self.legs):
            hip, _, foot = s.chains[chain][-3:]
            x, y = s.rest[foot]
            reaches.append(Step(foot, (x + row[f"{name} foot x"], y + row[f"{name} foot y"]), weight=row["held"],
                                 bend=float(self.facing) if self._side(chain) == self.facing else row[f"{name} knee"], soft=SOFT, turn=row[f"{name} foot turn"] * s.side[foot],
                                rest=(x, y)))
            shift[hip] = ((-1 if name == "left" else 1) * s.side[hip] * HIPS * self.leg * row["twist"], 0.0)
        return Moves(turn, swing, shift, tuple(reaches), (row["x"], row["y"]))
