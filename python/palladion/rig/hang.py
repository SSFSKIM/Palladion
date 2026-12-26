"""What of a drawing hangs from a joint in its middle: the skirt of a coat below the hips, a dress, a tunic, a cape.

A coat is one drawing on the back's chain, and a third of it lies past the chain's first joint. There nothing carries it but what
is above, so it doesn't turn with the back: it **hangs**, down by its own weight, comes after when the body sets off, and **lies on the legs** that
press against it.

**It hangs by threads.** One runs down each edge of the drawing, from the hips to the hem, and keeps its length. Each is a
pendulum of one or two bones, bent at the knee where it reaches below that (`loose.bone`, down by its weight, late by its spring); its angle never goes
further in than the leg on its side allows, a thigh and a shin as round as they are thick, and never through the ground.
Between the two the cloth hangs by the mean of them, a thread of its own length in the middle, so it opens as a bell does.

**It is added to the back's own way** (`skin.Added`), as `trunk.Trunk` is: its values are how far places on the three threads are from where the
back would have them, its weights how much of that each point of the drawing takes, nothing above the hips. So whatever lies on a body
goes in one way, a pocket with its coat, an outline, a stroke or a painting. It is made of places at rest alone."""

from __future__ import annotations

import math
from dataclasses import dataclass, replace
from typing import Callable, Mapping, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.timeline.stepped import Stepped

from .chain import _through
from .loose import Stage, _hung, bone
from .spring import Spring

#: How cloth swings that nobody has said anything of: as heavy as a coat.
CLOTH = Spring(1.15, .34, weight=1.0, air=.55, inertia=.8, bend=8.0, limit=1.0, slower=1.25)
#: What reaches so far below the hips, in lengths of the thigh, hangs from them; less is the body's own seat.
DEEP = .5
#: How far up from the joint its drawing is looked at, in shares of the bone there; between which of these it can begin to leave the body; and how far below the joint
#: it hangs altogether, in shares of its length.
RISE, LEAVES, LETS_GO = 1.0, (.25, .85), .3
#: That is at the least so much of a thigh, however short the bone is that the legs hang from, and of the drawing's own way down.
LOW, SMALL = .6, 1 / 32
#: It leaves the body where it begins to be wider than where it is narrowest, by so much: a bell at the shoulders, a dress at its waist.
WIDER = 1.07
#: And at least so far above the joint, in shares of how thick a thigh is, that it can go over one that is level.
CLEARS = 1.7
#: It has a second bone below the knee if so much of the shin is under it.
SHIN = .12
#: Places along a thread, at which the drawing is held.
PLACES = 8
#: How much of a leg's length its thigh and its shin are thick to one side, where nothing drawn on it says so.
THICK = .075
#: How much farther a thread that lies on a thigh goes with it round the knee, in shares of how thick it is there.
ROUNDS = .6
#: Between these shares of a thread's length before the knee it comes to lie on the thigh along all of it.
NEAR = (.25, .6)
#: How soft it comes to lie on something, in radians.
SOFT = .06
#: Lifted so far outwards by a leg, in radians, an edge that was drawn with a flare lies straight along it.
FLAT = .9
#: A leg that points up by more than this lets go of the cloth on it, which slides down from it: how far it is from straight down, in radians. Straight up it has
#: no side left to push to, and nothing jumps as it goes on past that. And how far a thigh is lifted along the body when what lies on that is let go of.
UP, CLOSE = 2.2, 2.6
#: And so does one whose end comes to be straight over the place the thread begins at, seen from there so far from straight down, or past that, seen so far from the way of the bone.
OVER, PASSED = 2.6, 2.0
#: How near the round end of a bone a thread can begin, as a share of how thick that is over how far off: nearer, the way past it would turn about at once.
TOUCHES = .9
#: Turned by more than this from what it hangs from, a thread folds back on that rather than going round.
BACK = 2.7
#: How much of its length a thread that comes to the ground keeps before it is pushed aside there: the rest is taken up by folds.
FOLDS = .35
#: How far past its edge a drawing goes on opening as it does up to there, in shares of its half width.
PAST = 1.2
#: How many heights its edges are looked up at.
HEIGHTS, ROUND = 24, 3
#: And in how many of what lies above the joint it is looked at.
STEPS = 16


