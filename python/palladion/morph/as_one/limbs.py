"""How the parts that two drawings both have go from the one to the other: each turns, and they stay where they are joined.

A pair of parts is a **limb**: the same places of its outline in both drawings, and a mesh of triangles between them. Of every triangle it is known how far it turns from the one drawing to the other,
which way round being told by its neighbours', and what is left is how it is stretched. On the way it has turned by the share of that, and is stretched by it; so an arm that bends at the elbow bends there, and is as
long and as thick all the way. (As-rigid-as-possible interpolation, Alexa and others 2000, here of many pieces that lie over one another.)

Limbs that touch in both drawings are **joined** at the place that moves least from one to the other of the two: that is the shoulder, the hip, the middle of a pupil on an eye. All limbs together are one sum of
squares, solved for some shares of the way (`Moved.told`); one curve through these is the way of each place."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Sequence

import numpy as np

from palladion.morph.laid.outline import area

from .contour import OF_ONE, SMALL, _needed, _Round, _together, _within
from .parts import Looks, Met, Part, even, lies

#: Laid on each other no worse than this, two outlines go along each other as they lie; else they are walked along together by how they are bent, as a limb that has turned is.
STIFF, STEPS = .16, 128
#: How much a joint counts against the parts it joins; how thick a line is for that, of its length; and how near the ends of the way it is told.
HOLDS, THIN = 1e3, .03


@dataclass(eq=False)
class Strand:
    """One line of a limb: `ends` its places in either drawing, a row a place; `faces` its triangles, or the pieces of a line; `turn` by how much each of these turns."""

    ends: tuple[np.ndarray, np.ndarray]
    closed: bool
    faces: np.ndarray
    turn: np.ndarray
    wide: float
    at: int = 0  # which of all places is its first


@dataclass(eq=False)
class Limb:
    parts: tuple[Part, Part]
    strands: list[Strand]
    turn: float = 0.0
    joins: list = field(default_factory=list)


def _z(p) -> np.ndarray:
    p = np.asarray(p, float)
    return p[..., 0] + 1j * p[..., 1]


def _xy(z) -> np.ndarray:
    return np.stack([np.real(z), np.imag(z)], -1)


def nearest(angle, to):
    """An angle, whole turns more or less, so that it is nearest to another."""
    return angle + 2 * math.pi * np.round((to - angle) / (2 * math.pi))


# -- the same places of two lines ---------------------------------------------------------------------------------
def _fits(a: np.ndarray, b: np.ndarray, closed: bool, about: float | None) -> tuple[complex, float, float]:
    """The turn and growth by which the one lies best on the other, of those as good the nearest to the angle `about`; how badly it lies; and how far along the other its beginning lies."""
    n = 256 if closed else 64
    p, q = even(a, closed, n)[None], even(b, closed, n)[None]
    p, q = p - p.mean(), q - q.mean()
    much, more = float((np.abs(p) ** 2).sum()), float((np.abs(q) ** 2).sum())
    if closed:
        c = np.fft.ifft(np.conj(np.fft.fft(p[0])) * np.fft.fft(q[0]))
    else:
        c = np.array([np.vdot(p[0], q[0]), np.vdot(p[0], q[0, ::-1])])
    off = np.sqrt(np.maximum(1 - (np.abs(c) / math.sqrt(max(much * more, 1e-30))) ** 2, 0))
    cost = off if about is None else off + .12 * np.abs(np.angle(c * np.exp(-1j * about))) / math.pi
    k = int(cost.argmin())
    return complex(c[k] / max(much, 1e-30)), float(off[k]), k / len(c) if closed else float(k)


def _same_places(a: np.ndarray, b: np.ndarray, closed: bool, about: float | None, slack: float, alike: bool, marks: Sequence[tuple]) -> tuple[np.ndarray, np.ndarray, complex]:
    """Places of the two lines that go together, a row each, and how the one is turned and grown to lie on the other. `alike`: whether they are told by as many places in the same way."""
    if closed and area(b) * area(a) < 0:
        b = b[::-1]
    turn, off, begins = _fits(a, b, closed, about)
    if alike and len(a) == len(b):  # the same line, bent by whoever drew it?
        for q in (b, *([b[::-1]] if not closed else [])):
            d, e = (np.abs(np.diff(_z(np.vstack([x, x[:1]]) if closed else x))) for x in (a, q))
            long = np.log((e + 1e-9 * e.sum()) / (d + 1e-9 * d.sum()) * d.sum() / max(e.sum(), 1e-30))
            if np.average(np.abs(long), weights=d) < .12:
                z, w = _z(a) - _z(a).mean(), _z(q) - _z(q).mean()
                own = complex(np.vdot(z, w) / max(float((np.abs(z) ** 2).sum()), 1e-30))
                return a, q, own if off > .05 else turn
    if not closed:
        q = b[::-1] if begins else b
        u = [_along(x, False) for x in (a, q)]
        at = np.unique(np.round(np.concatenate(u), 6))
        return (*(_at(x, s, at, False) for x, s in zip((a, q), u)), turn)
    size = math.sqrt(max(abs(area(a)), 1e-30))
    if area(a) < 0:
        a, b = a[::-1], b[::-1]
        begins = _fits(a, b, True, float(np.angle(turn)))[2]
    # both told in the first one's place and size
    back = (_z(b) - even(b, True, 256).mean()) / turn + even(a, True, 256).mean()
    p, q = a / size, _xy(back) / size
    marks = [(np.asarray(x) / size, np.asarray(y) / size) for x, y in marks]
    one, two = _Round(p, SMALL), _Round(q, SMALL)
    if off < STIFF:
        steps = _walked(one, two, begins)
    else:
        steps = _together(one, two, marks, (1.0, .15, .7, 20.0, 0.0, .006, .02), 0.0, STEPS)
    m = len(steps)
    v = np.arange(-m, 2 * m + 1)
    long = np.vstack([steps - 1, steps, steps + 1, steps[:1] + 2])
    at = []
    for d, r in enumerate((one, two)):
        s = r.s[:-1][_needed(r.line, slack / size, 24 * slack / size)]
        s = np.concatenate([s - 1, s, s + 1, s + 2])
        x = np.interp(s, long[:, d], v)
        at.append(x[(x >= 0) & (x < m)])
    at = np.unique(np.round(np.concatenate(at), 3))
    if len(at) < 3:
        at = np.arange(0, m, m / 8)
    s, t = (np.interp(at, v, long[:, d]) for d in (0, 1))
    whole = lambda line, s: _at(np.vstack([line, line[:1]]), np.r_[_along(line, True), 1.0], np.mod(s, 1), False)  # noqa: E731
    return whole(a, s), whole(b, t), turn


def _along(line: np.ndarray, closed: bool) -> np.ndarray:
    d = np.abs(np.diff(_z(np.vstack([line, line[:1]]) if closed else line)))
    s = np.r_[0, np.cumsum(d)]
    s = s / max(s[-1], 1e-30)
    return s[:-1] if closed else s


def _at(line, s, u, _closed) -> np.ndarray:
    return np.stack([np.interp(u, s, line[:, c]) for c in (0, 1)], 1)


def _walked(a: _Round, b: _Round, begins: float, n: int = 96, wide: int = 10) -> np.ndarray:
    """Two closed lines that lie on each other along together: how far along each, a row a step, by the least sum of how far their places lie apart and how unlike the lines go there."""
    u = np.arange(n) / n
    p, q = _z(a(u)), _z(b(u + begins))
    way = lambda x: (lambda t: t / np.maximum(np.abs(t), 1e-12))(np.roll(x, -1) - np.roll(x, 1))  # noqa: E731
    s, t = way(p), way(q)
    k = np.arange(-wide, wide + 1)
    j = np.arange(n)[:, None] + k  # the second's place against each of the first's, a little on or back
    e = 6 * np.abs(p[:, None] - q[j % n]) ** 2 + .25 * (1 - np.real(np.conj(s)[:, None] * t[j % n])) + 2e-3 * np.abs(k)
    m, w = len(k), np.full((n + 1, len(k)), np.inf)
    w[0] = 2e-3 * np.abs(k)
    came = np.zeros((n + 1, m), int)
    on = np.array([2, 1, 0, 3, 4])  # how far the second goes on while the first goes one on, less one: from there it came
    for i in range(1, n + 1):
        c = e[i % n]
        from_ = np.full((5, m), np.inf)
        for x, step in enumerate(on):
            d = step - 1
            lo, hi = max(0, d), min(m, m + d)
            from_[x, lo:hi] = w[i - 1, lo - d:hi - d] + .01 * abs(d)
        came[i] = on[from_.argmin(0)] - 1
        w[i] = from_.min(0) + c
    end = int((w[n] + 2e-3 * np.abs(k)).argmin())
    x, out = end, []
    for i in range(n, 0, -1):
        out.append(k[x])
        x -= came[i, x]
    first = k[x]
    slip = np.array([first, *out[::-1]], float)
    slip -= (slip[-1] - slip[0]) * np.arange(n + 1) / n  # round again it is where it began
    from scipy import ndimage

    slip = ndimage.gaussian_filter1d(slip[:-1], 1.0, mode="wrap")
    t = np.maximum.accumulate((np.arange(n) + slip) / n + 1e-6 * np.arange(n))
    return np.stack([u, t + begins], 1)


# -- a mesh and how it turns ----------------------------------------------------------------------------------------
def _mesh(p: np.ndarray, closed: bool) -> np.ndarray:
    n = len(p)
    if not closed:
        return np.stack([np.arange(n - 1), np.arange(1, n)], 1)
    from scipy.spatial import Delaunay, QhullError

    size = float(np.ptp(p, 0).max())
    round_ = np.stack([np.arange(n), (np.arange(n) + 1) % n], 1)
    if abs(area(p)) < 1e-5 * size * size:
        return round_
    try:
        t = Delaunay(p).simplices
    except QhullError:
        return round_
    a, b, c = (p[t[:, k]] for k in range(3))
    much = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
    t = np.where((much < 0)[:, None], t[:, ::-1], t)
    t = t[(np.abs(much) > 1e-9 * size * size) & _within(p, (a + b + c) / 3)]
    return t if len(np.unique(t)) >= .6 * n else round_


def _gradients(p: np.ndarray, faces: np.ndarray, thin: float) -> tuple:
    """For every face the two numbers by which its corners give how what lies on it changes, as complex numbers, and how much it counts."""
    if faces.shape[1] == 2:
        d = _z(p[faces[:, 1]]) - _z(p[faces[:, 0]])
        long = np.maximum(np.abs(d), 1e-12)
        return np.stack([-1 / d.astype(complex), 1 / np.where(np.abs(d) < 1e-12, 1e-12, d)], 1), np.zeros((len(faces), 2), complex), long * thin
    z = _z(p[faces])
    e = np.stack([z[:, 2] - z[:, 1], z[:, 0] - z[:, 2], z[:, 1] - z[:, 0]], 1)
    twice = np.imag(np.conj(e[:, 2]) * -e[:, 1])
    # x = sum of w_k x_k; along z and across it (the parts of a map that turn and those that turn over)
    keep = 1j * np.conj(e) / (2 * twice[:, None])
    return -keep, None, twice / 2


def _turns(p: np.ndarray, q: np.ndarray, faces: np.ndarray, closed: bool, first: complex, thin: float) -> np.ndarray:
    """By how much every face turns from p to q, whole turns told by its neighbours', and that of all of them by `first`."""
    from scipy import sparse
    from scipy.sparse import csgraph

    g, _, much = _gradients(p, faces, thin)
    if faces.shape[1] == 2:
        f = (_z(q[faces[:, 1]]) - _z(q[faces[:, 0]])) * g[:, 1]
    else:
        f = (g * _z(q[faces])).sum(1)
    n = len(faces)
    f = f * np.exp(-1j * np.angle(first))
    # neighbours have a side, or of a line a place, in common
    if faces.shape[1] == 3:
        sides = np.sort(np.concatenate([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]]), 1)
        key = sides[:, 0] * (len(p) + 1) + sides[:, 1]
    else:
        key = faces.T.ravel()
    own = np.tile(np.arange(n), len(key) // n)
    k = np.argsort(key, kind="stable")
    two = key[k][1:] == key[k][:-1]
    i, j = own[k][:-1][two], own[k][1:][two]
    beside = sparse.coo_matrix((np.ones(2 * len(i)), (np.r_[i, j], np.r_[j, i])), (n, n)).tocsr()
    # what is small and out of shape turns as what is round it
    v = f * much
    for _ in range(3):
        v = .5 * v + .5 * (beside @ v + v) / (np.asarray(beside.sum(1)).ravel() + 1)
    angle = np.angle(np.where(np.abs(v) < 1e-30, 1, v))
    done, out = np.zeros(n, bool), angle.copy()
    for start in np.argsort(-much):
        if done[start]:
            continue
        order, before = csgraph.breadth_first_order(beside, start, directed=False)
        for x in order[1:]:
            out[x] = nearest(out[x], out[before[x]])
        done[order] = True
    middle = float(np.average(out, weights=much)) if much.sum() else 0.0
    return out - 2 * math.pi * round(middle / (2 * math.pi)) + np.angle(first)


class _Places:
    """Where places lie on the limb's strands in one of the drawings: on the nearest face of any."""

    def __init__(self, limb: Limb, of: int):
        self.faces, self.at, self.turn, self.ends = [], [], [], ([], [])
        n = 0
        for s in limb.strands:
            f = s.faces if s.faces.shape[1] == 3 else np.column_stack([s.faces, s.faces[:, 1]])
            self.faces.append(f + n)
            self.at.append(np.arange(len(s.ends[0])) + s.at)
            self.turn.append(s.turn)
            n += len(s.ends[0])
            for e, x in zip(self.ends, s.ends):
                e.append(x)
        self.faces, self.at, self.turn = np.concatenate(self.faces), np.concatenate(self.at), np.concatenate(self.turn)
        self.ends = tuple(np.concatenate(e) for e in self.ends)
        self.of = of

    def __call__(self, x: np.ndarray) -> tuple:
        """For places: the three corners, how much each counts, and the turn there; what lies outside is on the edge."""
        p = self.ends[self.of][self.faces]
        best, face, by = np.full(len(x), np.inf), np.zeros(len(x), int), np.zeros((len(x), 3))
        a, b, c = p[:, 0], p[:, 1], p[:, 2]
        twice = (b[:, 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (c[:, 0] - a[:, 0])
        for at in range(0, len(x), 512):
            y = x[at:at + 512, None]
            off, w = np.full((y.shape[0], len(p)), np.inf), np.zeros((y.shape[0], len(p), 3))
            for i, j in ((0, 1), (1, 2), (2, 0)):
                s, d = p[None, :, i], (p[:, j] - p[:, i])[None]
                u = np.clip(((y - s) * d).sum(2) / np.maximum((d ** 2).sum(2), 1e-30), 0, 1)
                far = np.linalg.norm(y - s - u[..., None] * d, axis=2)
                new = far < off
                off = np.where(new, far, off)
                row = np.zeros_like(w)
                row[..., i], row[..., j] = 1 - u, u
                if i == j:
                    row[..., i] = 1
                w = np.where(new[..., None], row, w)
            with np.errstate(all="ignore"):
                v = ((y[..., 0] - a[:, 0]) * (c[:, 1] - a[:, 1]) - (y[..., 1] - a[:, 1]) * (c[:, 0] - a[:, 0])) / twice
                r = ((b[:, 0] - a[:, 0]) * (y[..., 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (y[..., 0] - a[:, 0])) / twice
                full = (v >= 0) & (r >= 0) & (v + r <= 1) & (np.abs(twice) > 0)
            off = np.where(full, 0, off)
            w = np.where(full[..., None], np.stack([1 - v - r, v, r], 2), w)
            k = off.argmin(1)
            i = np.arange(len(k))
            face[at:at + 512], best[at:at + 512], by[at:at + 512] = k, off[i, k], w[i, k]
        return self.faces[face], by, self.turn[face], best


# -- all limbs together ------------------------------------------------------------------------------------------------
class Moved:
    """The limbs of all pairs, joined, on their way. `told`: at each of `shares` where all their places are, about the `middles` of the drawings and as large as the first: places x shares x 2."""

    def __init__(self, first: Looks, second: Looks, got: Met, middles: np.ndarray, grows: float, slack: float, marks: Sequence[tuple] = ()):
        self.looks, self.middles, self.grows, self.marks = (first, second), middles, grows, marks
        n = len(got.pairs)
        self.pairs = got.pairs
        self.limbs: list[Limb | None] = [None] * n
        self.on: list = [None] * n
        self.joints = []
        order = self._tree(got)
        count = 0
        for k, by in order:
            i, j = got.pairs[k]
            about = float(np.angle(got.turns[k]))
            if by is not None:
                about = nearest(about, self._turn_at(by, self._where(k, by)))
            limb = _limb(first.parts[i], second.parts[j], about, grows, slack, by is None, self._near(k, by), marks)
            if by is not None:  # the way round that is nearest to what it is joined to
                here = self._where(k, by)
                self.limbs[k] = limb
                self._place(k)
                there, own = self._turn_at(by, here), self._turn_at(k, here)
                more = 2 * math.pi * round((there - own) / (2 * math.pi))
                for s in limb.strands:
                    s.turn = s.turn + more
                limb.turn += more
            for s in limb.strands:
                s.at = count
                count += len(s.ends[0])
            self.limbs[k] = limb
            self._place(k)
        self.count = count
        self.most = max((float(np.abs(s.turn).max()) for x in self.limbs for s in x.strands), default=0.0)
        kinds = (.25, 3), (1.7, 5), (3.6, 7)
        n = next((k for most, k in kinds if self.most <= most), 9)
        self.shares = tuple(np.arange(n) / (n - 1))
        for k, by in order:
            if by is not None:
                self._join(k, by, True)
        held = {frozenset(x[:2]) for x in self.joints}
        for a in range(len(self.pairs)):
            for b in range(a):
                if frozenset((a, b)) not in held and self._touch(a, b, 0) > 0 and self._touch(a, b, 1) > 0:
                    self._join(a, b, False)
        self.told = self._solved()

    def _place(self, k: int) -> None:
        self.on[k] = _Places(self.limbs[k], 0), _Places(self.limbs[k], 1)

    def _touch(self, a: int, b: int, of: int) -> float:
        i, j = self.pairs[a][of], self.pairs[b][of]
        look = self.looks[of]
        return float(look.touch[i, j]) / max(1.0, min(look.masks[i].sum(), look.masks[j].sum()))

    def _where(self, a: int, b: int) -> np.ndarray:
        """Where in the first drawing two limbs touch."""
        i, j = self.pairs[a][0], self.pairs[b][0]
        look = self.looks[0]
        return look.at[i, j] if look.touch[i, j] > 0 else look.parts[i].middle

    def _turn_at(self, k: int, at) -> float:
        return float(self.on[k][0](np.asarray(at)[None])[2][0])

    def _near(self, k: int, by) -> list[tuple]:
        """Where a limb touches the one it hangs on, in both drawings: the same place of it."""
        if by is None or not (self._touch(k, by, 0) > 0 and self._touch(k, by, 1) > 0):
            return []
        i, j = zip(self.pairs[k], self.pairs[by])
        return [tuple(look.at[a, b] for look, (a, b) in zip(self.looks, (i, j)))]

    def _tree(self, got: Met) -> list[tuple[int, int | None]]:
        """The limbs in such an order that each hangs on one before it, and on which."""
        n = len(got.pairs)
        a = [x.parts for x in self.looks]
        middle = [np.array([a[of][p[of]].middle for p in got.pairs]).reshape(-1, 2) for of in (0, 1)]
        z = np.array(got.turns)
        much = np.array([a[0][i].much + a[1][j].much / self.grows ** 2 for i, j in got.pairs])
        by = np.zeros((n, n))
        for k in range(n):
            for m in range(n):
                if k == m:
                    continue
                t = min(self._touch(k, m, 0), 1.0) + min(self._touch(k, m, 1), 1.0)
                both = self._touch(k, m, 0) > 0 and self._touch(k, m, 1) > 0
                at = self._where(k, m)
                w = [_z(middle[1][x]) + z[x] * (_z(at) - _z(middle[0][x])) for x in (k, m)]
                size = math.sqrt(min(much[k], much[m])) * self.grows
                apart = abs(w[0] - w[1]) / max(size + .05 * self.looks[1].size, 1e-12)
                far = np.linalg.norm(middle[0][k] - middle[0][m]) / self.looks[0].size
                by[k, m] = (.2 + t) / (1 + 4 * apart ** 2) * (1 + .5 * math.sqrt(much[m] / much.max())) if both else 1e-3 / (1 + far)
        seen = np.array([a[0][i].seen + a[1][j].seen / self.grows ** 2 for i, j in got.pairs])
        root = int((much * (seen > 0) + 1e-9 * much).argmax())
        out, left, best, on = [(root, None)], set(range(n)) - {root}, by[:, root].copy(), np.full(n, root)
        while left:
            k = max(left, key=lambda k: best[k])
            out.append((k, int(on[k])))
            left.remove(k)
            new = by[:, k] > best
            best[new], on[new] = by[new, k], k
        return out

    def _join(self, a: int, b: int, needed: bool) -> None:
        """Joins two limbs at the place of both that moves least against either."""
        look, (i, j) = self.looks[0], zip(self.pairs[a], self.pairs[b])
        n = look.masks.shape[1]
        places = [look.at[i]] if look.touch[i] > 0 else [look.parts[i[0]].middle]
        if look.touch[i] > 0:
            y, x = np.nonzero(look.masks[i[0]] & look.masks[i[1]])
            if len(x):
                few = np.linspace(0, len(x) - 1, min(len(x), 48)).astype(int)
                places += list(look.low + (np.stack([x, y], 1)[few] + .5) * look.cell)
            else:  # they only touch
                ends = np.concatenate([s.ends[0] for s in self.limbs[a].strands])
                *_, off = self.on[b][0](ends)
                places += [x for x, d in zip(ends, off) if d < off.min() + 2 * look.cell]
        x = np.array(places)
        one, two = self.on[a][0](x), self.on[b][0](x)
        first, second = ([(self.on[k][of].ends[of][f] * w[..., None]).sum(1) for (f, w, _, _), k in ((one, a), (two, b))] for of in (0, 1))
        d, e = _z(first[0] - first[1]), _z(second[0] - second[1])
        slid = np.abs(e - self.grows * np.exp(1j * two[2]) * d)
        size = math.sqrt(min(self.looks[0].parts[self.pairs[a][0]].much, self.looks[0].parts[self.pairs[b][0]].much))
        k = int((slid / self.grows + .15 * np.linalg.norm(x - x[0], axis=1) + np.abs(d)).argmin())
        off = slid[k] / self.grows
        if not needed and off > .06 * size + .004 * look.size:
            return
        # what lies in the other goes with its turn; else it goes with the mean of both
        self.joints.append((a, b, self.on[a][0].at[one[0][k]], one[1][k], self.on[b][0].at[two[0][k]], two[1][k], d[k], e[k], float(two[2][k]), size * size, 1.0 if needed else .2))

    def _solved(self) -> np.ndarray:
        """All places at each of the shares."""
        from scipy import sparse
        from scipy.sparse.linalg import splu

        rows, cols, by, want, at = [], [], [], [], 0
        t = np.array(self.shares)
        first = np.concatenate([s.ends[0] for _, s in self._strands()]) - self.middles[0]
        for limb, s in self._strands():
            p, q = s.ends[0], s.ends[1] / self.grows
            # the outline itself holds its form too, a little, for a triangle is no good at that where the places lie close
            sheets = [(s.faces, s.turn)]
            thin = s.wide if s.wide else THIN * float(np.ptp(p, 0).max())
            if s.faces.shape[1] == 3:
                n = len(p)
                sides = np.stack([np.arange(n), (np.arange(n) + 1) % n], 1)
                sheets.append((sides, self._side_turns(s, sides)))
                thin = .02 * math.sqrt(max(abs(area(p)), 1e-30))
            for faces, turn in sheets:
                if faces.shape[1] == 2:
                    d, e = (_z(x[faces[:, 1]]) - _z(x[faces[:, 0]]) for x in (p, q))
                    long = np.maximum(np.abs(d), 1e-9 * max(float(np.ptp(p, 0).max()), 1e-12))
                    w = np.sqrt(thin / long)
                    k = len(faces)
                    r = at + np.arange(k)
                    rows += [r, r]
                    cols += [faces[:, 0] + s.at, faces[:, 1] + s.at]
                    by += [-w, w]
                    # as long on the way as between the two, turned by its share
                    own = d[:, None] * (1 - t) + (e * np.exp(-1j * turn))[:, None] * t
                    want.append(w[:, None] * own * np.exp(1j * turn[:, None] * t))
                    at += k
                else:
                    z = _z(p[faces])
                    e = np.stack([z[:, 2] - z[:, 1], z[:, 0] - z[:, 2], z[:, 1] - z[:, 0]], 1)
                    twice = np.imag(np.conj(e[:, 0]) * e[:, 1])
                    w = np.sqrt(np.maximum(twice / 2, 1e-30))
                    grad = 1j * e / twice[:, None]  # of each corner's share, as a complex number
                    x = _z(q[faces])
                    k = len(faces)
                    for part, own in ((np.real, (1.0, 0.0)), (np.imag, (0.0, 1.0))):
                        r = at + np.arange(k)
                        c = w[:, None] * part(grad)
                        for v in range(3):
                            rows.append(r)
                            cols.append(faces[:, v] + s.at)
                            by.append(c[:, v])
                        m0 = (c * z).sum(1)
                        m1 = (c * x).sum(1) * np.exp(-1j * turn)
                        want.append((m0[:, None] * (1 - t) + m1[:, None] * t) * np.exp(1j * turn[:, None] * t))
                        at += k
        for a, b, one, wa, two, wb, d, e, turn, size, much in self.joints:
            w = math.sqrt(HOLDS * size * much / max(self._long(a, b), 1e-30))
            rows.append(np.full(6, at))
            cols.append(np.r_[one, two])
            by.append(w * np.r_[wa, -wb])
            want.append((w * (d * (1 - t) + e / self.grows * np.exp(-1j * turn) * t) * np.exp(1j * turn * t))[None])
            at += 1
        # one place stands, till all of it is put where it belongs
        rows.append([at])
        cols.append([0])
        by.append([1.0])
        want.append(np.zeros((1, len(t)), complex))
        A = sparse.coo_matrix((np.concatenate(by), (np.concatenate(rows), np.concatenate(cols))), (at + 1, self.count)).tocsc()
        N = (A.T @ A).tocsc() + sparse.identity(self.count, format="csc") * 1e-12
        x = splu(N).solve(np.asarray(A.T @ np.concatenate(want)).view(float).reshape(self.count, -1).copy()).copy().reshape(self.count, len(t), 2)
        last = (np.concatenate([s.ends[1] for _, s in self._strands()]) - self.middles[1]) / self.grows
        w = self._weights()
        go = [(w[:, None] * y).sum(0) / w.sum() for y in (first, last)]
        x += np.stack([(1 - s) * go[0] + s * go[1] for s in t])[None] - (w[:, None, None] * x).sum(0)[None] / w.sum()
        x[:, 0], x[:, -1] = first, last
        return x

    def _long(self, a: int, b: int) -> float:
        return min(float(np.ptp(np.concatenate([s.ends[0] for s in self.limbs[k].strands]), 0).max()) ** 2 for k in (a, b)) or 1.0

    def _strands(self):
        return ((x, s) for k in self._order() for x in (self.limbs[k],) for s in x.strands)

    def _order(self) -> list[int]:
        return sorted(range(len(self.limbs)), key=lambda k: self.limbs[k].strands[0].at)

    def _weights(self) -> np.ndarray:
        """How much each place counts for where all of it is: by how much there is, and more the less it moves by itself."""
        out = np.empty(self.count)
        for x, s in self._strands():
            p, n = s.ends[0], len(s.ends[0])
            d = np.linalg.norm(np.roll(p, -1, 0) - p, axis=1) + 1e-12
            much = max(abs(area(p)), s.wide * d.sum(), 1e-12) if s.closed else max(s.wide * d[:-1].sum(), 1e-12)
            out[s.at:s.at + n] = much * (d + np.roll(d, 1)) / (2 * d.sum()) * math.exp(-.5 * (x.turn / .5) ** 2) + 1e-15
        return out

    @staticmethod
    def _side_turns(s: Strand, sides: np.ndarray) -> np.ndarray:
        """How far each piece of an outline turns: as the triangle on it."""
        n = len(s.ends[0])
        got = np.full(n, np.nan)
        for i, j in ((0, 1), (1, 2), (2, 0)):
            a, b = s.faces[:, i], s.faces[:, j]
            on = (b - a) % n == 1
            got[a[on]] = s.turn[on]
            on = (a - b) % n == 1
            got[b[on]] = s.turn[on]
        know = np.flatnonzero(np.isfinite(got))
        if not len(know):
            return np.full(n, float(s.turn.mean()))
        return np.interp(np.arange(n), np.r_[know - n, know, know + n], np.tile(got[know], 3))

    # -- where other places go ---------------------------------------------------------------------------------------
    def along(self, k: int, places: np.ndarray, of: int) -> np.ndarray:
        """Where places of the drawing `of` are that go with limb `k`, at each of the shares: places x shares x 2. What lies beside it goes with its edge, and turns as that does."""
        places = np.asarray(places, float).reshape(-1, 2)
        t = np.array(self.shares)
        f, w, turn, off = self.on[k][of](places)
        on = self.on[k][of]
        base = (self.told[on.at[f]] * w[..., None, None]).sum(1)
        d = _z(places - (on.ends[of][f] * w[..., None]).sum(1)) / (self.grows if of else 1.0)
        beside = d[:, None] * np.exp(1j * turn[:, None] * (t - of))
        return base + _xy(beside)

    def carried(self, k: int, at, places: np.ndarray, of: int) -> tuple[np.ndarray, np.ndarray]:
        """The same of places that go along stiffly, held at the place `at`; and where that is."""
        turn = float(self.on[k][of](np.asarray(at, float)[None])[2][0])
        held = self.along(k, at, of)
        d = _z(np.asarray(places, float).reshape(-1, 2) - at) / (self.grows if of else 1.0)
        return held + _xy(d[:, None] * np.exp(1j * turn * (np.array(self.shares) - of))), held


def _limb(a: Part, b: Part, about: float, grows: float, slack: float, free: bool, near: Sequence[tuple], marks: Sequence[tuple]) -> Limb:
    """The two parts as one limb, turned about as far as `about` says (`free`: that is only a guess)."""
    alike = len(a.piece.line.verbs) == len(b.piece.line.verbs) and np.array_equal(a.piece.line.verbs, b.piece.line.verbs) if a.piece.line is not None and b.piece.line is not None else False
    one, two = _outlines(a), _outlines(b)
    if one[0][1] != two[0][1]:
        one, two = _outlines(a, True), _outlines(b, True)
    here = [m for m in (*near, *marks) if _in(one[0][0], m[0], .02) and _in(two[0][0], m[1], .02)] if one[0][1] else []
    strands, whole = [], None
    others = list(range(1, len(two)))
    for k, (p, closed) in enumerate(one):
        if k == 0:
            p, q, whole = _same_places(p, two[0][0], closed, about, slack, alike, here)
            middles = p.mean(0), q.mean(0)
        else:
            to = _z(middles[1]) + whole * (_z(p.mean(0)) - _z(middles[0]))
            fit = [(abs(_z(two[j][0].mean(0)) - to) / max(abs(whole) * _size(p), 1e-12) + abs(math.log(_size(two[j][0]) / max(_size(p) * abs(whole), 1e-12))), j)
                   for j in others if two[j][1] == closed]
            if alike and k < len(two) and two[k][1] == closed:
                fit = [(0.0, k)]
            if fit and min(fit)[0] < 1.5:
                j = min(fit)[1]
                others.remove(j) if j in others else None
                q = two[j][0]
                q = q[::-1] if closed and area(q) * area(p) * (1 if area(one[0][0]) * area(two[0][0]) > 0 else 1) < 0 else q
                p, q, _ = _same_places(p, q, closed, float(np.angle(whole)), slack, alike, [])
            else:  # only the one has it: it goes into its place
                q = _xy(to + 1e-3 * whole * (_z(p) - _z(p.mean(0))))
        strands.append(_strand(p, q, closed, whole if k == 0 else whole, a.wide))
    for j in others:
        q, closed = two[j]
        at = _z(middles[0]) + (_z(q.mean(0)) - _z(middles[1])) / whole
        strands.append(_strand(_xy(at + 1e-3 / whole * (_z(q) - _z(q.mean(0)))), q, closed, whole, a.wide))
    return Limb((a, b), strands, float(np.average(strands[0].turn)))


def _in(line, at, slack: float) -> bool:
    from .contour import _off

    return bool(_off(line, np.asarray(at, float)[None])[0] < slack * float(np.ptp(line, 0).max()))


def _size(q) -> float:
    return max(float(np.linalg.norm(np.ptp(q, 0))), 1e-12)


def _strand(p, q, closed: bool, first: complex, wide: float) -> Strand:
    faces = _mesh(p, closed)
    return Strand((p, q), closed, faces, _turns(p, q, faces, closed, first, 1.0), wide)


def _outlines(a: Part, round_: bool = False) -> list[tuple[np.ndarray, bool]]:
    """The lines of a part; `round_`: of one that is a stroke the line round that."""
    if not round_ or not a.wide:
        return a.lines
    from .stage import around

    out = []
    for p, closed in a.lines:
        out += [(r, True) for r in around(p, np.full(len(p), a.wide / 2), closed, a.piece.node, .02 * a.wide)]
    return sorted(out, key=lambda x: -abs(area(x[0])))


__all__ = ["Limb", "Moved", "nearest"]
