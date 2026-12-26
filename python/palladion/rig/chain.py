"""What bends along a chain of joints: a sleeve with its folds, a tail, a back, a plain limb.

Each point of the resting drawing has a place along the chain and one across it, and keeps both in every pose. Between two
bends it lies on its bone. Around a joint the way goes from one bone's direction to the other's smoothly, so a bend is
round, never creased; a bone drawn out makes what lies on it longer and thinner; and on the inside of a sharp bend what
stands far from the middle is pressed together before it could fold over. A part that is wide against its bones, a fox's
tail, a trunk, bends over more than one of them at a time: its bends run into one another, and it goes round as one curve.

**An elbow is a hinge**: it bends as short as the limb is thick, and its outside comes out towards a corner. Past the bend its two straight
bones would lie over one another inside, and an outline would cross itself there, so each half is pressed against the line on which they
meet, for as far as they do; what is seen is the outline of the two and one crease.

**The bent outline is a constant matrix times a few values**, like one bent by marks (`bend.Marks`, whose `weights` and
`slopes` this has too, so `bend.bendable` takes either). The middle line is linear in the joints' places. Across it a point
stands on the line's normal, which is not linear, so the normal is worked out at a few stations around each joint and
taken between them; two of them at each station, since the two sides of a bend are pressed differently. A chain of n bones has
n + 1 places, n normals and some 2 STATIONS a bend, half as many again at a hinge, whatever is drawn on it."""

from __future__ import annotations

from typing import Sequence

import numpy as np

from palladion import expr as X

#: Stations inside a bend. With 9 the width between them is right to a thousandth at 60 degrees, two at 90 and 2 % at 140.
STATIONS = 9
#: How close stations stand beside a hinge, where its bones only lie on one another, against those inside it.
BESIDE = .5
#: The share of the radius of curvature that a point may stand from the middle before it is held back.
FREE = .6
#: Where the way on at a joint is shorter than this, its bones folded back on one another to within 17 degrees, the fold says where across is.
FOLD = .15
#: How far to either side of a joint a part is round, against how far across it reaches: bent by 80 degrees it is not pressed yet.
ROUND = 2.5
#: A part whose bend would be longer than this share of its shorter bone has no hinge: a wing, a fin.
WIDE = 1.25
#: And one with less than this share of it to either side has no thickness: a line that nothing is drawn along.
THIN = .004
#: How far to either side of a hinge, an elbow or a knee, it bends, against how far across it reaches: the bend is as long as the limb is thick.
HINGE = 1.0
#: How far to either side of it its two bones can come to lie on one another, in how far across the limb reaches: up to 140 degrees.
MEETS = 3.0
#: How far past the line on which they meet each side of them goes, of its distance: so much that no light comes through between them.
TOUCH = 1.06
#: The outside of a hinge, the elbow's own point, comes out so much from the round towards the corner of its bones' edges.
POINT = .4


def _held(x, m, most: float = 1.0):
    """How far a point stands from the middle against how far it would, `x` its distance in radii of the curvature:
    1 up to FREE, and beyond it so that the distance nears `most` and never passes it."""
    far, room = m.maximum(x, FREE), most - FREE
    return m.where(x <= FREE, 1.0, (most - room * m.exp((FREE - far) / room)) / far)