@dataclass(frozen=True)
class Hang:
    """How what lies past a joint hangs from it: `coat.add(cloth, on="body", hangs=P.Hang(much=.6))`.

    `much`: 1 hangs down by its weight, 0 goes on straight with the body, a stiff crinoline lies between. `spring`: how it swings; a heavy coat is
    slow, a light dress quick (`P.Spring(1.8, .25)`). `below`: the joint it hangs from, unless given the hips. `on`: the chains it lies on, unless given the legs; `()`
    for none. `reach`: how far down it must go to hang at all, in lengths of the thigh."""

    much: float = 1.0
    spring: Spring = CLOTH
    below: str | None = None
    on: tuple[str, ...] | None = None
    reach: float = DEEP

    def but(self, **changes) -> "Hang":
        return replace(self, **changes)

    @classmethod
    def of(cls, said) -> "Hang | None":
        """What `hangs=` says: how much, a spring, all of it, or nothing."""
        if said is None or isinstance(said, cls):
            return said
        if isinstance(said, Spring):
            return cls(spring=said, reach=0.0)
        if isinstance(said, bool | int | float):
            return cls(much=float(said), reach=0.0)
        raise TypeError(f"hangs: how much of it hangs, 0 to 1, a P.Spring or a P.Hang(...), not {said!r}")


class Hem(NamedTuple):
    """What of the drawings on a chain lies past the joint, as they were drawn: how far down, and how far out to each side it is at even heights from `rise` above
    the joint downwards. Of several it is that of all of them."""

    deep: float
    rise: float
    out: tuple[tuple[float, ...], tuple[float, ...]]  # to the left and to the right, -inf where nothing is drawn

    @staticmethod
    def of(outlines: Sequence[np.ndarray], at: Sequence[float], rise: float, painted: Sequence[np.ndarray] = ()) -> "Hem | None":
        """`outlines`: places one after another along each, n x 2, or along each of its curves, curves x n x 2; `painted`: of each picture the places at the edge of
        what is painted, close together and in no order; `at` the joint; `rise` how far above it this begins, or a little farther where that is next to nothing."""
        lines, clouds = ([q for o in of if (q := np.asarray(o, float) - np.asarray(at, float)).size] for of in (outlines, painted))
        deep = max((float(-q[..., 1].min()) for q in (*lines, *clouds)), default=0.0)
        if deep <= 0:
            return None
        rise = max(rise, SMALL * deep)
        to = np.arange(int(STEPS * (1 + deep / rise)) + 1) * rise / STEPS
        far = np.full((2, len(to)), -np.inf)
        for q in lines:  # where each of its pieces goes over the heights between its ends
            (x0, x1), (y0, y1) = ((v[..., :-1].ravel(), v[..., 1:].ravel()) for v in (q[..., 0], rise - q[..., 1]))
            first = np.maximum(np.ceil(np.minimum(y0, y1) / rise * STEPS), 0).astype(int)
            count = np.maximum(np.minimum(np.floor(np.maximum(y0, y1) / rise * STEPS), len(to) - 1).astype(int) - first + 1, 0)
            i = np.repeat(np.arange(len(count)), count)
            k = first[i] + np.arange(len(i)) - np.repeat(np.cumsum(count) - count, count)
            down = np.where(y1 == y0, 1.0, y1 - y0)[i]
            there = x0[i] + (x1 - x0)[i] * np.where((y1 == y0)[i], 0.0, (to[k] - y0[i]) / down)
            for row, side in zip(far, (-1, 1)):
                np.maximum.at(row, k, side * there)
        for q in clouds:  # between the places that are farthest out in each step
            down = (rise - q[:, 1]) / rise * STEPS
            for row, side in zip(far, (-1, 1)):
                on = np.lexsort((down, side * q[:, 0]))
                most = dict(zip(np.floor(down[on]).tolist(), on.tolist()))
                on = [most[k] for k in sorted(most)]
                np.maximum(row, np.interp(to * STEPS / rise, down[on], side * q[on, 0], left=-np.inf, right=-np.inf), out=row)
        return Hem(deep, rise, tuple(map(tuple, far.tolist())))

    def edges(self) -> tuple[np.ndarray, np.ndarray]:
        """Its left and its right edge at even heights from the top to the hem, straight on where nothing is drawn."""
        out, to = [], np.linspace(0, STEPS * (1 + self.deep / self.rise), HEIGHTS)
        for side, row in zip((-1, 1), np.array(self.out)):
            known = np.flatnonzero(np.isfinite(row))
            far = np.interp(to, known, row[known]) if len(known) else np.zeros(HEIGHTS)
            for _ in range(3):  # a notch or a pocket is no edge
                far = np.maximum(far, np.convolve(np.pad(far, 1, mode="edge"), (.25, .5, .25), "valid"))
            far[-ROUND:] = np.maximum(far[-ROUND:], far[-ROUND - 1])  # nor is the round corner of a hem
            out.append(side * far)
        return out[0], out[1]


