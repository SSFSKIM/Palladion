"""A figure that walks and stands: steps along a line or over a ground, for any figure with two legs.

**Everything is a function of `q`, the steps taken so far**, and of nothing else: 0 standing, `k` as the k-th step lands, `steps
+ 1` when the feet are closed, and 1.5 more until the arms have come to rest. So whatever ease, pause or live value `q` follows,
a foot on the ground stays where it was put. The foot is held by its sole, not by its ankle: it lands on the heel, rolls flat,
stands, and rolls off over the ball.

A `Gait` says how one walks, in numbers that don't know the figure: lengths are shares of the leg. Between any two gaits
there are others (`paces.mix`), one gait can be pushed, and each step may have its own, so that a walk grows into a run.

Between walks a figure stands, as it was drawn or in a `stance.Stance`, which the last steps bring it into. `then` and `stand` go
on from there: it is all one walk along one q, worked out once, in numpy, as one table (`Walk.table`); in a frame a figure
reads its row. What it says is said in the skeleton's own controls (`skeleton.Moves`), to be added to a pose, so that a figure
can walk and wave."""

from __future__ import annotations

import math
from dataclasses import dataclass, fields, replace
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X

from .skeleton import HIPS as HALF, SHOULDERS, SIDES, Moves, Reach, Skeleton, _list
from .stance import Stance, breathing

#: Rows of the table a step: what lies between two is right to a thousandth of what the walk moves a joint by.
ROWS = 96
#: The share of a leg before straight in which it can't quite reach: the hips keep out of it while the foot is down.
SOFT = .004
#: The hips come down to this share of a leg over a foot on the ground and no lower, so no foot can stand farther before or behind them.
DEEP = .3
#: Steps after the feet have closed, in which arms and back come to rest; and after the weight has gone to the other leg.
SETTLE, SETTLED = 1.5, .5
#: How many times its gait's stride a step of a walk may be so that the walk comes out even; past that there is one step more.
LONGEST = 1.15
#: How much longer the very beginning of a walk takes than the same share of a step under way.
SETS_OFF = 1.0
#: The seconds in which it goes there.
SHIFT = .7
#: How far an open hand hangs from a level forearm.
HANGS = .30
#: How much farther apart the feet of a figure stand that is seen from the side: nearer, and its two legs are one thick one.
ASIDE = 1.8
#: How far the body goes over the foot that carries it with a step to the side, in legs.
ASIDE_SWAYS = .085
#: How far a hip goes back as the shoulders are turned by a radian, in legs: the hips turn half as far, the other way.
HIPS = HALF / 2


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
    swing: float = .36  #: the arms' swing, to either side of `arms`
    arms: float = -.10  #: where they swing about: an arm goes farther back than forwards, and before him the elbow leads
    elbow: float = .22  #: the bend the elbows keep
    flex: float = .34  #: how much more they bend in front
    hang: float = HANGS  #: how far an open hand hangs from a level forearm
    drag: float = .13  #: how much later the elbow comes than the shoulder, and the hand than the elbow
    twist: float = .30  #: the shoulders' turn about the back; the hips turn half as far the other way
    uneven: float = .12  #: how much more the left arm swings than the right one, which bends more: no two arms do quite the same
    fist: float = 0.0  #: 1 for hands that are closed: of a hand that has a drawing called "fist", that one is seen

    def but(self, **changes) -> "Gait":
        return replace(self, **changes)

    def pushed(self, by: float) -> "Gait":
        """The same walk said louder (above 1) or quieter: every swing, lift and slant `by` times as large."""
        grown = {n: by * getattr(self, n) for n in ("lift", "bounce", "lean", "rock", "curve", "head", "nod", "swing", "flex", "twist", "toes_up")}
        return replace(self, **grown, toes_off=min(by * self.toes_off, 1.35), stride=self.stride * by ** .35, drag=self.drag * by ** .5)

    def backward(self) -> "Gait":
        """The same manner of one who walks backward and sees no ground there: short steps with bent knees, the toes feel for it and come down first and the heel after, and it is the heel that leaves it last; the trunk stays before the hips.
        A foot that leaves by its heel is no longer for that, as one on its toes is: with longer steps or straighter legs the hips would sink over it and spring up as it goes."""
        return replace(self, stride=.6 * self.stride, pace=.92 * self.pace, crouch=self.crouch + .03, lift=.7 * self.lift, toes_up=-.38 - .1 * max(self.toes_up, 0), toes_off=-.16,
                       lean=abs(self.lean) + .05, swing=.45 * self.swing, twist=.5 * self.twist, flex=.6 * self.flex, bounce=.8 * self.bounce)

    def aside(self) -> "Gait":
        """The same manner of one who faces us and goes to the side: the nearer foot goes out, half as far, and the other comes beside it. What goes to and fro in a walk is not seen from there:
        the feet come up a little, flat, the arms hardly leave the body, and the trunk goes from one foot over the other."""
        return replace(self, stride=.5 * self.stride, pace=1.2 * self.pace, double=min(max(self.double, .12), .4), lift=.6 * self.lift, toes_up=.08, toes_off=.16, lean=0.0, curve=0.0, head=0.0, nod=0.0,
                       bounce=.9 * self.bounce, swing=.45 * self.swing, arms=0.0, elbow=0.0, twist=0.0)