class Chain:
    """A chain at rest: `joints` its places in order, at least two. `round`: how far to either side of an inner joint its
    turn reaches along the chain, a number or one for each; at most as far as its ends. When not given it is half of the shorter
    bone, or as much as what lies on it needs. `across`: how far from the middle that reaches at each inner joint. `hinges`: the
    inner joints, by their number from 1, at which two straight bones meet as at an elbow: the bend is short there and its outside
    has a point, unless `round` is given. `edges`: how far a drawing itself goes to the left and to the right at each inner joint,
    where that is less than `across`, a picture's with its empty rim: at a hinge they come to lie on one another. `volume`: a bone
    drawn out by k is thinner by k ** -volume: 1 keeps the area drawn, .5 the volume of a round limb, 0 the width; one for each joint where it
    differs, a belly's from a neck's."""

    def __init__(self, joints: Sequence, *, round: float | Sequence[float] | None = None, across: float | Sequence[float] = 0.0,
                 hinges: Sequence[int] = (), edges: Sequence[tuple[float, float]] | None = None, volume: float | Sequence[float] = .5):
        self.joints = np.array([tuple(j)[:2] for j in joints], dtype=np.float64)
        n = len(self.joints) - 1
        if n < 1:
            raise ValueError("a chain has at least two joints")
        self.lengths = np.linalg.norm(np.diff(self.joints, axis=0), axis=1)
        if not self.lengths.min() > 1e-9 * max(1.0, np.abs(self.joints).max()):
            raise ValueError(f"joints {int(self.lengths.argmin())} and {int(self.lengths.argmin()) + 1} of the chain stand on one place")
        self.start = np.r_[0, np.cumsum(self.lengths)]  # each joint's place along the chain
        self.across = np.broadcast_to(np.asarray(across, dtype=float), (n - 1,))
        self.edges = np.repeat(self.across[:, None], 2, 1) if edges is None else np.asarray(edges, float).reshape(-1, 2)
        self.asked = None if round is None else np.broadcast_to(np.asarray(round, float), (n - 1,))
        half = np.minimum(self.lengths[:-1], self.lengths[1:]) / 2
        reach = np.maximum(half, ROUND * self.across) if round is None else self.asked
        self.hinges = tuple(sorted(j for j in hinges if round is None and THIN * 2 * half[j - 1] < self.across[j - 1] < WIDE / ROUND * 2 * half[j - 1]))
        for j in self.hinges:
            reach[j - 1] = HINGE * self.across[j - 1]
        reach = np.minimum(reach, np.minimum(self.start[1:-1], self.start[-1] - self.start[1:-1]))
        for between in (self.lengths, self.lengths[::-1]):  # no bend begins before the one before it, or ends after the next one:
            for j in range(1, n - 1):  # each bone's share stays 0 or more
                reach[j] = min(reach[j], reach[j - 1] + between[j])
            reach = reach[::-1]
        self.round, self.bends = reach, reach.copy()
        for j in self.hinges:  # what its inside is pressed on lies beyond the bend
            self.bends[j - 1] = min(max(MEETS * self.across[j - 1], reach[j - 1]), *self.lengths[j - 1:j + 1])
        self.volume = volume
        #: The stretches in which it bends, one for bends that run into one another: (from, until, the bone before, the one after,
        #: the stations inside, their first column, and the number of the station at places along it).
        self.stretches: list[tuple] = []
        for j, (c, h) in enumerate(zip(self.start[1:-1], self.bends)):
            if not h > 0:
                continue
            if self.stretches and c - h < self.stretches[-1][1] - 1e-9 * self.start[-1]:
                a, _, first, _ = self.stretches.pop()
                self.stretches.append((a, c + h, first, j + 1))
            else:
                self.stretches.append((c - h, c + h, j, j + 1))
        at = 2 * n + 1
        for k, (a, b, first, last) in enumerate(self.stretches):
            along, number = self._spaced(a, b)
            count = int(np.rint(number[-1])) - 1
            self.stretches[k] = a, b, first, last, np.interp(np.arange(1, count + 1), number, along), at, (along, number)
            at += 2 * count
        self._size = at
        self.rest = self._numbers(self.joints)

    def __len__(self) -> int:
        """How many values a pose has."""
        return self._size

    def _spaced(self, a: float, b: float) -> tuple[np.ndarray, np.ndarray]:
        """Places along a stretch that bends from `a` to `b`, and the number of the station there, smooth between two: as many as each
        bend takes for itself, fewer where a hinge only lies on itself."""
        near = [c + h * np.linspace(-1.5, 1.5, 61) for c, h in zip(self.start[1:-1], self.round)]
        s = np.unique(np.clip(np.concatenate([np.linspace(a, b, 257), *near]), a, b))
        dense = np.zeros(len(s))
        for c, h, far in zip(self.start[1:-1], self.round, self.bends):
            u = np.abs(s - c)
            for reach, by in ((h, 1.0), (far, BESIDE)):
                if reach > 0:
                    # Whole within the reach, and less over the half of it beyond.
                    dense = np.maximum(dense, by * (STATIONS + 1) / (2 * h) * np.clip(3 - 2 * u / reach, 0, 1))
        number = np.r_[0, np.cumsum((dense[1:] + dense[:-1]) / 2 * np.diff(s))]
        return s, number * (np.ceil(number[-1] - 1e-6) / number[-1])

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
        keeps = lambda s: float(np.interp(s, self.start, np.broadcast_to(np.asarray(self.volume, float), (n + 1,))))  # noqa: E731
        thin = lambda k, by, much: by if not much else by * m.exp(-much * m.log(k))  # noqa: E731

        def normal(x, y, size, k, much):
            f = thin(k, 1.0, much) / size
            return -y * f, x * f

        def mixed(shares, of):
            first, *more = [float(w) * v for w, v in zip(shares, of) if w] or [0.0]
            return sum(more, first)

        out += [normal(*w, k, k, keeps((a + b) / 2)) for w, k, a, b in zip(way, long, self.start, self.start[1:])]
        hinges = {j: self._hinge(j, way, long, m) for j in self.hinges}
        for _, _, _, _, stations, _, _ in self.stretches:
            share, along, grows = self._shares(stations)
            across, sides = np.interp(stations, self.start[1:-1], self.across), ([], [])
            for s, w, gone, dw, wide in zip(stations, share, along, grows, across):
                x, y = (mixed(w, [v[c] for v in way]) for c in (0, 1))
                folds = w.max() < .5 + 1e-9  # the ways of its bones can cancel, which leaves none for a normal to stand on
                size, k = m.sqrt(x * x + y * y + 1e-12), mixed(w, long)
                nx, ny = normal(x, y, size, k, keeps(s))
                dx, dy = (mixed(dw, [v[c] for v in way]) for c in (0, 1)) if wide or folds else (0.0, 0.0)
                bend = (x * dy - y * dx) / (size * size * size)
                if folds:
                    # Folded all the way both sides go out round the tip, which points against the turn (dx, dy) of the way. The outer
                    # side is there at any sharp bend; the inner one comes out as the fold closes, and is the outer one past the half turn.
                    bent = m.minimum(size / (FOLD * k), 1.0)
                    out_by = (bent - 1) * thin(k, 1.0, keeps(s)) / m.sqrt(dx * dx + dy * dy + 1e-12)
                    nx, ny, tx, ty = bent * nx, bent * ny, out_by * dx, out_by * dy
                hinge = next((j for j in self.hinges if abs(s - self.start[j]) < self.bends[j - 1]), None)
                on, point = (None, None) if hinge is None else hinges[hinge](s, gone, (x / size, y / size))
                for i, (side, to) in enumerate(zip((1, -1), sides)):
                    if hinge is None:
                        f = _held(side * float(wide) * bend, m) if wide else 1.0
                    else:
                        f = _held(m.maximum(side * bend, side * on) * float(self.edges[hinge - 1, i]), m, TOUCH)
                        if point is not None:
                            f = f + m.where(m.minimum(side * bend, side * on) < 0, point, 0.0)
                    to.append((f * nx + side * tx, f * ny + side * ty) if folds else (f * nx, f * ny))
            out += sides[0] + sides[1]
        return out

    def _hinge(self, j: int, way: list, long: list, m):
        """What a hinge does beside its bend, for a place on the way `s`, how much of each bone lies before it, and the unit way on there.
        The first is one over how far from the middle the line is on which its two bones meet, positive where that lies to the left; the second how
        far the side comes out that lies away from it, as a share of its distance, None past the bend."""
        wide, start = float(self.across[j - 1]), self.start[j]
        (share,), (middle,), _ = self._shares(np.array([start]))
        there = np.where(np.arange(len(way)) < j, self.lengths, 0.0)

        def told(shares):
            return tuple(sum((float(w) * v[c] for w, v in zip(shares, way) if abs(w) > 1e-12), 0.0) for c in (0, 1))

        qx, qy = told(share)
        size = m.sqrt(qx * qx + qy * qy + 1e-12)
        qx, qy = qx / size, qy / size  # across the line on which they meet

        def at(s, gone, on):
            later = 1.0 if s >= start else -1.0
            lean = on[0] * qy - on[1] * qx  # of the way on from that across the line: 0 at the joint
            (x, y), bone = told(gone - middle), j if later > 0 else j - 1
            off = m.maximum(later * (x * qx + y * qy), .01 * wide)
            ends = min(4 * (1 - abs(s - start) / self.bends[j - 1]), 1.0)
            meets = -later * ends * lean / off
            if abs(s - start) >= self.round[j - 1]:  # past the bend
                return meets, None
            (ux, uy), k, (x, y) = way[bone], long[bone], told(gone - there)
            off = (ux * y - uy * x) / (k * wide)
            inward = m.maximum(off, -off)  # how far the round is within the corner
            straight = m.maximum((ux * on[0] + uy * on[1]) / k, 0.0)
            return meets, POINT * (1 - straight / (1 + inward))

        return at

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
        for a, b, before, after, stations, first, spaced in self.stretches:
            on = np.flatnonzero((s > a) & (s < b))
            if not len(on):
                continue
            out[on, n + 1:2 * n + 1] = 0
            # Between the stations: the smooth way through four neighbours; the stretch's ends are the bones' own normals.
            count = len(stations)
            at = np.interp(s[on], *spaced)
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

    def crossing(self, curves: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
        """Where cubics (n x 4 x 2) go in and out of its hinges: which of them, and the place in its parameter."""
        ends = np.unique([self.start[j] + side * by[j - 1] for j in self.hinges for side in (-1, 1) for by in (self.round, self.bends)])
        none = np.zeros(0, int), np.zeros(0)
        if not len(ends) or not len(curves):
            return none
        s = self.place(curves.reshape(-1, 2))[0].reshape(-1, 4)
        low, high = s.min(1), s.max(1)
        on = np.flatnonzero(np.searchsorted(ends, low) != np.searchsorted(ends, high))
        if not len(on):
            return none
        t = np.linspace(0, 1, 65)
        by = np.stack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t * t * (1 - t), t ** 3], axis=1)
        s = self.place(np.einsum("tk,nkd->ntd", by, curves[on]).reshape(-1, 2))[0].reshape(len(on), -1)
        k, i, e = np.nonzero((s[:, :-1, None] < ends) != (s[:, 1:, None] < ends))
        at = t[i] + (ends[e] - s[k, i]) / (s[k, i + 1] - s[k, i]) * (t[1] - t[0])
        order = np.lexsort((at, k))
        k, at = k[order], at[order]
        apart = (at > 1e-3) & (at < 1 - 1e-3) & np.r_[True, (np.diff(at) > 1e-3) | (np.diff(k) > 0)][:len(at)]
        return on[k[apart]], at[apart]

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
