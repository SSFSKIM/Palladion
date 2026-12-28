"""How the parts that two drawings both have go from the one to the other: each turns, and they stay where they are joined.

A pair of parts is a **limb**: the same places of its outline in both drawings, and a mesh of triangles between them. Of every triangle it is known how far it turns from the one drawing to the other,
which way round being told by its neighbours', and what is left is how it is stretched. On the way it has turned by the share of that, and is stretched by it; so an arm that bends at the elbow
bends there, and is as long and as thick all the way. (As-rigid-as-possible interpolation, Alexa and others 2000, here of many pieces that lie over one another.)

Limbs that touch in both drawings are **joined** at the place that moves least from one to the other of the two: that is the shoulder, the hip, the middle of a pupil on an eye. All limbs together are one sum of
squares, solved for some shares of the way (`Moved.told`); one curve through these is the way of each place."""

from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Callable, Sequence

import numpy as np

from palladion.morph.laid.outline import area

from .contour import SMALL, _needed, _Round, _together, _within
from .parts import Looks, Met, Part, even

#: Laid on each other no worse than this, two outlines go along each other as they lie; else they are walked along together by how they are bent, as a limb that has turned is.
STIFF, STEPS = .16, 128
#: The very same outline, moved and turned, lies on itself no worse than this.
ITSELF = .01
#: So much worse than the best another way to lay a part on its partner may be to be looked at too; and how much a joint that slips, a part that turns against another, and one that turns at all, count against that.
DOUBT, SLIPS, TWISTS, ALL = .3, 1.0, .6, .25
#: How much a joint counts against the parts it joins; how thick a line is for that, of its length; and how near the ends of the way it is told.
HOLDS, THIN = 1e3, .03
#: Two parts are held together all along where they touch if they slide against one another there by no more than so much of the whole.
SEWN = .012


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
def ways_of(a: np.ndarray, b: np.ndarray, closed: bool, alike: bool = False) -> list[tuple[complex, float, float]]:
    """The turns and growths by which the one lies on the other, the best first, a few that differ: how it is turned, how badly it lies, and how far along the other its beginning lies.
    Of lines that have ends it is which of these go together."""
    n = 256 if closed else 64
    p, q = even(a, closed, n), even(b, closed, n)
    p, q = p - p.mean(), q - q.mean()
    much, more = float((np.abs(p) ** 2).sum()), float((np.abs(q) ** 2).sum())
    c = np.fft.ifft(np.conj(np.fft.fft(p)) * np.fft.fft(q)) if closed else np.array([np.vdot(p, q), np.vdot(p, q[::-1])])
    off = np.sqrt(np.maximum(1 - (np.abs(c) / math.sqrt(max(much * more, 1e-30))) ** 2, 0))
    out = []
    if closed:
        for k in np.flatnonzero((off <= np.roll(off, 1)) & (off <= np.roll(off, -1)))[np.argsort(off[(off <= np.roll(off, 1)) & (off <= np.roll(off, -1))])]:
            if off[k] < off.min() + DOUBT and all(abs(np.angle(c[k] / z)) > .5 for z, *_ in out) and len(out) < 4:
                out.append((complex(c[k] / max(much, 1e-30)), float(off[k]), k / n))
        x = np.linalg.svd(np.stack([p.real, p.imag], 1), compute_uv=False)
        if out and x[0] > 1.8 * x[1] and all(abs(np.angle(z / out[0][0])) < 2.2 for z, *_ in out):  # a limb may be the other way up, however it is bent
            k = int((off + 9.0 * (np.abs(np.angle(-c / out[0][0])) > .9)).argmin())
            out.append((complex(c[k] / max(much, 1e-30)), float(off[k]), k / n))
        return out or [(complex(c[off.argmin()] / max(much, 1e-30)), float(off.min()), off.argmin() / n)]
    return sorted([(complex(c[k] / max(much, 1e-30)), float(off[k]) + .1 * (alike and k), float(k)) for k in (0, 1)], key=lambda x: x[1])


