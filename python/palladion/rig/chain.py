"""What bends along a chain of joints: a sleeve with its folds, a tail, a back, a plain limb.

Each point of the resting drawing has a place along the chain and one across it, and keeps both in every pose. Between two
bends it lies on its bone. Around a joint the way goes from one bone's direction to the other's smoothly, so an elbow is
round, never creased; a bone drawn out makes what lies on it longer and thinner; and on the inside of a sharp bend what
stands far from the middle is pressed together before it could fold over. A part that is wide against its bones, a fox's
tail, a trunk, bends over more than one of them at a time: its bends run into one another, and it goes round as one curve.

**The bent outline is a constant matrix times a few values**, like one bent by marks (`bend.Marks`, whose `weights` and
`slopes` this has too, so `bend.bendable` takes either). The middle line is linear in the joints' places. Across it a point
stands on the line's normal, which is not linear, so the normal is worked out at a few stations around each joint and
taken between them; two of them at each station, since the two sides of a bend are pressed differently. A chain of n bones has
n + 1 places, n normals and 2 STATIONS a bend, more where bends run into one another, whatever is drawn on it."""

from __future__ import annotations

from typing import Sequence

import numpy as np

from palladion import expr as X

#: Stations inside a bend. With 9 the width between them is right to a thousandth at 60 degrees, two at 90 and 2 % at 140.
STATIONS = 9
#: The share of the radius of curvature that a point may stand from the middle before it is held back.
FREE = .6
#: Where the way on at a joint is shorter than this, its bones folded back on one another to within 17 degrees, the fold says where across is.
FOLD = .15
#: How far to either side of a joint a part is round, against how far across it reaches: bent by 80 degrees it is not pressed yet.
ROUND = 2.5


def _held(x, m):
    """How far a point stands from the middle against how far it would, `x` its distance in radii of the curvature:
    1 up to FREE, and beyond it so that the distance nears 1 and never passes it."""
    far = m.maximum(x, FREE)
    return m.where(x <= FREE, 1.0, (1 - (1 - FREE) * m.exp((FREE - far) / (1 - FREE))) / far)