NATURAL = Gait()
#: What a figure walks like when nothing is said: past life, so that it reads at a glance, and short of a manner (the owner's
#: choice among six, 2026-12-24).
USUAL = NATURAL.pushed(1.3)
#: Ways of walking by name. Each can be pushed further or held back (`pushed`), and any two mixed (`paces.mix`).
GAITS: dict[str, Gait] = {
    "usual": USUAL,
    "natural": NATURAL,
    "proud": Gait(stride=.80, pace=1.7, lift=.17, toes_up=.5, bounce=.045, lean=-.03, rock=.03, curve=-.16, head=-.10, swing=.60,
                  elbow=.20, flex=.36, twist=.36, arms=-.06),
    "tired": Gait(stride=.50, pace=1.25, double=.34, lift=.05, toes_up=.12, toes_off=.55, bounce=.075, low=.28, crouch=.045, lean=.13,
                  rock=.05, curve=.42, head=.30, nod=.09, swing=.20, arms=.10, elbow=.10, flex=.12, drag=.24, twist=.16),
    "sneaky": Gait(stride=.66, pace=1.05, double=.10, lift=.34, toes_up=-.30, toes_off=1.0, bounce=.05, low=.30, crouch=.17, lean=.30,
                   rock=.07, curve=.34, head=-.30, nod=.04, swing=.16, arms=-.15, elbow=2.05, flex=.25, hang=.70, drag=.10, twist=.22, uneven=.34),
    "happy": Gait(stride=.72, pace=2.1, double=.12, lift=.22, toes_up=.55, toes_off=1.1, bounce=.115, low=.24, lean=.02, rock=.05,
                  curve=-.08, head=-.06, nod=.07, swing=.70, elbow=.20, flex=.36, drag=.17, twist=.44, arms=-.06),
    "strut": Gait(stride=.76, pace=1.65, lift=.17, toes_up=.50, bounce=.075, lean=-.08, rock=.05, curve=-.12, head=-.02, nod=.06, swing=.66, arms=-.02,
                  elbow=.24, flex=.24, drag=.20, twist=.54),
    "march": Gait(stride=.70, pace=2.0, double=.18, lift=.36, toes_up=.22, toes_off=.55, bounce=.03, lean=-.01, rock=.01, curve=-.15, head=-.05,
                  nod=.01, swing=.80, elbow=.06, flex=.14, drag=.02, twist=.12, uneven=0.0, fist=1.0),
    "stomp": Gait(stride=.80, pace=2.3, double=.16, lift=.25, toes_up=.30, toes_off=.75, bounce=.10, low=.15, crouch=.03, lean=.20, rock=.05,
                  curve=.14, head=-.02, nod=.08, swing=.60, arms=.05, elbow=1.05, flex=.22, drag=.04, twist=.44, fist=1.0),
    "shy": Gait(stride=.38, pace=1.6, double=.30, lift=.045, toes_up=.10, toes_off=.45, bounce=.025, lean=.03, rock=.015, curve=.26, head=.30,
                nod=.03, swing=.08, arms=.16, elbow=.62, flex=.05, drag=.08, twist=.09),
    "old": Gait(stride=.34, pace=1.25, double=.40, lift=.035, toes_up=.06, toes_off=.38, bounce=.03, crouch=.07, lean=.20, rock=.03, curve=.62,
                head=-.30, nod=.05, swing=.12, arms=.18, elbow=.55, flex=.06, drag=.12, twist=.10),
    "hurried": Gait(stride=.88, pace=2.7, double=.08, lift=.17, toes_up=.42, toes_off=1.0, bounce=.05, lean=.17, rock=.03, curve=.08, head=-.10,
                    nod=.04, swing=.52, elbow=1.20, flex=.30, drag=.06, twist=.36, fist=1.0),
    "jog": Gait(stride=.98, pace=2.7, double=-.20, lift=.30, toes_up=.18, toes_off=1.0, bounce=.10, low=.30, crouch=.03, lean=.14, rock=.04,
                curve=.02, head=-.04, nod=.05, swing=.58, arms=.04, elbow=1.35, flex=.28, drag=.07, twist=.38, fist=1.0),
    "run": Gait(stride=1.35, pace=2.9, double=-.36, lift=.42, toes_up=.22, toes_off=1.15, bounce=.13, low=.32, crouch=.04, lean=.26,
                rock=.05, curve=.05, head=-.10, nod=.05, swing=.85, arms=.05, elbow=1.45, flex=.35, drag=.06, twist=.50, fist=1.0),
}


def _smooth(u):
    u = np.clip(u, 0, 1)
    return u * u * (3 - 2 * u)


def blurred(v, wide):
    """A row of numbers, each the mean of those about it, weighed by a bell so many rows wide."""
    n = max(int(3 * wide), 1)
    bell = np.exp(-.5 * (np.arange(-n, n + 1) / max(wide, 1e-6)) ** 2)
    return np.convolve(np.pad(v, n, mode="edge"), bell / bell.sum(), "valid")


def in_time(q, s, t, keeps: tuple, steps: int, ready: float, a_step: float) -> tuple:
    """The seconds at which its steps come, for one that is to be so far at so many seconds (`keeps`: how far, and when), from those `t` at which it would take them by itself: from its first step
    to its last those of the way, before and after its own; and how long it waits first. `s`: how far it is at each of `q`."""
    far, times = keeps
    edge = .35 * float(s[-1]) / max(steps, 1)
    inside = (s > edge) & (s < s[-1] - edge)
    if inside.sum() < 4:
        return t, max(float(np.interp(.5 * s[-1], far, times)) - float(np.interp(.5 * s[-1], np.maximum.accumulate(s), t)) - ready, 0.0)
    want, own = np.interp(s, far * float(s[-1]) / far[-1], times), np.gradient(t)
    pace = np.where(inside, np.clip(np.gradient(want), .45 * own, 2.5 * own), own)
    pace = blurred(pace, .25 * a_step)
    out = np.r_[0.0, np.cumsum((pace[1:] + pace[:-1]) / 2)]
    first = float((want - out)[inside].mean()) - ready
    if first < 0:  # it has no time to wait: its first steps are quick ones
        out = out + first * _smooth(q / 2.5)
        first = 0.0
    return out, first