def _turned_to(a: np.ndarray, b: np.ndarray, closed: bool, angle: float) -> tuple[complex, float, float]:
    """How the one lies on the other when it is turned about so far: at a little cost, if it is as round as that."""
    n = 256
    p, q = even(a, closed, n), even(b, closed, n)
    p, q = p - p.mean(), q - q.mean()
    much, more = float((np.abs(p) ** 2).sum()), float((np.abs(q) ** 2).sum())
    c = np.fft.ifft(np.conj(np.fft.fft(p)) * np.fft.fft(q))
    off = np.sqrt(np.maximum(1 - (np.abs(c) / math.sqrt(max(much * more, 1e-30))) ** 2, 0))
    k = int((off + .35 * np.abs(np.angle(c * np.exp(-1j * angle))) / math.pi).argmin())
    return complex(c[k] / max(much, 1e-30)), float(off[k]), k / n


def _same_places(a: np.ndarray, b: np.ndarray, closed: bool, fit: tuple[complex, float, float], slack: float, alike: bool, marks: Sequence[tuple],
                 laid: np.ndarray | None = None) -> tuple[np.ndarray, np.ndarray, complex]:
    """Places of the two lines that go together, a row each, and how the one is turned and grown to lie on the other, about as `fit` says (`ways_of`). `alike`: whether they are told by as many
    places in the same way. `laid`: where the first one's places come to lie by what the line lies on, which says it better than one turn of all of it."""
    turn, off, begins = fit
    if alike and len(a) == len(b) and laid is None:  # the same line, bent by whoever drew it?
        q = b[::-1] if begins and not closed else b
        d, e = (np.abs(np.diff(_z(np.vstack([x, x[:1]]) if closed else x))) for x in (a, q))
        long = np.log((e + 1e-9 * e.sum()) / (d + 1e-9 * d.sum()) * d.sum() / max(e.sum(), 1e-30))
        z, w = _z(a) - _z(a).mean(), _z(q) - _z(q).mean()
        own = complex(np.vdot(z, w) / max(float((np.abs(z) ** 2).sum()), 1e-30))
        if np.average(np.abs(long), weights=d) < .12 and abs(np.angle(own / turn)) < .5 or not closed and not begins:
            return a, q, own if off > .05 and closed else turn
    if not closed:
        q = b[::-1] if begins else b
        u = [_along(x, False) for x in (a, q)]
        at = np.unique(np.round(np.concatenate(u), 6))
        return (*(_at(x, s, at) for x, s in zip((a, q), u)), turn)
    size = math.sqrt(max(abs(area(a)), 1e-30))
    if area(a) < 0:  # both the other way round
        a, b, laid = a[::-1], b[::-1], None if laid is None else laid[::-1]
        begins = _turned_to(a, b, True, float(np.angle(turn)))[2]
    # both told in the first one's place and size
    lay = lambda y: _xy((_z(y) - even(b, True, 256).mean()) / turn + even(a, True, 256).mean())  # noqa: E731
    marks = [(np.asarray(x) / size, lay(y) / size) for x, y in marks]
    one, two = _Round(a / size, SMALL), _Round(lay(b) / size, SMALL)
    if laid is not None:
        there = lay(laid) / size
        q = two(np.arange(256) / 256)
        far = np.abs(_z(there)[:, None] - _z(q)[None])  # how far on the second's beginning lies: as most of the places have it
        on = np.exp(2j * np.pi * (far.argmin(1) / 256 - one.s[:-1]))
        steps = _walked(lambda u: _at(np.vstack([there, there[:1]]), one.s, np.mod(u, 1)), two, float(np.angle(on.sum()) / (2 * np.pi)))
    elif off < STIFF:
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
        at.append(x[(x >= -.5) & (x < m - .5)])  # once round, from where hardly a place lies: the beginning of the line may lie at 0, a hair before, or a hair before m
    at = np.unique(np.round(np.concatenate(at), 3))
    if len(at) < 3:
        at = np.arange(0, m, m / 8)
    s, t = (np.interp(at, v, long[:, d]) for d in (0, 1))
    whole = lambda line, s: _at(np.vstack([line, line[:1]]), np.r_[_along(line, True), 1.0], np.mod(s, 1))  # noqa: E731
    return whole(a, s), whole(b, t), turn