class Chain:
    """A chain at rest: `joints` its places in order, at least two. `round`: how far to either side of an inner joint its
    turn reaches along the chain, a number or one for each; at most as far as its ends. When not given it is half of the shorter
    bone, or as much as what lies on it needs. `across`: how far from the middle that reaches at each inner joint. `volume`: a
    bone drawn out by k is thinner by k ** -volume: 1 keeps the area drawn, .5 the volume of a round limb, 0 the width."""

    def __init__(self, joints: Sequence, *, round: float | Sequence[float] | None = None, across: float | Sequence[float] = 0.0,
                 volume: float = .5):
        self.joints = np.array([tuple(j)[:2] for j in joints], dtype=np.float64)
        n = len(self.joints) - 1
        if n < 1:
            raise ValueError("a chain has at least two joints")
        self.lengths = np.linalg.norm(np.diff(self.joints, axis=0), axis=1)
        if not self.lengths.min() > 1e-9 * max(1.0, np.abs(self.joints).max()):
            raise ValueError(f"joints {int(self.lengths.argmin())} and {int(self.lengths.argmin()) + 1} of the chain stand on one place")
        self.start = np.r_[0, np.cumsum(self.lengths)]  # each joint's place along the chain
        self.across = np.broadcast_to(np.asarray(across, dtype=float), (n - 1,))
        self.asked = None if round is None else np.broadcast_to(np.asarray(round, float), (n - 1,))
        half = np.minimum(self.lengths[:-1], self.lengths[1:]) / 2
        reach = np.maximum(half, ROUND * self.across) if round is None else self.asked
        reach = np.minimum(reach, np.minimum(self.start[1:-1], self.start[-1] - self.start[1:-1]))
        for between in (self.lengths, self.lengths[::-1]):  # no bend begins before the one before it, or ends after the next one:
            for j in range(1, n - 1):  # each bone's share stays 0 or more
                reach[j] = min(reach[j], reach[j - 1] + between[j])
            reach = reach[::-1]
        self.round = reach
        self.volume = volume
        #: The stretches in which it bends, one for bends that run into one another: (from, until, the bone before, the one after,
        #: the stations inside, their first column).
        self.stretches: list[tuple] = []
        at = 2 * n + 1
        for j, (c, h) in enumerate(zip(self.start[1:-1], self.round)):
            if not h > 0:
                continue
            if self.stretches and c - h < self.stretches[-1][1] - 1e-9 * self.start[-1]:
                a, _, first, _, finest = self.stretches.pop()
                self.stretches.append((a, c + h, first, j + 1, min(finest, h)))
            else:
                self.stretches.append((c - h, c + h, j, j + 1, h))
        for k, (a, b, first, last, finest) in enumerate(self.stretches):
            count = max(int(np.ceil((b - a) * (STATIONS + 1) / (2 * finest) - 1e-6)) - 1, STATIONS)
            self.stretches[k] = a, b, first, last, np.linspace(a, b, count + 2)[1:-1], at
            at += 2 * count
        self._size = at
        self.rest = self._numbers(self.joints)

    def __len__(self) -> int:
        """How many values a pose has."""
        return self._size

    def _turned(self, s: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """At places along the chain, for each bend: how much of it is done, that summed up along the way, and how fast it goes."""
        c, h = self.start[1:-1], self.round
        far = s[:, None] - c
        with np.errstate(all="ignore"):
            v = np.where(h > 0, np.clip((far + h) / (2 * h), 0, 1), far >= 0)
            speed = np.where((h > 0) & (np.abs(far) < h), 6 * v * (1 - v) / (2 * h), 0.0)
        return v * v * (3 - 2 * v), np.where(far >= h, far, 2 * h * (v ** 3 - v ** 4 / 2)), speed

    def _shares(self, s: np.ndarray) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
        """The same for each bone: its share of the way on, how much of it lies before, and how fast its share grows."""
        done, along, speed = self._turned(s)
        one, none = np.ones((len(s), 1)), np.zeros((len(s), 1))
        return -np.diff(np.c_[one, done, none]), -np.diff(np.c_[s[:, None], along, none]), -np.diff(np.c_[none, speed, none])

    # -- the values ------------------------------------------------------------------------
    def values(self, joints: Sequence, m=X) -> list[tuple]:
        """The values in a pose, one (x, y) a column: `joints` the places, numbers with `m=numpy`."""
        n, out = len(self.lengths), [tuple(p)[:2] for p in joints]
        if len(out) != n + 1:
            raise ValueError(f"the chain has {n + 1} joints, not {len(out)}")
        way = [tuple((b[c] - a[c]) / float(l) for c in (0, 1)) for a, b, l in zip(out, out[1:], self.lengths)]
        long = [m.sqrt(x * x + y * y + 1e-24) for x, y in way]  # each bone's length against its length at rest
        thin = lambda k, by: by if not self.volume else by * m.exp(-self.volume * m.log(k))  # noqa: E731

        def normal(x, y, size, k):
            f = thin(k, 1.0) / size
            return -y * f, x * f

        def mixed(shares, of):
            first, *more = [float(w) * v for w, v in zip(shares, of) if w]
            return sum(more, first)

        out += [normal(*w, k, k) for w, k in zip(way, long)]
        for _, _, _, _, stations, _ in self.stretches:
            share, _, grows = self._shares(stations)
            across, sides = np.interp(stations, self.start[1:-1], self.across), ([], [])
            for w, dw, wide in zip(share, grows, across):
                x, y = (mixed(w, [v[c] for v in way]) for c in (0, 1))
                folds = w.max() < .5 + 1e-9  # the ways of its bones can cancel, which leaves none for a normal to stand on
                size, k = m.sqrt(x * x + y * y + 1e-12), mixed(w, long)
                nx, ny = normal(x, y, size, k)
                dx, dy = (mixed(dw, [v[c] for v in way]) for c in (0, 1)) if wide or folds else (0.0, 0.0)
                bend = float(wide) * (x * dy - y * dx) / (size * size * size)
                if folds:
                    # Folded all the way both sides go out round the tip, which points against the turn (dx, dy) of the way. The outer
                    # side is there at any sharp bend; the inner one comes out as the fold closes, and is the outer one past the half turn.
                    bent = m.minimum(size / (FOLD * k), 1.0)
                    out_by = (bent - 1) * thin(k, 1.0) / m.sqrt(dx * dx + dy * dy + 1e-12)
                    nx, ny, tx, ty = bent * nx, bent * ny, out_by * dx, out_by * dy
                for side, to in zip((1, -1), sides):
                    f = _held(side * bend, m) if wide else 1.0
                    to.append((f * nx + side * tx, f * ny + side * ty) if folds else (f * nx, f * ny))
            out += sides[0] + sides[1]
        return out

    def _numbers(self, joints) -> np.ndarray:
        with np.errstate(all="ignore"):
            return np.array([[float(c) for c in v] for v in self.values(np.asarray(joints, float).tolist(), np)])

    def moves(self, joints: Sequence, m=X) -> list[tuple]:
        """The values less those at rest: what `Bendable.path` takes. `joints`: the places in the pose, expressions."""
        return [(x - float(a), y - float(b)) for (x, y), (a, b) in zip(self.values(joints, m), self.rest)]

    def moved(self, joints) -> np.ndarray:
        """The same in numbers."""
        return self._numbers(joints) - self.rest

    # -- the drawing -----------------------------------------------------------------------
    def middle(self, s) -> tuple[np.ndarray, ...]:
        """At `s` along the resting chain: the point, the unit way on, the speed, and the curvature, left positive."""
        s = np.atleast_1d(np.asarray(s, dtype=float))
        way = np.diff(self.joints, axis=0) / self.lengths[:, None]
        share, along, grows = self._shares(s)
        p, q, dq = self.joints[0] + along @ way, share @ way, grows @ way
        size = np.maximum(np.linalg.norm(q, axis=1), 1e-9)
        return p, q / size[:, None], size, (q[:, 0] * dq[:, 1] - q[:, 1] * dq[:, 0]) / size ** 3

    def place(self, points) -> tuple[np.ndarray, np.ndarray]:
        """Where points of the resting drawing stand: along the chain and across it, by the nearest point of the middle.
        What lies past an end is measured along that end's bone."""
        P = np.asarray(points, dtype=float).reshape(-1, 2)
        whole, room = self.start[-1], self.start[-1] + np.linalg.norm(P - self.joints.mean(0), axis=1).max(initial=0)
        grid = np.r_[-room, np.linspace(0, whole, 160), whole + room]
        c = self.middle(grid)[0]
        (ax, ay), (dx, dy) = c[:-1].T, np.diff(c, axis=0).T
        x, y = P[:, :1] - ax, P[:, 1:] - ay
        t = np.clip((x * dx + y * dy) / (dx * dx + dy * dy), 0, 1)
        k = np.argmin((x - t * dx) ** 2 + (y - t * dy) ** 2, axis=1)
        s = grid[k] + t[np.arange(len(P)), k] * np.diff(grid)[k]
        for _ in range(12):
            p, on, size, bend = self.middle(s)
            e = P - p
            off = -e[:, 0] * on[:, 1] + e[:, 1] * on[:, 0]
            step = np.clip((e * on).sum(1) / (size * np.maximum(1 - bend * off, .2)), -.02 * whole, .02 * whole)
            s = s + step
            if np.abs(step).max(initial=0) < 1e-13 * whole:
                break
        p, on, _, _ = self.middle(s)
        e = P - p
        return s, -e[:, 0] * on[:, 1] + e[:, 1] * on[:, 0]

    def _by(self, s: np.ndarray, d: np.ndarray) -> np.ndarray:
        """The weights of places along and across."""
        n, rows = len(self.lengths), np.arange(len(s))
        out = np.zeros((len(s), len(self)))
        by_bone = self._shares(s)[1] / self.lengths
        out[:, :n + 1] = np.c_[np.ones(len(s)), by_bone] - np.c_[by_bone, np.zeros(len(s))]
        out[rows, n + 1 + np.clip(np.searchsorted(self.start, s, "right") - 1, 0, n - 1)] = d
        for a, b, before, after, stations, first in self.stretches:
            on = np.flatnonzero((s > a) & (s < b))
            if not len(on):
                continue
            out[on, n + 1:2 * n + 1] = 0
            # Between the stations: the smooth way through four neighbours; the stretch's ends are the bones' own normals.
            count = len(stations)
            at = (s[on] - a) / (b - a) * (count + 1)
            k = np.clip(np.floor(at).astype(int), 0, count)
            t = at - k
            share = np.stack([(-t + 2 * t ** 2 - t ** 3) / 2, (2 - 5 * t ** 2 + 3 * t ** 3) / 2, (t + 4 * t ** 2 - 3 * t ** 3) / 2,
                              (t ** 3 - t ** 2) / 2], axis=1)
            column = first + np.where(d[on] >= 0, 0, count)
            for c in range(4):
                m = np.clip(k - 1 + c, 0, count + 1)
                to = np.where(m == 0, n + 1 + before, np.where(m == count + 1, n + 1 + after, column + m - 1))
                np.add.at(out, (on, to), share[:, c] * d[on])
        return out

    def _pressed(self, s: np.ndarray, d: np.ndarray) -> np.ndarray:
        """The place across that stands `d` from the middle at rest, where the resting chain bends."""
        unit = self._by(s, np.where(d >= 0, 1.0, -1.0))
        n = len(self.lengths)
        unit[:, :n + 1] = 0
        return d / np.maximum(np.linalg.norm(unit @ self.rest, axis=1), 1e-6)

    def weights(self, points) -> np.ndarray:
        """One row a point of the resting drawing, one column a value."""
        s, d = self.place(points)
        return self._by(s, self._pressed(s, d))

    def slopes(self, points) -> np.ndarray:
        """How the weights change along x and along y: points x 2 x columns."""
        s, d = self.place(points)
        _, on, size, bend = self.middle(s)
        e = 1e-6 * self.start[-1]
        ds = (self._by(s + e, self._pressed(s + e, d)) - self._by(s - e, self._pressed(s - e, d))) / (2 * e)
        # Across, on the side the point is on: what stands on the middle belongs to both sides alike.
        side = np.where(d >= 0, 1.0, -1.0)
        dd = (self._by(s, self._pressed(s, d + side * e)) - self._by(s, self._pressed(s, d))) / (side * e)[:, None]
        along = on / (size * np.maximum(1 - bend * d, .2))[:, None]
        left = np.stack([-on[:, 1], on[:, 0]], axis=1)
        return along[:, :, None] * ds[:, None] + left[:, :, None] * dd[:, None]

    def poses(self, turns: Sequence[float] = (1.2, 2.4)) -> list[np.ndarray]:
        """Moves to measure a drawing's bend by: every inner joint turned either way, one at a time, by each of `turns`."""
        out = []
        for j in range(1, len(self.joints) - 1):
            for a in turns:
                for a in (a, -a):
                    p = self.joints.copy()
                    c, s = np.cos(a), np.sin(a)
                    p[j + 1:] = p[j] + (p[j + 1:] - p[j]) @ np.array([[c, s], [-s, c]])
                    out.append(self.moved(p))
        return out or [np.zeros((len(self), 2))]


def outline(chain: Chain, width: Sequence[float] | float, *, at: Sequence[float] | None = None, ends: tuple[bool, bool] = (True, True),
            a: float = -1.0, b: float = 1.0) -> tuple[list[int], np.ndarray]:
    """A plain limb at rest as (verbs, points): `width` across it at even places along the chain (or at `at`, shares of its
    length), smooth between them and never beyond them; round at the `ends`, or cut straight where an end is False. `a` and
    `b`: the band between these shares of the half width, for a shade or a stripe along it."""
    from palladion.ir import schema_fb as fb

    V, w = fb.PathVerb, np.atleast_1d(np.asarray(width, dtype=float)) / 2
    x = np.linspace(0, 1, len(w)) if at is None else np.asarray(at, dtype=float)
    if len(x) != len(w):
        raise ValueError(f"{len(w)} widths at {len(x)} places")
    L = chain.start[-1]
    knots = [chain.start, *(chain.start[j + 1] + h * np.linspace(-1, 1, 5) for j, h in enumerate(chain.round)), x * L]
    s = np.unique(np.round(np.clip(np.concatenate(knots), 0, L), 9))
    r, dr = _through(x * L, w, s)

    def side(share):
        p, on, size, bend = chain.middle(s)
        left, d = np.stack([-on[:, 1], on[:, 0]], axis=1), share * r
        return p + d[:, None] * left, (size * (1 - bend * d))[:, None] * on + (share * dr)[:, None] * left

    def curves(p, t, back):
        if back:
            p, t = p[::-1], -t[::-1]
        step = np.abs(np.diff(s))[::-1] if back else np.diff(s)
        return [q for i, h in enumerate(step) for q in (p[i] + t[i] * h / 3, p[i + 1] - t[i + 1] * h / 3, p[i + 1])]

    def cap(p, q, way):
        """The half circle from p to q that bulges along `way`."""
        mid, half, k = (p + q) / 2, (q - p) / 2, .5522847498
        top = mid + way * np.linalg.norm(half)
        out = way * np.linalg.norm(half) * k
        return [p + out, top - half * k, top, top + half * k, q + out, q]

    (low, dl), (high, dh) = side(a), side(b)
    on = chain.middle(np.array([0, L]))[1]
    points, verbs = [low[0], *curves(low, dl, False)], [V.MoveTo] + [V.CubicTo] * (len(s) - 1)
    for end, there, way in ((1, high[-1], on[1]), (0, low[0], -on[0])):
        if ends[end] and r[-end] > 0:
            points += cap(points[-1], there, way)
            verbs += [V.CubicTo] * 2
        elif end:
            points.append(there)
            verbs.append(V.LineTo)
        if end:
            points += curves(high, dh, True)
            verbs += [V.CubicTo] * (len(s) - 1)
    return verbs + [V.Close], np.array(points)


def _through(x: np.ndarray, y: np.ndarray, at: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The smooth curve through the points (x, y) that never passes beyond them, and its slope (Fritsch and Carlson)."""
    if len(x) == 1:
        return np.full(at.shape, y[0]), np.zeros(at.shape)
    h, m, t = np.diff(x), np.diff(y) / np.diff(x), np.zeros_like(y)
    for i in range(1, len(y) - 1):
        if m[i - 1] * m[i] > 0:
            p, q = 2 * h[i] + h[i - 1], h[i] + 2 * h[i - 1]
            t[i] = (p + q) / (p / m[i - 1] + q / m[i])
    i = np.clip(np.searchsorted(x, at, "right") - 1, 0, len(h) - 1)
    v = np.clip((at - x[i]) / h[i], 0, 1)
    value = (y[i] * (1 + 2 * v) * (1 - v) ** 2 + h[i] * t[i] * v * (1 - v) ** 2 + y[i + 1] * v * v * (3 - 2 * v)
             + h[i] * t[i + 1] * v * v * (v - 1))
    slope = (6 * v * (1 - v) * (y[i + 1] - y[i]) / h[i] + t[i] * (1 - v) * (1 - 3 * v) + t[i + 1] * v * (3 * v - 2))
    return value, slope