class Threads:
    """The way of bending that this is, at rest: `at` the joint, `hem` what is drawn past it, `knee` how far below the joint the threads bend, None where they end
    before that, `thick` how thick the legs are under it. It leaves the body, `rise` above the joint, where it begins to be
    wider, and high enough to go over a leg that is lifted. One value for each place on the left, the middle and the right
    thread: how far it is from where the back has it."""

    def __init__(self, at: Sequence[float], hem: Hem, knee: float | None, thick: float = 0.0):
        self.at, self.hem, self.knee, self._from = np.array(tuple(at)[:2], float), hem, knee, hem.rise
        self._heights, self._sides = np.linspace(-self._from, hem.deep, HEIGHTS), hem.edges()
        up = -np.linspace(*LEAVES, 25) * self._from  # from the joint upwards
        wide = np.interp(up, self._heights, self._sides[1] - self._sides[0])
        rise = max(-float(up[np.argmax(wide <= WIDER * wide.min())]), min(CLEARS * thick, LEAVES[1] * self._from))
        # One of the places on the threads is at the joint: what lies there goes as the body does.
        over = min(max(round(PLACES * rise / (rise + hem.deep)), 1), int(PLACES * (most := LEAVES[1] * self._from) / (most + hem.deep)) or 1, PLACES - 2)
        self.rise = hem.deep * over / (PLACES - over)
        self.long = self.rise + hem.deep
        #: The places on the threads, as shares of their length: closer where it leaves the body.
        self.shares = np.linspace(0, 1, PLACES + 1)[1:]
        q = np.r_[0.0, self.shares]
        left, right = self._edges(q)
        #: The left, the middle and the right thread as drawn, from the top down: 3 x PLACES + 1 x 2.
        self.rest = np.stack([np.c_[x, self.at[1] + self.rise - q * self.long] for x in (left, (left + right) / 2, right)])

    def __len__(self) -> int:
        return 3 * PLACES

    def _edges(self, q: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Where the drawing's two edges are at shares of the way down."""
        h = np.clip(q, 0, 1) * self.long - self.rise
        return tuple(self.at[0] + _through(self._heights, e, h)[0] for e in self._sides)

    def _down(self, q: np.ndarray) -> np.ndarray:
        """How much of what each place on a thread does a height takes: a smooth way through them that sets out from nothing, and goes on straight below."""
        n = PLACES
        k = np.clip(np.floor(q * n).astype(int), 0, n - 1)
        t = q * n - k
        t, over = np.clip(t, 0, 1), np.maximum(t - 1, 0)
        speed = np.zeros((n + 1, n + 1))  # at each place from the top on, by what the places do
        for j in range(1, n):
            speed[j, j + 1], speed[j, j - 1] = .5, -.5
        speed[n, n], speed[n, n - 1] = 1.0, -1.0
        to = t * t * (3 - 2 * t)
        out = (t * (1 - t) ** 2)[:, None] * speed[k] + (over - t * t * (1 - t))[:, None] * speed[k + 1]
        rows = np.arange(len(q))
        out[rows, k] += 1 - to
        out[rows, k + 1] += to
        out[q <= 0] = 0
        return out[:, 1:]  # the top is where the back has it

    def weights(self, points) -> np.ndarray:
        """One row a point of the resting drawing, one column a value."""
        p = np.asarray(points, float).reshape(-1, 2)
        q = (self.at[1] + self.rise - p[:, 1]) / self.long
        left, right = self._edges(q)
        u = (2 * p[:, 0] - left - right) / np.maximum(right - left, 1e-9)
        far = np.abs(u) - PAST
        u = np.where(far > 0, np.sign(u) * (PAST + .3 * np.tanh(np.maximum(far, 0) / .3)), u)
        down, on = self._down(q), np.abs(u) > 1  # past an edge it goes on as at the edge
        # A bell between the edges, whose slopes go on past them.
        across = np.stack([u * (u - 1) / 2, 1 - u * u, u * (u + 1) / 2], axis=1)
        e = np.abs(u[on]) - 1
        near, mid, other = 1 + 1.5 * e, -2 * e, .5 * e
        across[on] = np.where(u[on, None] > 0, np.stack([other, mid, near], axis=1), np.stack([near, mid, other], axis=1))
        return (across[:, :, None] * down[:, None]).reshape(len(p), -1)

    def slopes(self, points) -> np.ndarray:
        p, e = np.asarray(points, float).reshape(-1, 2), 1e-5 * self.long
        return np.stack([(self.weights(p + d) - self.weights(p - d)) / (2 * e) for d in (np.array([e, 0.0]), np.array([0.0, e]))], axis=1)

    def start(self, side: int) -> np.ndarray:
        """Where a thread is that hangs, `side` 0, 1 or 2: at the joint's height."""
        q = np.r_[0, self.shares]
        return np.array([np.interp(self.rise / self.long, q, self.rest[side, :, c]) for c in (0, 1)])

    def bones(self, side: int) -> list[tuple[float, float, np.ndarray]]:
        """A thread's bones, `side` 0 or 2: from which share of its length to which, and its way at rest."""
        cut = None if self.knee is None else (self.rise + self.knee) / self.long
        from_ = self.rise / self.long
        ends = [from_, 1.0] if cut is None else [from_, cut, 1.0]
        there = lambda q: np.array([np.interp(q, np.r_[0, self.shares], self.rest[side, :, c]) for c in (0, 1)])  # noqa: E731
        return [(a, b, there(b) - there(a)) for a, b in zip(ends, ends[1:])]

    def flare(self, side: int, shares: np.ndarray) -> list[list[float]]:
        """How far each piece of a thread, as drawn, goes out of its bone's line."""
        if side == 1:
            return [[0.0, 0.0]] * (len(shares) - 1)
        q = np.r_[0, self.shares]
        at = np.stack([np.interp(shares, q, self.rest[side, :, c]) for c in (0, 1)], axis=1)
        off = np.zeros_like(at)
        for a, b, way in self.bones(side):
            on = (shares >= a - 1e-9) & (shares <= b + 1e-9)
            along = way / np.hypot(*way)
            d = at[on] - [np.interp(a, q, self.rest[side, :, c]) for c in (0, 1)]
            off[on] = d - np.outer(d @ along, along)
        return np.diff(off, axis=0).tolist()

    def poses(self) -> list[np.ndarray]:
        """Moves to measure a drawing's bend by: each edge blown out and drawn in, and both one way."""
        out = []
        for left, right in ((-.9, 0.0), (0.0, .9), (.7, .7), (-.7, -.7), (-1.0, 1.0)):
            moved = [self._swung(k, a) - self.rest[k, 1:] for k, a in ((0, left), (1, (left + right) / 2), (2, right))]
            out.append(np.concatenate(moved))
        return out

    def _swung(self, k: int, angle: float) -> np.ndarray:
        on = np.clip((self.shares * self.long / self.rise - .5), 0, 1) * angle
        d = np.diff(self.rest[k], axis=0)
        c, s = np.cos(on), np.sin(on)
        return self.rest[k, 0] + np.cumsum(np.c_[c * d[:, 0] - s * d[:, 1], s * d[:, 0] + c * d[:, 1]], axis=0)


# -- in a pose ------------------------------------------------------------------------------------


class Legs(NamedTuple):
    """What the cloth lies on: the three joints of each limb, and how thick it is there, for the left and the right thread, for each of their bones."""

    joints: tuple[tuple[str, str, str], ...]
    thick: tuple  # side x bone x limb
    over: tuple  # side x limb: a thigh, for what is above the joint

    @staticmethod
    def under(threads: Threads, limbs: Sequence[tuple], rest: Mapping, thick: Sequence[float]) -> "Legs":
        """As thick as they are, or less where the drawing has the cloth closer to them: as it was drawn nothing pushes it."""
        out, over = [], []
        for side, k in ((-1, 0), (1, 2)):
            at, sides = threads.rest[k, 0], []
            for i, way in enumerate((threads.start(k) - at, *(way for _, _, way in threads.bones(k)))):
                lies, long = math.atan2(side * way[0], -way[1]) - .03, float(np.hypot(*way))
                row = []
                for limb, wide in zip(limbs, thick):
                    a, b = (rest[j] for j in limb[max(i - 1, 0):][:2])
                    low, high = -4 * threads.long, wide
                    if leans(at, a, b, high, long, side, np)[0] > lies:
                        for _ in range(50):
                            mid = (low + high) / 2
                            low, high = (mid, high) if leans(at, a, b, mid, long, side, np)[0] <= lies else (low, mid)
                        high = low
                    row.append(float(high))
                sides.append(tuple(row))
                at = at + way
            over.append(sides[0]), out.append(tuple(sides[1:]))
        return Legs(tuple(limbs), tuple(out), tuple(over))


class Falling:
    """The threads of one drawing in the film: the values that say where they are, and what they remember. `bone`: the joint at the end of the one that carries it;
    `own` makes a value the figure's."""

    def __init__(self, threads: Threads, how: Hang, bone: str, legs: Legs, frequency: float, own: Callable, pair: Callable):
        self.threads, self.how, self.bone, self.legs = threads, how, bone, legs
        self.spring = how.spring.but(frequency=how.spring.frequency * frequency, weight=how.much)
        self.values = tuple(own(pair()) for _ in range(len(threads)))
        self.spots = tuple(own(pair()) for _ in range(len(threads)))
        count = len(threads.bones(0))
        self.swings = tuple(tuple(tuple(own(pair()) for _ in range(3)) for _ in range(count)) for _ in range(2))
        self.turned, self.pins = own(pair()), tuple(own(pair()) for _ in range(2))  # how the back has turned there, and where they hang from
        self.over = tuple(own(pair()) for _ in range(2))  # how far out a thigh sends what is above the joint
        self.wide = own(pair())  # how far aside the ground sends them
        self.short = tuple(own(pair(1.0)) for _ in range(2))  # how much of their length they have left
        self.flat = tuple(own(pair()) for _ in range(2))  # how much of its flare a thread has lost to the leg that lifts it
        self.least = tuple(tuple(own(pair()) for _ in range(count)) for _ in range(2))

    @property
    def trackers(self) -> tuple:
        return (*self.values, *self.spots, *(t for side in self.swings for b in side for t in b), self.turned, *self.pins, *self.over, self.wide, *self.short, *self.flat, *(t for side in self.least for t in side))

    def fall(self, base: Callable, body, high, placed: Mapping, ground, stage: Stage, put: Callable, bow: tuple | None = None) -> None:
        """Writes the values: `base(places)` where the back has places of the drawing, `body` how it has turned there, `high` how high the joint
        is, `placed` the joints, `ground` how high the ground is, None for none. `bow`: how far the middle of the body goes out, and how much of that places take: on the side to which it does, what is under
        it hangs from there.

        A way is a cosine and a sine wherever it is only used as one, and an angle is told from what it goes with, the thread from the body and a leg from straight down: turned all
        the way round, whatever turns, everything is back where it was and has jumped nowhere."""
        t = self.threads
        read = lambda v, i=0: v.node.read("value", i)  # noqa: E731

        def kept(v, x, y=0.0) -> tuple:
            put(v.node, "value", (x, y))
            return read(v, 0), read(v, 1)

        joint, there = t.rise / t.long, base(t.rest[:, 1:].reshape(-1, 2))
        pins, tops = base([t.start(k) for k in range(3)]), base(t.rest[:, 0])
        body, _ = kept(self.turned, body)
        c, s = X.cos(body), X.sin(body)
        falls = X.cos(stage.tilt), -X.sin(stage.tilt)  # how straight down is turned
        over = int(round(joint * PLACES))
        above, below = np.r_[0.0, t.shares[:over]], t.shares[over - 1:]
        between = lambda q: (q[1:] + q[:-1]) / 2  # noqa: E731
        ways = lambda k, q: np.diff(np.stack([np.interp(q, np.r_[0.0, t.shares], t.rest[k, :, i]) for i in (0, 1)], axis=1), axis=0).tolist()  # noqa: E731

        def leaves(k: int, turned: Sequence) -> list[tuple]:
            """How far the thread is from the body that it leaves, at each place down to the joint: what it has turned away from it, summed up."""
            x = y = 0.0
            out = []
            for (co, si), (dx, dy) in zip(turned, ways(k, above)):
                co, si = co - c, si - s
                x, y = x + co * dx - si * dy, y + si * dx + co * dy
                out.append((x, y))
            if bow is not None:
                (bx, by), takes = bow
                much = X.where((k - 1) * bx > 0, 1.0, 0.0) if k != 1 else .5
                w = takes(t.rest[k, 1:over + 1])
                out = [(x + much * float(1 - v) * bx, y + much * float(1 - v) * by) if below else (x, y)
                       for (x, y), v, below in zip(out, w, np.arange(over) >= np.argmax(w))]
            return out

        turned, shorts, wide, flat = [], [], None, [0.0, 0.0, 0.0]
        if ground is not None:  # who wears it sits so low that folds don't take up what is too long: it goes aside
            wide, _ = kept(self.wide, spreads(high - ground, FOLDS * t.hem.deep))
        for n, (side, k) in enumerate(((-1, 0), (1, 2))):
            # What it hangs from: down to the joint the body holds what lies on it, and what is under it hangs away from it.
            lifted_by, slides = self._over(n, tops[k], t.start(k) - t.rest[k, 0], side, (c, s), placed, kept)
            off = leaves(k, self._along(between(above), side, body, [_hung(body, stage.tilt, self.how.much, 0)], lifted_by).ways)[-1]
            at, carrier, swung = kept(self.pins[n], pins[k][0] + off[0], pins[k][1] + off[1]), body, []
            top = at[1]
            for i, (_, _, way) in enumerate(t.bones(k)):
                x, y = (float(v) for v in way)
                long, lies = math.hypot(x, y), math.atan2(side * x, -y)
                hung = _hung(carrier, stage.tilt, self.spring.weight, i)
                # How far from straight down it hangs by itself: not at all, or partly as the body goes.
                hangs = 0.0 if self.spring.weight == 1 and not i else side * _wrap(hung + stage.tilt)
                least = []
                for m, (leg, thick) in enumerate(zip(self.legs.joints, self.legs.thick[n][i])):
                    by, slides[m] = pushes(at, placed[leg[i]], placed[leg[i + 1]], thick, long, side, lies, hangs, falls, slides[m])
                    least.append(by)
                if wide is not None:
                    least.append(wide if isinstance(hangs, float) else _held(wide - hangs, _slides(abs(hangs))))
                within = None
                if least:
                    most = least[0]
                    for more in least[1:]:
                        most = _most(most, more)
                    held, _ = kept(self.least[n][i], side * hung + most)
                    within = (lambda v, held=held: X.maximum(v, held)) if side > 0 else (lambda v, held=held: X.minimum(v, -held))
                nodes = [v.node for v in self.swings[n][i]]
                turn, writes = bone(nodes, i, (x, y), at, carrier, self.spring, stage, put=put, within=within)
                stepped = Stepped(writes)
                for node in nodes:
                    node._stepped = stepped
                co, si = X.cos(turn), X.sin(turn)
                at, carrier = (at[0] + co * x - si * y, at[1] + si * x + co * y), turn
                swung.append(turn)
            turned.append([self._along(between(q), side, body, swung, lifted_by) for q in (above, below)])
            lifted = X.clip(side * turned[-1][0].first / FLAT, 0, 1)
            flat[k], _ = kept(self.flat[n], lifted * lifted * (3 - 2 * lifted) * (1 - turned[-1][0].back))
            shorts.append(1.0 if ground is None else kept(self.short[n], X.clip((top - ground) / X.maximum(top - at[1], 1e-6), FOLDS, 1.0))[0])
        turned = [[along.ways for along in one] for one in (turned[0], [a.midway(b) for a, b in zip(*turned)], turned[1])]
        shorts.insert(1, sum(shorts) / 2)
        for k in range(3):
            first = k * PLACES
            off = leaves(k, turned[k][0])
            for m, by in enumerate(off):
                put(self.values[first + m].node, "value", by)
            x, y = pins[k][0] + off[-1][0], pins[k][1] + off[-1][1]
            for m, (co, si), (dx, dy), (ox, oy) in zip(range(over, PLACES), turned[k][1], ways(k, below), t.flare(k, below)):
                co, si = shorts[k] * co, shorts[k] * si
                dx, dy = dx - flat[k] * ox, dy - flat[k] * oy
                x, y = x + co * dx - si * dy, y + si * dx + co * dy
                if ground is not None:
                    y = X.maximum(y, ground)
                x, y = kept(self.spots[first + m], x, y)
                put(self.values[first + m].node, "value", (x - there[first + m][0], y - there[first + m][1]))

    def _over(self, n: int, top, way, side: int, body: tuple, placed: Mapping, kept: Callable):
        """How far a thigh that is lifted sends what is above the joint out of its place on the body, `body` how that is turned; and how much what lies on each slides from it."""
        if not self.legs.joints:
            return 0.0, []
        x, y = (float(v) for v in way)
        far, slides = 0.0, []
        for leg, thick in zip(self.legs.joints, self.legs.over[n]):
            by, s = pushes(top, placed[leg[0]], placed[leg[1]], thick, math.hypot(x, y), side, math.atan2(side * x, -y), down=body, up=CLOSE)
            far = X.maximum(far, by)
            slides.append(s)
        return side * kept(self.over[n], far * far / (far + SOFT))[0], slides

    def _along(self, shares: np.ndarray, side: int, body, swung: Sequence, over=0.0) -> "_Turned":
        """How a thread is turned at shares of its length: as the back where it leaves it, and then as its bones, round from the one to the next. What turns
        outwards does so from the top on, `over` as a thigh has it there, and what would turn inwards lies on the body down to the joint. One that is turned about lies folded back on
        what it hangs from, the same whichever way round it came."""
        t, out = self.threads, []
        hangs, joint = (t.rise + LETS_GO * min(t.hem.deep, t.knee or t.hem.deep)) / t.long, t.rise / t.long
        whole = _wrap(swung[0] - body)
        away = side * (X.sqrt(whole * whole + SOFT * SOFT) + side * whole - SOFT) / 2
        first, back, ends = whole - away, _back(whole), [_way(body), _way(swung[0])]
        if len(swung) > 1:
            cut = (t.rise + t.knee) / t.long
            half, more = .5 * min(1 - cut, cut - t.rise / t.long), _wrap(swung[1] - swung[0])
            back = X.maximum(back, _back(more))
            ends.append(_way(swung[1]))
        for q in shares.tolist():
            out_by = away * _step(q / joint)
            if q < joint and not (isinstance(over, float) and not over):
                out_by = side * X.maximum(side * out_by, side * over * _step(3 * q / joint))
            turn = body + out_by
            straight = _mixed(ends[0], ends[1], _step(q / joint))
            if share := _step((q - .7 * joint) / (hangs - .7 * joint)):
                turn = turn + first * share
            if len(swung) > 1 and (share := _step((q - cut + half) / (2 * half))):
                turn = turn + more * share
                straight = _mixed(straight, ends[2], share)
            out.append((turn, _mixed(_way(turn), straight, back)))
        return _Turned([t for t, _ in out], [w for _, w in out], whole, back)


class _Turned(NamedTuple):
    """How a thread is turned at some places of it: by which angle, and the cosine and the sine of that, straight where it is folded back; how far its first bone is turned from the body, and how much of
    it is folded back."""

    turns: list
    ways: list
    first: object
    back: object

    def midway(self, other: "_Turned") -> "_Turned":
        """In the middle of two that hang from one body: by the mean of their angles, over straight down that is, and as one of them folds back, by that of their ways."""
        back, turns = X.maximum(self.back, other.back), [(a + b) / 2 for a, b in zip(self.turns, other.turns)]
        ways = [_mixed(_way(t), tuple((u + v) / 2 for u, v in zip(a, b)), back) for t, a, b in zip(turns, self.ways, other.ways)]
        return _Turned(turns, ways, 0.0, back)


def _wrap(a):
    return X.arctan2(X.sin(a), X.cos(a))


def _step(u: float) -> float:
    u = min(max(u, 0.0), 1.0)
    return u * u * (3 - 2 * u)


def _smooth(u, m=X):
    u = m.clip(u, 0.0, 1.0)
    return u * u * (3 - 2 * u)


def _back(turned):
    """How much of a thread that is turned so far from what it hangs from is folded back on that: all of it at half a turn, the one way round or the other."""
    return _smooth((abs(turned) - BACK) / (math.pi - BACK))


def _mixed(a: tuple, b: tuple, share) -> tuple:
    """Between two ways, straight from the one to the other."""
    if isinstance(share, float) and share in (0.0, 1.0):
        return b if share else a
    return tuple(u + (v - u) * share for u, v in zip(a, b))


def _way(turn) -> tuple:
    return X.cos(turn), X.sin(turn)


def leans(n, a, b, thick, long, side: int, m=X, down: tuple = (1.0, 0.0), up: float = UP) -> tuple:
    """The least angle from straight down, outwards on this `side`, at which a thread of length `long` from the place `n` lies outside of a bone from `a` to `b`
    that is `thick` to that side. One that begins near the bone's end, or past it, goes round that and hangs down from there. `down`: the cosine and the sine of how
    straight down is turned. The angle is told from the bone's own, on to more than half a turn, so that it goes with the bone however that goes round; it is another only where
    the bone points straight up. Besides, how much lets go of the thread, 1 for altogether: of a bone that points `up`, and of one whose end comes to be over the thread's place, or that ends
    before that."""
    bx, by = side * (b[0] - a[0]), a[1] - b[1]
    size = m.sqrt(bx * bx + by * by + 1e-12)
    out, low = bx * down[0] - by * side * down[1], by * down[0] + bx * side * down[1]
    lies = m.arctan2(out, low)  # 0 down and to a quarter turn level outwards
    off = (side * (n[0] - a[0]) * by + (n[1] - a[1]) * bx) / size  # how far out of the bone's line the thread begins
    along = m.arcsin(m.clip((thick - off) / long, -1.0, 1.0))
    x, y = side * (b[0] - n[0]), n[1] - b[1]
    far, ahead = m.sqrt(x * x + y * y + 1e-12), (x * bx + y * by) / size
    seen = m.arctan2(-off, ahead)  # how far from the bone's way its end is seen from there
    end = seen + m.arcsin(m.clip(thick / far, -TOUCHES, TOUCHES))
    over = m.clip(ahead + ROUNDS * thick, 0.0, long) / size
    falls, turn = m.arctan2(over * out, over * low + long - over * size), lies + m.minimum(along, end)
    share = m.clip((ahead / long - NEAR[0]) / (NEAR[1] - NEAR[0]), 0.0, 1.0)
    return m.minimum(turn, falls + (turn - falls) * share), _slides(abs(lies), up, m), m.maximum(_slides(lies + seen, OVER, m), _slides(abs(seen), PASSED, m))


def pushes(n, a, b, thick, long, side: int, drawn: float, hangs=0.0, down: tuple = (1.0, 0.0), slides=0.0, m=X, up: float = UP) -> tuple:
    """How much farther out than it hangs a bone has a thread (`leans`); below 0 it can come in by so much. It was `drawn` so far from straight down, and `hangs` turned from there by so much:
    straight up nothing holds it. Besides, how much what lies on the bone slides from it, at least as much as it `slides` from the one before."""
    to, points, lets = leans(n, a, b, thick, long, side, m, down, up)
    slides = m.maximum(slides, points)
    lets = m.maximum(slides, lets if isinstance(hangs, float) and not hangs else m.maximum(lets, _slides(abs(hangs), up, m)))
    return _held(to - drawn - hangs, lets), slides


def _slides(turned, up: float = UP, m=X):
    """How much of its hold is lost on cloth by what is turned so far from straight down."""
    return _smooth((turned - up) / (math.pi - up), m)


def _held(by, slides):
    """A push outwards, by and by less as more `slides`; all of it gone, nothing keeps a thread from going anywhere."""
    gone = slides * slides
    return by * (1 - slides) - gone * gone * math.pi


def spreads(high, long, m=X):
    """The angle at which a thread that hangs `high` over the ground comes to it with its end; less than that where little is wanting."""
    short = m.clip(1 - high / long, 0.0, 1.0)
    return m.where(high < long, m.minimum(3 * short, m.arccos(m.clip(1 - short, -1.0, 1.0))), -math.pi)


def _most(a, b, m=X):
    """The larger of the two, and a little more where they are near one another."""
    d = a - b
    return (a + b + m.sqrt(d * d + SOFT * SOFT)) / 2


__all__ = ["CLOTH", "Falling", "Hang", "Hem", "Legs", "Threads"]