def _along(line: np.ndarray, closed: bool) -> np.ndarray:
    d = np.abs(np.diff(_z(np.vstack([line, line[:1]]) if closed else line)))
    s = np.r_[0, np.cumsum(d)]
    s = s / max(s[-1], 1e-30)
    return s[:-1] if closed else s


def _at(line, s, u) -> np.ndarray:
    return np.stack([np.interp(u, s, line[:, c]) for c in (0, 1)], 1)


def _walked(a: Callable, b: Callable, begins: float, n: int = 96, wide: int = 10) -> np.ndarray:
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
        over = np.zeros(len(f))
    else:
        f, over = (g * _z(q[faces])).sum(1), np.abs((np.conj(g) * _z(q[faces])).sum(1))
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
    # a face that keeps its form says how far it turns; one that doesn't, in the crook of an elbow, turns as those round it
    size, most = np.abs(f), abs(first)
    good = (size > .55 * most) & (size < 1.8 * most) & (over < .45 * size)
    good &= much > .02 * much.max()
    if not good.any():
        good = much >= much.max()
    angle = np.angle(np.where(size < 1e-30, 1, f))
    cost = lambda x: np.where(good[x], 1.0, 4.0)  # noqa: E731
    way = sparse.coo_matrix((np.r_[cost(j), cost(i)], (np.r_[i, j], np.r_[j, i])), (n, n)).tocsr()
    way = way.maximum(way.T)
    out, done = angle.copy(), np.zeros(n, bool)
    for start in np.argsort(-(much * good)):
        if done[start]:
            continue
        far, before = csgraph.dijkstra(way, True, start, return_predecessors=True)
        by = np.full(n, start)  # the last before each that says something
        for x in np.argsort(far):
            if not np.isfinite(far[x]) or x == start:
                continue
            k = before[x]
            by[x] = k if good[k] else by[k]
            out[x] = nearest(angle[x], out[by[x]])
        done |= np.isfinite(far)
    if not good.all():
        m = len(i)
        w = 1.0 / np.sqrt(np.minimum(much[i], much[j]) / much.max() + 1e-6)
        w = 1.0 / w
        L = sparse.coo_matrix((np.r_[w, w, -w, -w], (np.r_[i, j, i, j], np.r_[i, j, j, i])), (n, n)).tocsr() if m else sparse.csr_matrix((n, n))
        hold = np.where(good, 1e4, 1e-6)
        from scipy.sparse.linalg import spsolve

        out = np.asarray(spsolve((L + sparse.diags(hold)).tocsc(), hold * out)).reshape(-1)
    middle = float(np.average(out, weights=much * good + 1e-12)) if much.sum() else 0.0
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
        p = _z(self.ends[self.of])[self.faces]
        a, b, c = p.T
        y = _z(x)
        cross = lambda u, v: u.real * v.imag - u.imag * v.real  # noqa: E731
        twice = cross(b - a, c - a)
        n = len(x)
        best, face, by = np.full(n, np.inf), np.zeros(n, int), np.zeros((n, 3))
        for at in range(0, n, 1024):
            q = y[at:at + 1024, None]
            i, rows = np.arange(len(q)), np.arange(at, min(n, at + 1024))
            with np.errstate(all="ignore"):
                v, r = cross(q - a, c - a) / twice, cross(b - a, q - a) / twice
                full = (v >= 0) & (r >= 0) & (v + r <= 1) & (np.abs(twice) > 0)
            k = full.argmax(1)
            full = full[i, k]
            face[rows[full]], best[rows[full]] = k[full], 0.0
            v, r = v[i, k][full], r[i, k][full]
            by[rows[full]] = np.stack([1 - v - r, v, r], 1)
            q, rows = q[~full], rows[~full]
            if not len(rows):
                continue
            i = np.arange(len(q))
            for e, (s, t) in enumerate(((a, b), (b, c), (c, a))):
                d = t - s
                u = np.clip(np.real((q - s) * np.conj(d)) / np.maximum(np.abs(d) ** 2, 1e-30), 0, 1)
                off = np.abs(q - s - u * d)
                k = off.argmin(1)
                new = off[i, k] < best[rows]
                w = np.zeros((len(q), 3))
                w[:, e], w[:, (e + 1) % 3] = 1 - u[i, k], u[i, k]
                m = rows[new]
                face[m], best[m], by[m] = k[new], off[i, k][new], w[new]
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
        self.joints: list = []
        #: How much of the smaller of two limbs lies on or beside the other in each of the drawings, and how much of the one
        #: lies on the other, before it, in that in which it is less.
        self.touch, on = [], []
        for look, k in zip(self.looks, np.array(got.pairs).T):
            flat = look.masks.reshape(len(look.parts), -1)[k].astype(np.float32)
            much = np.maximum(flat.sum(1), 1)
            self.touch.append(look.touch[np.ix_(k, k)] / np.minimum(much[:, None], much[None]))
            on.append(flat @ flat.T / much[:, None] * (k[:, None] > k[None]))
        self.on_other = np.minimum(*on)
        marks = list(marks)
        its = [_Pair(first.parts[i], second.parts[j]) for i, j in got.pairs]
        near = [self._joined(k) for k in range(n)]
        made: list[dict] = [{} for _ in its]

        def take(k: int, w: int) -> None:
            if w not in made[k]:
                limb = its[k].limb(w, slack, [*near[k], *marks])
                self.limbs[k] = limb
                self._place(k)
                made[k][w] = limb, self.on[k]
            self.limbs[k], self.on[k] = made[k][w]

        taken = []
        for k, z in enumerate(got.turns):
            taken.append(min(range(len(its[k].ways)), key=lambda w: abs(np.angle(its[k].ways[w][0] / z))))
            take(k, taken[k])
        cost = self._settled(its, taken, take)
        order = self._tree()
        for k, by in order:
            if by is None:
                continue
            here = self._where(k, by)
            there = self._turn_at(by, here)
            # what is painted on another turns with it, if it is as round as that
            if its[k].closed and self._lies_on(k, by) > .5 and abs(nearest(self._turn_at(k, here), there) - there) > .3:
                fit = _turned_to(*its[k].lines, True, there)
                was = taken[k]
                its[k].ways.append(fit)
                taken[k] = len(its[k].ways) - 1 if cost(k, len(its[k].ways) - 1) < cost(k, was) else was
                take(k, taken[k])
            if its[k].closed and self._lies_on(k, by) > .3 and (laid := self._laid(its[k], k, by)) is not None:
                self.limbs[k] = its[k].limb(taken[k], slack, near[k], laid)
                self._place(k)
            # the way round that is nearest to what it is joined to, and not far round by itself
            own = self._turn_at(k, here)
            more = min((2 * math.pi * x for x in range(-3, 4)), key=lambda x: abs(own + x - there) + .4 * abs(own + x))
            for s in self.limbs[k].strands:
                s.turn = s.turn + more
            self.limbs[k].turn += more
            self._place(k)
        count = 0
        for limb in self.limbs:
            for s in limb.strands:
                s.at = count
                count += len(s.ends[0])
        for k in range(n):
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

    def _laid(self, pair: "_Pair", k: int, by: int) -> np.ndarray | None:
        """Where the places of a limb's outline come to lie if they go as the limb that it lies on; None where that isn't as near to its partner as the limb itself has it."""
        from scipy.spatial import cKDTree

        a, b = pair.lines
        on = self.on[by][0]
        f, w, turn, _ = on(a)
        first, second = ((e[f] * w[..., None]).sum(1) for e in on.ends)
        to = second + self.grows * _xy(_z(a - first) * np.exp(1j * turn))
        tree = cKDTree(_xy(even(b, True, 512)))
        size = math.sqrt(max(abs(area(b)), 1e-30))
        off = tree.query(to)[0]
        return to if off.mean() < .12 * size and off.mean() < .7 * self.slides(k, by) * self.grows else None

    def slides(self, k: int, by: int) -> float:
        """How far, on the mean, the outline of a limb comes to lie from where another has its places go."""
        p, q = self.limbs[k].strands[0].ends
        f, w, turn, _ = self.on[by][0](p)
        first, second = ((e[f] * w[..., None]).sum(1) for e in self.on[by][0].ends)
        return float(np.abs(_z(second - q) + self.grows * _z(p - first) * np.exp(1j * turn)).mean()) / self.grows

    def _settled(self, its: list, taken: list, take) -> Callable[[int, int], float]:
        """Of the ways in which a part lies on its partner, a leg either end up, takes those by which what touches it stays where it is. Gives what it costs that one lies in one way."""
        n = len(its)
        beside = [[m for m in range(n) if m != k and self._touch(k, m, 0) > 0 and self._touch(k, m, 1) > 0] for k in range(n)]
        doubt = sorted((k for k in range(n) if len(its[k].ways) > 1 and beside[k]), key=lambda k: -its[k].parts[0].much)
        known: dict = {}

        def slips(k: int, m: int) -> float:
            key = (k, taken[k], m, taken[m]) if k > m else (m, taken[m], k, taken[k])
            if key not in known:
                a, b = max(k, m), min(k, m)
                at, _, two, *_, off = self._slid(a, b)
                size = self._size(a, b)
                on = max(self._lies_on(a, b), self._lies_on(b, a))
                own = self._turn_at(a, self._where(a, b)) - two[2][at]
                known[key] = SLIPS * min(1.0, off / (.5 * size + .02 * self.looks[0].size)) + TWISTS * (1 + on ** 2) * abs(math.remainder(own, 2 * math.pi)) / math.pi
            return known[key]

        much = [x.parts[0].much for x in its]

        def with_(k: int, way: int) -> tuple[float, dict]:
            """What it costs that `k` lies so, those much smaller than it that touch it then lying as is best for that; and how they do."""
            taken[k], hang = way, {}
            take(k, way)
            cost, sums = [0.0, 0.0], [1e-9, 1e-9]
            for m in beside[k]:
                v = min(self._touch(k, m, 0), self._touch(k, m, 1), 1.0) ** .5 * much[m] ** .3
                small = much[m] < .3 * much[k] and self._lies_on(m, k) > .3
                sums[small] += v
                if len(its[m].ways) < 2 or not small:
                    cost[small] += v * slips(k, m)
                    continue
                was, best = taken[m], None
                for x in range(len(its[m].ways)):
                    taken[m] = x
                    take(m, x)
                    c = its[m].ways[x][1] + slips(k, m) - .02 * (x == was)
                    if best is None or c < best[0]:
                        best = c, x
                taken[m] = was
                take(m, was)
                hang[m] = best[1]
                cost[1] += v * best[0]
            z, off, _ = its[k].ways[way]
            return off + ALL * abs(np.angle(z)) / math.pi + cost[0] / sums[0] + .5 * cost[1] / sums[1], hang

        for _ in range(3):
            changed = False
            for k in doubt:
                was = taken[k]
                got = [with_(k, way) for way in range(len(its[k].ways))]
                costs = [c for c, _ in got]
                best = int(np.argmin(costs)) if min(costs) < costs[was] - .02 else was
                taken[k] = best
                take(k, best)
                if best != was:
                    changed = True
                    for m, x in got[best][1].items():
                        taken[m] = x
                        take(m, x)
            if not changed:
                break
        return lambda k, way: with_(k, way)[0]

    def _place(self, k: int) -> None:
        self.on[k] = _Places(self.limbs[k], 0), _Places(self.limbs[k], 1)

    def _touch(self, a: int, b: int, of: int) -> float:
        return float(self.touch[of][a, b])

    def _lies_on(self, a: int, b: int) -> float:
        return float(self.on_other[a, b])

    def _where(self, a: int, b: int) -> np.ndarray:
        """Where in the first drawing two limbs touch."""
        i, j = self.pairs[a][0], self.pairs[b][0]
        look = self.looks[0]
        return look.at[i, j] if look.touch[i, j] > 0 else look.parts[i].middle

    def _turn_at(self, k: int, at) -> float:
        return float(self.on[k][0](np.asarray(at)[None])[2][0])

    def _joined(self, k: int) -> list[tuple]:
        """Where a limb ends at others in both drawings: the same places of it. What it lies over by much of it says nothing of that."""
        out = []
        for m in range(len(self.pairs)):
            if m == k or not (self._touch(k, m, 0) > 0 and self._touch(k, m, 1) > 0):
                continue
            its = []
            for look, i, j in zip(self.looks, self.pairs[k], self.pairs[m]):
                own = look.masks[i]
                if look.touch[i, j] > .7 * own.sum() or 4 * look.masks[j].sum() < .06 * own.sum():
                    break
                its.append((look.at[i, j], self._spread(look, i, j)))
            else:
                if max(w for _, w in its) < .35:  # what lies along its side says little of where on it that is
                    out.append((its[0][0], its[1][0]))
        return out

    @staticmethod
    def _spread(look: Looks, i: int, j: int) -> float:
        """How far the place at which two parts touch reaches, of the length of the first."""
        from scipy import ndimage

        own = look.masks[i]
        y, x = np.nonzero(own)
        a, b, c, d = max(0, y.min() - 4), y.max() + 5, max(0, x.min() - 4), x.max() + 5
        both = own[a:b, c:d] & ndimage.binary_dilation(look.masks[j][a:b, c:d], iterations=3)
        long = lambda m: (lambda v: float(np.linalg.norm(np.ptp(v, 0))) + 1)(np.argwhere(m)) if m.any() else 0.0  # noqa: E731
        return long(both) / long(own)

    def _slid(self, a: int, b: int) -> tuple:
        """The place at which two limbs that touch move least against one another: which of some places it is, where these lie on the two, how far apart in either
        drawing, how much each slips, and that one."""
        look, i = self.looks[0], (self.pairs[a][0], self.pairs[b][0])
        places = [look.at[i]] if look.touch[i] > 0 else [look.parts[i[0]].middle]
        if look.touch[i] > 0:
            y, x = np.nonzero(look.masks[i[0]] & look.masks[i[1]])
            if len(x):
                few = np.linspace(0, len(x) - 1, min(len(x), 16)).astype(int)
                places += list(look.low + (np.stack([x, y], 1)[few] + .5) * look.cell)
            else:  # they only touch
                ends = np.concatenate([s.ends[0] for s in self.limbs[a].strands])
                *_, off = self.on[b][0](ends)
                places += [x for x, d in zip(ends, off) if d < off.min() + 2 * look.cell][:16]
        x = np.array(places)
        one, two = self.on[a][0](x), self.on[b][0](x)
        first, second = ([(self.on[k][of].ends[of][f] * w[..., None]).sum(1) for (f, w, _, _), k in ((one, a), (two, b))] for of in (0, 1))
        d, e = _z(first[0] - first[1]), _z(second[0] - second[1])
        slid = np.abs(e - self.grows * np.exp(1j * two[2]) * d)
        k = int((slid / self.grows + .15 * np.linalg.norm(x - x[0], axis=1) + np.abs(d)).argmin())
        return k, one, two, d, e, slid / self.grows, float(slid[k] / self.grows)

    def _size(self, a: int, b: int) -> float:
        return math.sqrt(min(self.looks[0].parts[self.pairs[a][0]].much, self.looks[0].parts[self.pairs[b][0]].much))

    def _tree(self) -> list[tuple[int, int | None]]:
        """The limbs in such an order that each hangs on one before it, and on which."""
        n = len(self.pairs)
        a = [x.parts for x in self.looks]
        middle = np.array([a[0][i].middle for i, _ in self.pairs]).reshape(-1, 2)
        much = np.array([a[0][i].much + a[1][j].much / self.grows ** 2 for i, j in self.pairs])
        by = np.zeros((n, n))
        for k in range(n):
            for m in range(k):
                t = [self._touch(k, m, of) for of in (0, 1)]
                if min(t) > 0:
                    apart = self._slid(k, m)[-1] / (self._size(k, m) + .05 * self.looks[0].size)
                    w = (.2 + sum(min(x, 1.0) for x in t)) / (1 + 25 * apart ** 2)
                else:
                    w = 1e-3 / (1 + np.linalg.norm(middle[k] - middle[m]) / self.looks[0].size)
                by[k, m], by[m, k] = (w * (1 + .5 * math.sqrt(much[x] / much.max())) if min(t) > 0 else w for x in (m, k))
        seen = np.array([a[0][i].seen + a[1][j].seen / self.grows ** 2 for i, j in self.pairs])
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
        k, one, two, d, e, slid, off = self._slid(a, b)
        size = self._size(a, b)
        if not needed and off > .06 * size + .004 * self.looks[0].size:
            return
        its = [(k, 1.0 if needed else .2)]
        # and at all places along which they touch that stay together: the shade on an arm, two sides of one edge
        far = np.abs(d)
        most = SEWN * self.looks[0].size
        more = [m for m in np.flatnonzero((slid < 2 * most) & (far < 2 * self.looks[0].cell)) if m != k]
        its += [(m, .5 / len(more) * math.exp(-(slid[m] / most) ** 2)) for m in more]
        for m, much in its:
            self.joints.append((a, b, self.on[a][0].at[one[0][m]], one[1][m], self.on[b][0].at[two[0][m]], two[1][m], d[m], e[m], float(two[2][m]), size * size, much))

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