def aside_steps(how: Sequence[Gait], leg: float, by: float) -> tuple[list, list]:
    """The steps to the side by which one goes so far who faces us, in one manner or in several, one after the other: where they fall, and the gait of each. Every second one closes the feet."""
    from .paces import over  # which is made of this module

    long = [g.aside().stride for g in how]
    n = max(round(k := abs(by) / (leg * sum(long) / len(long))), math.ceil(k / LONGEST - 1e-9), 1)
    gaits = [over(how, (k + .5) / (2 * n)).aside() for k in range(2 * n)]
    wide = np.array([1 + .09 * math.cos(2.4 * k) for k in range(n)])  # no two are quite alike
    gaits = [g.but(lift=g.lift * float(wide[k // 2]) ** 2) for k, g in enumerate(gaits)]
    return np.repeat(by * np.cumsum(wide) / wide.sum(), 2).tolist(), gaits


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


class _Down(NamedTuple):
    """A foot that stands: how far from its place at rest, how high its sole is under the ankle, and how steep."""

    x: float
    y: float
    slope: float


class _Stood(NamedTuple):
    """A figure that stands at a place, in numbers. All that comes in twos is left, right."""

    feet: tuple[_Down, _Down]
    x: float  #: the root's place against where it walks, and its height
    y: float
    hips: tuple[float, float]  #: how much higher each hip is than its place on the root
    knees: tuple[float, float]  #: the side they are on
    body: dict  #: angles by row
    drawn: bool  #: it is the figure as drawn
    on: str  #: the leg that carries it


class _Swing(NamedTuple):
    """A foot's way through the air from `off` to `on` along q; its heel goes up `took` before."""

    off: float
    on: float
    took: float
    a: _Down
    b: _Down
    leave: float  #: its pitch, toes down, as it leaves, and toes up as it lands
    land: float
    high: float
    behind: float  #: how much farther the foot folds behind after it has left
    over: tuple | None  #: how much higher it goes over what stands in its way: shares of the swing, and heights


class _Part:
    """From standing to standing: steps to `falls`, or the weight's way from one stance to another. Along its own q."""

    def __init__(self, walk: "Walk", falls: np.ndarray, gaits: tuple[Gait, ...], first: str, facing: int, a: _Stood, b: _Stood, aside: bool = False):
        self.walk, self.falls, self.gaits, self.first, self.facing, self.a, self.b, self.aside = walk, falls, gaits, first, facing, a, b, aside
        self.steps = n = len(falls) - 1
        self.closed = float(n) if aside else n + 1.0  # the last step to the side has closed them already
        self.end = self.closed + (SETTLE if n else SETTLED)
        self.way = 1 if falls[-1] >= falls[0] else -1
        self.swings = tuple(self._swings(side) for side in (0, 1))
        landed = [self._at(side, k) for k in range(1, n + 1) for side in (0, 1) if self._lands(side, k)]
        self.heights = np.array([a.y, *(d.y for d in landed)])

    def _lands(self, side: int, k: int) -> bool:
        return (k % 2 == 1) == (SIDES[side] == self.first)

    def _at(self, side: int, k: int) -> _Down:
        return self.b.feet[side] if k >= self.steps else self.walk._down(side, float(self.falls[k]), self.facing)

    def _swings(self, side: int) -> tuple[_Swing, ...]:
        L, n, out, a = self.walk.leg, self.steps, [], self.a.feet[side]
        if not n:  # the weight goes over; a foot that has another place in the new stance steps there, the first one first
            b, early = self.b.feet[side], SIDES[side] == self.first
            if max(abs(b.x - a.x), abs(b.y - a.y)) < 1e-9 * L:
                return ()
            return (self._swing(side, .12 if early else .55, .50 if early else .95, .1, a, b, .5, 0.0, .05 * L, 1.0),)
        step = np.abs(np.diff(self.falls)).mean()
        for k in (k for k in range(1, round(self.closed) + 1) if self._lands(side, k)):
            g, b = self.gaits[min(k, n) - 1], self._at(side, k)
            far = min(abs(b.x - a.x) / max(2 * step, 1e-9), 1.0)  # the first swing and the last are shorter
            much, off = .35 + .65 * far, k - 1 + max(g.double, -.45)
            rise = min(.27 + g.double, .49 * (1 + g.double)) if g.double > 0 else .6 * (1 + g.double)
            if k == 1:
                off = max(off, .18)
                rise = min(rise, off - .05)
            out.append(self._swing(side, off, float(k), rise, a, b, g.toes_off * much, g.toes_up * much if k <= n else 0.0,
                                   g.lift * L * (.45 + .55 * far), 1.05 if g.double >= 0 else 1.25))
            a = b
        return tuple(out)

    def _swing(self, side, off, on, took, a, b, leave, land, high, behind) -> _Swing:
        """The swing that also clears the ground between, heel to ball: what the way is short of anywhere it is lifted by, on a
        line as a string would be drawn taut over it."""
        s = _Swing(off, on, took, a, b, -leave, land, high, behind, None)
        if self.walk.ground is None:
            return s
        u = np.linspace(.04, .96, 47)
        x, y = self._way(s, u)
        under = self.walk._heights(side, x, self.facing).max(axis=0)
        short = np.where(under > y + 1e-9, under - y + .008 * self.walk.leg, 0.0)
        if not short.any():
            return s
        hull: list[tuple] = []
        for p in [(0.0, 0.0), *zip(u[short > 0], short[short > 0]), (1.0, 0.0)]:
            while len(hull) > 1 and (hull[-1][1] - hull[-2][1]) * (p[0] - hull[-2][0]) <= (p[1] - hull[-2][1]) * (hull[-1][0] - hull[-2][0]):
                hull.pop()
            hull.append(p)
        return s._replace(over=tuple(np.array(hull).T))

    @staticmethod
    def _way(s: _Swing, u: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """The sole's place through a swing, u from 0 to 1."""
        x = s.a.x + (s.b.x - s.a.x) * _through([0, .5, 1], [0, .53, 1], u, [.35, 1.55, .12])
        y = s.a.y + (s.b.y - s.a.y) * _smooth(1.4 * u if s.b.y > s.a.y else 1.4 * u - .4)
        y = y + s.high * _through([0, .36, .74, 1], [0, 1, .42, 0], u, [2.2, 0, -1.6, -.9])
        return x, y if s.over is None else y + _through(*s.over, u)

    def _foot(self, side: int, q: np.ndarray) -> tuple[np.ndarray, ...]:
        """The foot of a side through q: how far its ankle is from its place at rest (x, y), its pitch, counterclockwise, how
        far it is in time from the ground, in steps, and how far its toes are bent from it. They stay flat on the ground while the heel comes
        up, trail as the foot folds away, and are held up as it lands."""
        f, a = self.walk.sole, self.a.feet[side]
        x, y, tilt, roll, air = a.x + 0 * q, a.y + 0 * q, a.slope + 0 * q, 0 * q, 0 * q
        toes = 0 * q
        for s in self.swings[side]:
            before = (q >= s.off - s.took) & (q < s.off)
            roll[before] = np.minimum(roll[before], 0) + s.leave * _smooth((q[before] - s.off + s.took) / s.took) ** 1.2
            toes[before] = np.maximum(-roll[before], 0)
            up = (q >= s.off) & (q < s.on)
            u = (q[up] - s.off) / (s.on - s.off)
            x[up], y[up] = self._way(s, u)
            tilt[up] = s.a.slope + (s.b.slope - s.a.slope) * _smooth(u)
            # A foot first folds away behind, then opens towards the ground.
            roll[up] = _through([0, .22, .62, .86, 1], [s.leave, s.leave * s.behind, s.leave * .12, s.land, s.land], u)
            air[up] = np.minimum(q[up] - s.off, s.on - q[up])
            toes[up] = _through([0, .3, .8, 1], [max(-s.leave, 0), .3 * min(s.leave, 0), .5 * s.land, .3 * s.land if s.leave <= 0 else -s.land], u)
            after = q >= s.on
            x[after], y[after], tilt[after] = s.b
            roll[after] = s.land * np.clip(1 - (q[after] - s.on) / (.2 if s.leave <= 0 else .5), 0, 1) ** 2  # who goes backward lets himself down onto the heel
            toes[after] = .3 * roll[after] if s.leave <= 0 else -roll[after]
        # The sole turns about the heel while the toes are up and about the ball while the heel is. In the air it goes from
        # the one to the other with its pitch, smoothly.
        ball, over = self.walk.ball  # which is as high over the ground as the joint of the toes, where there is one
        about, over = np.where(roll > 0, -f.heel, ball), np.where(roll > 0, 0.0, over)
        c, s = np.cos(roll), np.sin(roll)
        ax, ay = self.facing * (about - about * c - (f.ankle - over) * s), over - about * s + (f.ankle - over) * c
        if self.walk.ground is None and self.walk.toes[side] is not None and ball > 0:  # no toe goes under the ground, however the foot hangs over it
            free = y + ay + ball * s - (f.ankle - self.walk.ball[1]) * c - self.walk.ball[1]
            least = -np.arcsin(np.clip(free / ball, 0, 1)) - roll
            toes = np.maximum(toes, least)
        c, s = np.cos(tilt), np.sin(tilt)
        return x + c * ax - s * ay, y + s * ax + c * ay - f.ankle, self.facing * roll + tilt, air, self.facing * toes

    # -- the body --------------------------------------------------------------------------
    def _gait(self, q) -> Gait:
        """The gait at q, its numbers going from each step's to the next one's."""
        if len({*self.gaits}) == 1:
            return self.gaits[0]
        at = np.arange(self.steps) + .5
        return Gait(**{f.name: _through(at, [getattr(g, f.name) for g in self.gaits], q) for f in fields(Gait)})

    def _along(self, values: np.ndarray, a: float, b: float, q: np.ndarray) -> np.ndarray:
        """What is midway between the two feet as each lands, `values` one a fall; it begins at `a`, and once the feet are closed
        goes on over the leg that carries, to `b`."""
        if not self.steps:
            return _through([0.0, 1.15], [a, b], q)
        # A runner's foot lands nearer to under the body, which is over it halfway through.
        if self.aside:  # the last step has closed the feet
            return _through(np.r_[np.arange(self.steps + 1.0), self.closed + .9], np.r_[a, (values[:-1] + values[1:]) / 2, b], q)
        knots = np.r_[0.0, np.arange(1, self.steps + 1) - [max(-g.double, 0) / 2 for g in self.gaits], self.closed, self.closed + .9]
        far = b - values[-1]
        slopes = np.r_[0.0, np.diff(values), .6 * far / .9 if far * (values[-1] - values[-2]) > 0 else 0.0, 0.0]
        return _through(knots, np.r_[a, (values[:-1] + values[1:]) / 2, values[-1] + .4 * far, b], q, slopes)

    def rows(self, q: np.ndarray) -> dict[str, np.ndarray]:
        walk, a, b, n, w, L = self.walk, self.a, self.b, self.steps, self.facing, self.walk.leg
        g, walks, root = self._gait(q), float(n > 0), walk.of.rest[walk.of.root]
        since = np.maximum(q - n, 0)
        manner = walks * _smooth(np.minimum(q, self.closed - q))  # all of it from the first landing to the last
        held_on = walks * _smooth(1.25 * q) * _smooth(1.1 * (self.closed - q))
        # The arms and the shoulders go on a little after the feet have closed.
        rest = walks * _smooth(q) * np.where(q > n, np.exp(-1.5 * since ** 1.5), 1) * _smooth((self.end - q) / SETTLE * 1.5)
        beat = math.pi * (q - (self.first == "right"))
        to_fro = lambda late=0.0: np.cos(beat - math.pi * late)  # noqa: E731  1 as the right foot lands in front
        into = _smooth((q - self.closed + .4) / 1.3) if n else _smooth(q / 1.2)  # how much it stands as it will
        out_of = 1 - _smooth(q / .9) if n else 1 - into
        stood = lambda x, y: out_of * x + into * y  # noqa: E731
        out: dict[str, np.ndarray] = {"still": out_of + into if n else 1 + 0 * q}

        out["x"] = x = self._along(self.falls, self.falls[0] + a.x, self.falls[-1] + b.x, q)
        turned = self.way * g.twist * rest * to_fro(.04)
        # A leg on the ground keeps a little from straight, so that no knee snaps. Standing as drawn it is the drawing, straight legs
        # and all, and there is no slack; the feet are held all the while.
        slack = (_smooth(q / .3) if a.drawn else 1.0 + 0 * q) * (_smooth((self.end - q) / .4) if b.drawn else 1.0)
        hips = [stood(a.hips[i], b.hips[i]) for i in (0, 1)]
        if self.aside:  # the weight is over the foot that stays before the other leaves, and its hip is the higher one
            over = self.way * manner * np.cos(math.pi * (q - 1.45))  # -1 over the foot behind, 1 over the one that went out
            out["x"] = x = x + ASIDE_SWAYS * L * over
            hips = [h + np.sign(walk.of.side[walk.legs[i][2]]) * .3 * ASIDE_SWAYS * L * over for i, h in enumerate(hips)]
        tops, feet = [], []
        for side, (hip, _, foot) in enumerate(walk.legs):
            fx, fy, pitch, air, toes = self._foot(side, q)
            feet.append((fx, fy, pitch, toes))
            hip, foot = walk.of.rest[hip], walk.of.rest[foot]
            reach = (1 - SOFT * slack) * walk._long(side) - .001 * L * slack
            across = foot[0] + fx - (hip[0] + x + (-1 if side == 0 else 1) * walk.hips * L * (2 * np.sin(turned / 2) if walk.of.profile else turned))
            top = foot[1] + fy + np.sqrt(np.maximum(reach * reach - across * across, (DEEP * reach) ** 2)) - (hip[1] - root[1]) - hips[side]
            tops.append(top + .5 * L * _smooth(air / .3))
        ground = self._along(self.heights, a.y, b.y, q) if walk.ground is not None else np.zeros_like(q)
        stand = root[1] + ground - manner * L * (g.crouch + g.bounce * (1 + np.cos(2 * math.pi * (q - g.low))) / 2)
        ease = .012 * L * np.maximum(manner, .02) * np.maximum(slack, 1e-9)
        least = np.minimum.reduce([stand, *tops])
        y = least - ease * np.log(sum(np.exp(-(t - least) / ease) for t in (stand, *tops)))
        out["slack"], out["held"] = slack, 1 + 0 * q
        out["y"] = y - root[1]
        for i, name in enumerate(SIDES):
            # And the knees go to the side it walks to: of a leg drawn nearly straight before it bends, so that none snaps through.
            nearly = abs(walk.of.drawn_turn(walk.legs[i][2])) < .15
            go, stop = _smooth(q / (.08 if a.drawn and nearly else .3)), _smooth((self.closed + .1 - q) / .3)
            to = .25 * walk.of.side[walk.legs[i][2]] if self.aside else w  # of one who faces us they come towards us, and a little out
            out[f"{name} knee"] = np.where(q < self.closed / 2, a.knees[i] + (to - a.knees[i]) * go, b.knees[i] + (to - b.knees[i]) * stop) if n else \
                stood(a.knees[i], b.knees[i])
            out[f"{name} hip"] = hips[i]
            out[f"{name} foot x"], out[f"{name} foot y"], out[f"{name} foot turn"], out[f"{name} toes"] = feet[i]

        step = 2 * math.pi * q
        settle = -.6 * g.lean * walks * _smooth((q - n) / .8) * _smooth((self.end - q) / 1.2)  # back over the feet, and past
        out["lean"] = -w * (held_on * g.lean + manner * g.rock * np.cos(step - .2 * math.pi) + settle)
        out["curve"] = -w * held_on * g.curve
        out["twist"], out["about"] = turned, self.way * turned
        for name, sign in zip(SIDES, (self.way, -self.way)):  # an arm goes with the leg across from it
            more = 1 + (.5 if name == "left" else -.5) * g.uneven
            late = g.drag + .25 * g.uneven * (name == "left")
            out[f"{name} arm"] = sign * more * g.swing * rest * to_fro() + w * held_on * g.arms
            out[f"{name} elbow"] = w * (held_on * g.elbow * (2 - more) + g.flex * (2 - more) * rest * (.5 + .5 * sign * w * to_fro(late)))
            # The hand trails behind the forearm on the way, and one that isn't closed hangs from it as it comes up.
            up = np.sin(np.clip(w * (out[f"{name} arm"] + out[f"{name} elbow"]), 0, .5 * math.pi))
            out[f"{name} hand"] = sign * .4 * g.swing * rest * to_fro(.35 + 1.5 * late) - w * rest * (1 - g.fist) * g.hang * up
        if self.aside:  # the trunk is over the foot that stays, then over the one that went out, the shoulders against the hips, and the arms leave the body as the feet part
            out["lean"], out["curve"] = -1.2 * g.rock * over, 2.0 * g.rock * over
            for name, arm in zip(SIDES, walk.arms):
                side, late, more = walk.of.side[arm[2]], .2 + .22 * (name == "left"), 1 + (1.3 if name == "left" else -1.3) * g.uneven
                gone = lambda by: math.pi * np.clip(q - by, 0, n)  # noqa: E731  its own way through the steps, so much later
                out[f"{name} arm"] = side * g.swing * more * (.5 - .5 * np.cos(gone(late)))
                out[f"{name} elbow"] = -side * .7 * g.swing * (.5 - .5 * np.cos(gone(late + .3)))
                out[f"{name} hand"] = -side * .35 * g.swing * np.sin(gone(late + .2))
        out["fist"] = g.fist * walks * _smooth(2 * q) * _smooth(2 * (self.closed + .2 - q))
        out["head"] = -w * (held_on * g.head + manner * g.nod * np.cos(step - .75 * math.pi))
        out["neck"] = w * manner * g.rock * np.cos(step - .55 * math.pi)  # the upper back goes the other way after the lower one
        for name in ("loin", "chest", "neck", "head", "left arm", "right arm", "left elbow", "right elbow"):
            out[name] = out.get(name, 0.0) + stood(a.body.get(name, 0.0), b.body.get(name, 0.0))
        return out

    def seconds(self, q: np.ndarray) -> np.ndarray:
        """When it is at each of a rising row of q that begins at 0."""
        if not self.steps:
            return q * SHIFT
        middle = (q[1:] + q[:-1]) / 2
        slow = 1 / (self._gait(middle).pace * np.ones(len(q) - 1))
        if self.walk._row is None:  # what stands has to get going: its first foot leaves later and slower
            slow = slow * (1 + SETS_OFF * (1 - _smooth(middle / .6)))
        return np.r_[0.0, np.cumsum(np.diff(q) * slow)]


class Limbs:
    """Who is who in a figure that walks: its legs, its arms and its back; and what a walk's numbers say of them. `legs`, `arms`
    and `back` name the chains when they are not the ones that hang lowest, the other pair and the one from the root."""

    def __init__(self, of: Skeleton, legs: str | None = None, arms: str | None = None, back: str | None = None):
        self.of = s = of
        pairs: dict = {}
        for c in s.chains:
            name, other = c.removeprefix("left "), "right " + c.removeprefix("left ")
            if c != name and other in s.chains:
                try:
                    pairs[name] = s.limb(c), s.limb(other)
                except ValueError:  # it has one bone, an ear or a foot by itself
                    pass
        height = lambda n: s.rest[pairs[n][0][2]][1]  # noqa: E731

        def named(what, name, among):
            if name not in among:
                raise ValueError(f"{what}: the figure has no such pair of limbs as {name!r}; there are {_list(among) or 'none'}")
            return among[name]

        if legs is None and not pairs:
            raise ValueError("a figure walks on two legs: name a chain of at least two bones in `sides`")
        legs = legs or min(pairs, key=height)
        #: The joints of each side's leg, hip, knee and foot, and of its arm.
        self.legs = named("legs", legs, pairs)
        rest = {n: p for n, p in pairs.items() if n != legs}
        arms = arms or (max(rest, key=height) if rest else None)
        self.arms = named("arms", arms, rest) if arms else ()
        self.arm_chains = tuple(f"{side} {arms}" for side in SIDES) if arms else ()
        if back is None:
            back = s.back
        elif back not in s.chains:
            raise ValueError(f"back: there is no chain {back!r}; there are {_list(s.chains)}")
        self.back = back
        #: How far the hips go to and fro with the shoulders' turn, in legs; none where the legs have one joint for both.
        self.hips = HIPS if self.legs[0][0] != self.legs[1][0] else 0.0
        self.leg = min(self._long(side) for side in (0, 1))
        #: The joint of each side's leg after the foot, about which its toes bend; none where the leg ends at the foot.
        self.toes = tuple(next((j for c, js in s.chains.items() if hip in js or knee in js for a, j in zip(js, js[1:]) if a == foot), None)
                          for hip, knee, foot in self.legs)

    def _long(self, side: int) -> float:
        return sum(math.hypot(*self.of.bone(j)) for j in self.legs[side][1:])

    def still(self) -> dict[str, float]:
        """The numbers of a walk (`Walk.rows`) for the figure as it was drawn, its feet held by nothing."""
        out = dict.fromkeys(("x", "y", "slack", "held", "lean", "curve", "twist", "about", "fist", "loin", "chest", "neck", "head"), 0.0) | {"still": 1.0}
        for name, leg in zip(SIDES, self.legs):
            out |= dict.fromkeys((f"{name} {n}" for n in ("hip", "foot x", "foot y", "foot turn", "toes", "arm", "elbow", "hand")), 0.0)
            out[f"{name} knee"] = float(self.of.bends(leg[2]))
        return out

    def said(self, row, m=X, *, alive=None, much: float = 1.0) -> Moves:
        """What a walk's numbers at a moment add to a pose; `alive`, the scene's seconds, lets the figure breathe, so `much`."""
        s, turn, swing, shift, twist, reaches = self.of, {}, {}, {}, {}, []
        spine = [j for j in s.find(self.back) if s.parent[j]] if self.back else []
        for k, j in enumerate(spine):
            swing[j] = row["curve"] * (1 / len(spine)) + (row["lean"] + row["loin"] if k == 0 else row["neck"] if k == 1 else 0.0)
        for name, (top, mid, end) in zip(SIDES, self.arms):
            sign, own = s.side[end], self.arms[0][0] != self.arms[1][0]
            # It hangs down, and doesn't go all the way with the back.
            (turn if own else swing)[top if own else mid] = sign * (row[f"{name} arm"] - .7 * row["lean"] - .5 * row["curve"])
            turn[mid], turn[end] = sign * row[f"{name} elbow"], sign * row[f"{name} hand"]
            if own:
                if (first := self.arms[0][0]) in s.carries:
                    twist[first] = s.profile * row["twist"] if s.profile else row["about"]
                if not s.profile or first not in s.carries:  # one who faces us goes as if half turned to where it goes
                    shift[top] = ((sign if name == "left" else -sign) * SHOULDERS * self.leg * row["twist"], 0.0)
                if s.parent[top] in spine:
                    turn[s.parent[top]] = row["chest"]
        if len(spine) > 1:  # the head looks where it looked: it takes back most of what the back does
            turn[spine[-1]] = turn.get(spine[-1], 0.0) + row["head"] - .8 * row["lean"] - .9 * row["curve"]
        for name, (hip, _, foot), toes in zip(SIDES, self.legs, self.toes):
            x, y = s.rest[foot]
            if toes is not None:
                turn[toes] = row[f"{name} toes"] * s.side[toes]
            reaches.append(Reach(foot, (x + row[f"{name} foot x"], y + row[f"{name} foot y"]), weight=row["held"], bend=row[f"{name} knee"],
                                 soft=SOFT * row["slack"], turn=row[f"{name} foot turn"] * s.side[foot], cut=-math.pi))
            if self.hips:
                about = s.profile and self.legs[0][0] in s.carries
                if about:
                    twist[self.legs[0][0]] = -.5 * s.profile * row["twist"]
                shift[hip] = (0.0 if about else (-1 if name == "left" else 1) * s.side[hip] * HIPS * self.leg * row["twist"], row[f"{name} hip"])
        out = Moves(turn, swing, {}, shift, tuple(reaches), (row["x"], row["y"]), twist)
        if alive is not None and self.back:
            out = out + breathing(s, alive, much * row["still"], back=self.back, arms=self.arm_chains, m=m)
            # The hips are never still either, over feet that are.
            drift = m.sin(.9 * alive) + .6 * m.sin(1.7 * alive + 1.3)
            out = out + Moves(at=(.004 * much * self.leg * drift * row["still"] * row["slack"], 0.0))
        return out


def sole_of(leg: float) -> Sole:
    """The foot of a figure that says nothing of it."""
    return Sole(.10 * leg, .07 * leg, .15 * leg)


def farthest(g: Gait, leg: float, sole: Sole) -> float:
    """The longest step that drags no foot along. As a foot lands the hips are midway between the two; the one behind leaves
    when they are `double` of a step on, and stands on its toes by then, its ankle ahead of where it stood."""
    reach = math.sqrt(1 - DEEP ** 2) * (1 - SOFT) * leg
    return min((reach + sole.ball * (1 - math.cos(g.toes_off)) + sole.ankle * math.sin(g.toes_off)) / (.5 + g.double), 2 * reach)


class Walk(Limbs):
    """The steps of a figure. It goes `by` a distance (below 0: to the left), or puts its feet down at `falls`, how far each
    step has brought it, one after another. `gait`: one, by itself or by name, or one a step. `ground` is the ground's height at a
    place x of the figure's own space; the figure was drawn standing on it. `first`: the foot that begins, else the free one.
    `stand`: how it stands before and after; None is as it was drawn. `begins`: how it stands before, if otherwise.

    `row`: the figure's walking numbers (`rows`) at the moment it begins, when it does so in the middle of other steps: its feet
    are where these have them.

    `legs`, `arms` and `back` as in `Limbs`. `facing`: the side the figure looks to, "left" or "right", when it isn't the way it goes; a figure drawn from the side looks to
    that side, and walks backwards to the other. Or "us": it goes to the side by the steps of `aside_steps`."""

    def __init__(self, of: Skeleton, by: float | None = None, gait: Gait | str | Sequence[Gait | str] = USUAL, *,
                 falls: Sequence[float] | None = None, stand: Stance | None = None, begins: Stance | None | type(...) = ...,
                 ground: Callable[[float], float] | None = None, sole: Sole | None = None, first: str | None = None,
                 legs: str | None = None, arms: str | None = None, back: str | None = None, facing: str | None = None, row: dict | None = None):
        super().__init__(of, legs, arms, back)
        self.ground, self._row = ground, row
        self.sole = f = sole or sole_of(self.leg)
        #: How far before the ankle the foot rolls off the ground, and how high over that; where its toes begin, if it has any.
        self.ball = f.ball, 0.0
        if self.toes[0] is not None:
            (x, y), (a, b) = of.rest[self.toes[0]], of.rest[self.legs[0][2]]
            if abs(x - a) > .3 * f.ball and f.ball > 0:
                self.ball = abs(x - a), min(max(f.ankle - (b - y), 0.0), .8 * f.ankle)
        self.stance, self.parts = stand if begins is ... else begins, ()
        self._go(by, gait, falls, first, facing, stand)

    def then(self, by: float | None = None, gait: Gait | str | Sequence[Gait | str] = USUAL, *, falls: Sequence[float] | None = None,
             stand: Stance | None | type(...) = ..., first: str | None = None, facing: str | None = None) -> "Walk":
        """This walk, and once it stands another one from there; `falls` are counted from there too."""
        out = self._more()
        out._go(by, gait, falls, first, facing, self.stance if stand is ... else stand)
        return out

    def stand(self, stance: Stance | None) -> "Walk":
        """This walk, and once it stands the weight's way into another stance; a foot that has another place in it steps there."""
        out, last = self._more(), self.parts[-1]
        a, first = last.b, SIDES[last.b.on == "left"]  # the free foot can step at once
        b = self._stood(stance, float(last.falls[-1]), a.on, last.facing)
        out._add(_Part(self, last.falls[-1:], last.gaits[-1:], first, last.facing, a, b), stance)
        return out

    def _more(self) -> "Walk":
        out = object.__new__(Walk)
        out.__dict__.update(self.__dict__)
        out._made = None
        return out

    def _add(self, part: _Part, stance: Stance | None) -> None:
        self.parts, self.stance, self._made = (*self.parts, part), stance, None
        #: Where each part begins along q, and where the last one ends: at each the figure stands.
        self.stops = tuple(np.cumsum([0.0, *(p.end for p in self.parts)]).tolist())
        self.end = self.stops[-1]
        self.steps = sum(p.steps for p in self.parts)

    def _go(self, by, gait, falls, first, facing, ends: Stance | None) -> None:
        gaits = [gait] if isinstance(gait, (Gait, str)) else [*gait]
        for i, g in enumerate(gaits):
            if isinstance(g, str):
                if g not in GAITS:
                    raise ValueError(f"no way of walking is called {g!r}; there are {_list(GAITS)}")
                gaits[i] = GAITS[g]
        if not gaits:
            raise ValueError("gait: one, or one a step, and there is none")
        if not (ends is None or isinstance(ends, Stance)):
            raise ValueError(f"stand: a `Stance`, or None for the figure as it was drawn, not {ends!r}")
        if facing not in (None, *SIDES, "us"):
            raise ValueError(f'facing: a figure looks to the "left", to the "right" or at "us", not {facing!r}')
        if by is not None and not math.isfinite(by):
            raise ValueError(f"a walk goes a distance that is a number, not {by!r}")
        if first not in (None, *SIDES):
            raise ValueError(f"first: a figure begins with its left foot or its right one, not {first!r}")
        if (by is None) == (falls is None):
            raise ValueError("a walk is given a distance, or where its steps fall")
        if aside := facing == "us":
            if self.of.profile:
                raise ValueError('facing="us": this figure is drawn from the side')
            facing = None
            if falls is None:
                falls, gaits = aside_steps(gaits, self.leg, by)
            first = SIDES[self.of.side[self.legs[0][2]] != (1 if falls[-1] >= 0 else -1)]  # the foot on the side it goes to
        as_many = falls is None and len(gaits) == 1  # steps as it takes at the gait's stride
        if falls is None:
            if as_many:
                strides = abs(by) / (gaits[0].stride * self.leg)
                gaits *= max(1, round(strides), math.ceil(strides / LONGEST - 1e-9))
            share = np.cumsum([g.stride for g in gaits])
            falls = by * share / share[-1]
        falls = np.r_[0.0, np.asarray(falls, dtype=float)]
        if len(falls) < 2 or not np.all(np.isfinite(falls)):
            raise ValueError("a walk takes at least one step, to a place that is a number")
        if len(gaits) == 1:
            gaits *= len(falls) - 1
        if len(gaits) != len(falls) - 1:
            raise ValueError(f"{len(gaits)} gaits for {len(falls) - 1} steps: give one, or one a step")
        for k, (far, g) in enumerate(zip(np.abs(np.diff(falls)), [*gaits[1:], gaits[-1]])):  # what it lands on leaves in the next step
            if g.double >= 0 and far > (most := farthest(g, self.leg, Sole(self.sole.ankle - self.ball[1], self.sole.heel, self.ball[0]))):
                raise ValueError(f"step {k + 1} goes {far:g} far, and these legs reach {most:.3g} when the foot behind stays down for {g.double:g} of the "
                                 f"next step: {'a shorter `stride`' if as_many else 'more steps'}, a smaller `double`, or a run")
        facing = {None: 0, "right": 1, "left": -1}[facing] or self.of.profile or (1 if falls[-1] >= 0 else -1)
        if self.parts:
            start, a = float(self.parts[-1].falls[-1]), self.parts[-1].b
        elif self._row is not None:
            start, a = float(self._row["x"]), self._midway(self._row, facing)
        else:
            start, a = 0.0, self._stood(self.stance, 0.0, SIDES[(first or "left") == "left"], facing)
        first = first or SIDES[a.on == "left"]
        last = first if len(gaits) % 2 else SIDES[first == "left"]
        b = self._stood(ends, start + float(falls[-1]), last, facing)
        self._add(_Part(self, start + falls, tuple(gaits), first, facing, a, b, aside), ends)

    # -- the ground, and a figure that stands on it ----------------------------------------
    def _heights(self, side: int, x, facing: int) -> np.ndarray:
        """The ground's height under nine points of a sole, heel to ball, for a foot that is x from its rest, against what the
        figure was drawn on."""
        at = self.of.rest[self.legs[side][2]][0] + np.asarray(x, float) + facing * np.linspace(-self.sole.heel, self.sole.ball, 9).reshape(-1, *[1] * np.ndim(x))
        return np.vectorize(lambda v: float(self.ground(float(v))), otypes=[float])(at) - float(self.ground(self.of.rest[self.of.root][0]))

    def _down(self, side: int, x: float, facing: int) -> _Down:
        """How the foot stands at a place: along the ground, on no more than it lies on, and level on the edge of a step."""
        if self.ground is None:
            return _Down(x, 0.0, 0.0)
        at = facing * np.linspace(-self.sole.heel, self.sole.ball, 9)
        h = self._heights(side, x, facing)
        if np.abs(np.diff(h)).max() > 1.2 * abs(at[1] - at[0]):
            return _Down(x, float(h.max()), 0.0)
        slope = (h[-1] - h[0]) / (at[-1] - at[0])
        line = h[0] + slope * (at - at[0])
        return _Down(x, float(h[0] - slope * at[0] + (h - line).max()), math.atan(slope))

    def _midway(self, row: dict, facing: int) -> _Stood:
        """The figure in the middle of a step, as if it stood there: on the foot that is lower, the other one over the ground."""
        feet = tuple(self._down(side, float(row[f"{name} foot x"]), facing) for side, name in enumerate(SIDES))
        up = [float(row[f"{name} foot y"]) - d.y for name, d in zip(SIDES, feet)]
        return _Stood(feet, 0.0, float(row["y"]), tuple(float(row[f"{n} hip"]) for n in SIDES), tuple(float(row[f"{n} knee"]) for n in SIDES), {},
                      False, SIDES[up[1] < up[0]])

    def _stood(self, how: Stance | None, place: float, carries: str, facing: int) -> _Stood:
        """The figure standing at a place; `carries`: the leg a step has brought it onto."""
        s, L = self.of, self.leg
        knees = tuple(float(s.bends(leg[2])) for leg in self.legs)
        if how is None:
            feet = tuple(self._down(side, place, facing) for side in (0, 1))
            drawn = feet[0].y == feet[1].y and feet[0].slope == feet[1].slope == 0  # on a level place, as high as it may be
            return _Stood(feet, 0.0, sum(d.y for d in feet) / 2, (0.0, 0.0), knees, {}, drawn, carries)
        weight = how.weight or carries
        k, free = SIDES.index(weight), SIDES[weight == "left"]
        if s.profile:
            ahead = SIDES.index(how.ahead or free)
            apart = [(1 if side == ahead else -1) * facing for side in (0, 1)]
            knees = (float(facing),) * 2
        else:
            ahead, apart = None, [s.side[leg[2]] for leg in self.legs]
            knees = tuple(.25 * side for side in apart)  # they bend towards us, and a little out
        wide = how.apart * (ASIDE if s.profile else 1.0)
        feet = tuple(self._down(side, place + .5 * wide * L * apart[side], facing) for side in (0, 1))
        at = [s.rest[leg[2]][0] + d.x - place for leg, d in zip(self.legs, feet)]
        x = how.over * (at[k] - at[1 - k]) / 2
        lift = .5 * how.hip * L * (.35 if s.profile else 1.0) * (self.hips > 0)
        hips = tuple(lift if side == k else -lift for side in (0, 1))
        if s.profile:  # the hips come forward, the chest goes back over them and the neck forward again
            body = {"loin": facing * how.sway, "neck": -facing * 1.3 * how.sway, "head": facing * .3 * how.sway,
                    "left elbow": facing * how.elbow, "right elbow": facing * how.elbow}
            body |= {f"{name} arm": (-1 if side == ahead else 1) * facing * how.arms for side, name in enumerate(SIDES)}
        else:
            c = 1 if at[k] > at[1 - k] else -1  # the side the weight is on
            body = {"loin": c * how.sway, "chest": -c * (how.sway + how.tilt), "head": c * (.7 * how.tilt + how.head)}
            for name, arm in zip(SIDES, self.arms):
                side = s.side[arm[2]]
                body[f"{name} arm"] = side * how.arms * (.8 if name == weight else 1.2) + c * how.tilt
                body[f"{name} elbow"] = -side * .5 * how.elbow
        return _Stood(feet, x, sum(d.y for d in feet) / 2, hips, knees, body, False, weight)

    # -- through q -------------------------------------------------------------------------
    def rows(self, q) -> dict[str, np.ndarray]:
        """The walk in numbers at each of `q`."""
        q = np.clip(np.atleast_1d(np.asarray(q, dtype=float)), 0, self.end)
        which = np.clip(np.searchsorted(self.stops, q, "right") - 1, 0, len(self.parts) - 1)
        out: dict[str, np.ndarray] = {}
        for i in np.unique(which):
            for name, v in self.parts[i].rows(q[which == i] - self.stops[i]).items():
                out.setdefault(name, np.empty(len(q)))[which == i] = v
        return out

    def _grid(self) -> np.ndarray:
        return np.linspace(0, self.end, round(self.end * ROWS) + 1)

    def table(self) -> X.SampledTable:
        """The walk as one table along q."""
        if self._made is None:
            rows = self.rows(self._grid())
            #: The rows that change, by their column, and what the others are.
            self._names = {n: float(v[0]) for n, v in rows.items() if np.ptp(v) < 1e-12}
            moving = [n for n in rows if n not in self._names]
            self._names |= {n: i for i, n in enumerate(moving)}
            self._made = X.SampledTable(0.0, self.end, np.stack([rows[n] for n in moving], axis=1))
        return self._made

    def seconds(self, part: int | None = None) -> float:
        """How long it takes at its gaits' pace, or one part of it does, the arms' coming to rest included."""
        return sum(float(p.seconds(np.linspace(0, p.end, round(p.end * ROWS) + 1))[-1]) for p in (self.parts if part is None else [self.parts[part]]))

    def taken(self, at, begins: Sequence[float] = (0.0,)) -> np.ndarray:
        """The steps taken at each second of `at`, at the gaits' pace, when each part begins at its second of `begins`."""
        if len(begins) != len(self.parts):
            raise ValueError(f"{len(begins)} beginnings for {len(self.parts)} parts of a walk: it says when each begins")
        for k, (p, start, then) in enumerate(zip(self.parts, begins, begins[1:])):
            if then < start + (long := self.seconds(k)) - 1e-9:
                raise ValueError(f"part {k + 2} of the walk begins at {then:g} s, before part {k + 1}, begun at {start:g} s, has come to rest at {start + long:.3g} s")
        at, q = np.asarray(at, float), 0.0
        for p, stop, start in zip(self.parts, self.stops, begins):
            along = np.linspace(0, p.end, round(p.end * ROWS) + 1)
            q = np.where(at >= start, stop + np.interp(at - start, p.seconds(along), along), q)
        return q

    def moves(self, q, m=X, *, alive=None) -> Moves:
        """What the walk adds to a pose at `q`, a number (`m=numpy`) or an expression. `alive`, the scene's seconds, lets the
        figure breathe where it stands."""
        if m is X:
            table = self.table()
            row = {n: i if isinstance(i, float) else X.sampled(table, q, i) for n, i in self._names.items()}
        else:
            row = {n: float(v[0]) for n, v in self.rows(q).items()}
        return self.said(row, m, alive=alive)