class _Pair:
    """Two parts that are one, and the `ways` in which the one's outline lies on the other's."""

    def __init__(self, a: Part, b: Part):
        self.parts = a, b
        one, two = a.piece.line, b.piece.line
        self.alike = one is not None and two is not None and np.array_equal(one.verbs, two.verbs)
        self.outlines = _outlines(a), _outlines(b)
        if self.outlines[0][0][1] != self.outlines[1][0][1]:
            self.outlines = _outlines(a, True), _outlines(b, True)
        (p, self.closed), (q, _) = (x[0] for x in self.outlines)
        self.turned = self.closed and area(p) * area(q) < 0
        self.lines = p, q[::-1] if self.turned else q
        self.ways = self._own() or ways_of(*self.lines, self.closed, self.alike)

    def _own(self) -> list | None:
        """The one way of a part that is the very same, moved, turned and sized by whoever drew it, told by the same places."""
        p, q = map(_z, self.lines)
        if not self.alike or self.turned or len(p) != len(q):
            return None
        p, q = p - p.mean(), q - q.mean()
        much, more = float((np.abs(p) ** 2).sum()), float((np.abs(q) ** 2).sum())
        turn = complex(np.vdot(p, q)) / max(much, 1e-30)
        off = math.sqrt(max(0.0, 1 - abs(turn) ** 2 * much / max(more, 1e-30)))
        return [(turn, off, 0.0)] if off < ITSELF else None

    def limb(self, way: int, slack: float, marks: Sequence[tuple], laid: np.ndarray | None = None) -> Limb:
        (a, b), (one, two) = self.parts, self.outlines
        here = [m for m in marks if self.closed and _in(one[0][0], m[0], .02) and _in(two[0][0], m[1], .02)]
        strands, alike = [], self.alike and not self.turned
        p, q, whole = _same_places(*self.lines, self.closed, self.ways[way], slack, alike, here, laid)
        middles = p.mean(0), q.mean(0)
        strands.append(_strand(p, q, self.closed, whole, a.wide))
        others = list(range(1, len(two)))
        for k, (p, closed) in enumerate(one[1:], 1):
            to = _z(middles[1]) + whole * (_z(p.mean(0)) - _z(middles[0]))
            fit = [(abs(_z(two[j][0].mean(0)) - to) / max(abs(whole) * _size(p), 1e-12) + abs(math.log(_size(two[j][0]) / max(_size(p) * abs(whole), 1e-12))), j)
                   for j in others if two[j][1] == closed]
            if alike and k in others and two[k][1] == closed:
                fit = [(0.0, k)]
            if fit and min(fit)[0] < 1.5:
                j = min(fit)[1]
                others.remove(j)
                q = two[j][0]
                q = q[::-1] if closed and area(q) * area(p) < 0 else q
                way_ = _turned_to(p, q, True, float(np.angle(whole))) if closed else min(ways_of(p, q, False, alike), key=lambda x: x[1] + .3 * abs(np.angle(x[0] / whole)))
                p, q, _ = _same_places(p, q, closed, way_, slack, alike, [])
            else:  # only the one has it: it goes into its place
                q = _xy(to + 1e-3 * whole * (_z(p) - _z(p.mean(0))))
            strands.append(_strand(p, q, closed, whole, a.wide))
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


__all__ = ["Limb", "Moved"]
