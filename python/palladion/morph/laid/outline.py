"""The outlines of two drawings walked along together: which place of the one goes with which of the other, and what only one of them has."""

from __future__ import annotations

import functools
from typing import NamedTuple

import numpy as np

#: How long a step of a walk along an outline is, how many steps there are at the most, and how much of the outline a jump may leave out, against the drawing's size.
STEP, STEPS, LEAVES = .04, 480, 2.0
#: What a pair of places costs, by how far apart they are, how unlike their directions, how unlike the bends round them and their colours; and the most.
APART, TURNED, BENT, COLOURED, MOST = 6.0, 1.2, 14.0, .6, 3.6
#: What it costs to stretch the one against the other; to jump, by itself, by how much is left out, and by how wide its root is against that.
STRETCHED, JUMPS, LEFT_OUT, ROOT = 1.5, .12, 4.0, 1.1
#: How much dearer it is to leave out a gap, which opens in the other drawing's paint, than a part that stands out, which goes behind.
GAP = 2.5
#: Where a first try has bent the drawing out of shape: from which stretch on and to which, what it costs to walk on there, and how much less to jump.
BAD, WALKS, LESS = (1.25, 1.8), 1.5, .65


def at(field: np.ndarray, places: np.ndarray, order: int = 1) -> np.ndarray:
    """A field's values at places told in its squares, the middle of the first at 0, 0."""
    from scipy import ndimage

    return ndimage.map_coordinates(field, places.T[::-1], order=order, mode="nearest")


def lines(field: np.ndarray, level: float = .5) -> list[np.ndarray]:
    """The closed lines along which a field has this value, what is more at their left."""
    a = np.pad(field, 1).astype(float) - level
    h, w = a.shape
    s = a > 0
    corners = s[:-1, :-1] * 1 + s[:-1, 1:] * 2 + s[1:, 1:] * 4 + s[1:, :-1] * 8  # low left, low right, high right, high left
    rows, columns = np.nonzero((corners > 0) & (corners < 15))
    if not len(rows):
        return []
    kind = corners[rows, columns]
    full = (a[:-1, :-1] + a[:-1, 1:] + a[1:, 1:] + a[1:, :-1])[rows, columns] > 0
    # A side's number: a level one by the place at its left, an upright one by that at its foot, after the level ones. Sides: 0 low, 1 right, 2 high, 3 left.
    number = (rows * w + columns, h * w + rows * w + columns + 1, (rows + 1) * w + columns, h * w + rows * w + columns)
    come, go = [], []
    for k, ways in {1: [(0, 3)], 2: [(1, 0)], 3: [(1, 3)], 4: [(2, 1)], 6: [(2, 0)], 7: [(2, 3)], 8: [(3, 2)], 9: [(0, 2)], 11: [(1, 2)], 12: [(3, 1)], 13: [(0, 1)],
                    14: [(3, 0)], (5, True): [(0, 1), (2, 3)], (5, False): [(0, 3), (2, 1)], (10, True): [(3, 0), (1, 2)], (10, False): [(1, 0), (3, 2)]}.items():
        on = kind == k if isinstance(k, int) else (kind == k[0]) & (full == k[1])
        for x, y in ways:
            come.append(number[x][on])
            go.append(number[y][on])
    come, go = np.concatenate(come), np.concatenate(go)
    sides, index = np.unique(np.r_[come, go], return_inverse=True)
    after = np.empty(len(sides), int)
    after[index[:len(come)]] = index[len(come):]
    upright = sides >= h * w
    r, c = np.divmod(sides - upright * h * w, w)
    r2, c2 = r + upright, c + ~upright
    u = a[r, c] / (a[r, c] - a[r2, c2])
    p = np.stack([c + u * (c2 - c), r + u * (r2 - r)], 1) - 1
    out, seen, after = [], bytearray(len(sides)), after.tolist()
    for i in range(len(sides)):
        if not seen[i]:
            line = []
            while not seen[i]:
                seen[i] = 1
                line.append(i)
                i = after[i]
            out.append(p[line])
    return out


def area(p: np.ndarray) -> float:
    x, y = p.T
    return .5 * float(x @ np.roll(y, -1) - y @ np.roll(x, -1))


def inside(line: np.ndarray, n: int, fine: int = 4) -> np.ndarray:
    """How much of each of n x n squares lies in a closed line."""
    out = np.zeros((n, n))
    lo, hi = np.clip(np.floor(line.min(0) + .5).astype(int), 0, n), np.clip(np.ceil(line.max(0) + .5).astype(int), 0, n)
    if (hi <= lo).any():
        return out
    a = (line + .5 - lo) * fine - .5
    b, (w, h) = np.roll(a, -1, 0), (hi - lo) * fine
    rows = np.arange(h)
    k, e = np.nonzero((a[:, 1] > rows[:, None]) != (b[:, 1] > rows[:, None]))
    x = a[e, 0] + (rows[k] - a[e, 1]) * (b[e, 0] - a[e, 0]) / (b[e, 1] - a[e, 1])
    turns = np.zeros((h, w + 1), np.int32)
    np.add.at(turns, (k, np.clip(np.ceil(x).astype(int), 0, w)), 1)
    out[lo[1]:hi[1], lo[0]:hi[0]] = (np.cumsum(turns, 1)[:, :-1] % 2).reshape(h // fine, fine, w // fine, fine).mean((1, 3))
    return out


class Side:
    """One of the two drawings on n x n squares, told by its colours, premultiplied, and how much is there. Lengths are in squares."""

    def __init__(self, rgba: np.ndarray):
        from scipy import ndimage

        a = rgba[..., 3]
        there = a[a > .02]
        self.cover = np.clip(a / (np.quantile(there, .9) if len(there) else 1.0), 0, 1)  # a drawing that is half clear all over has its outline too
        self.rgba = rgba * (self.cover / np.maximum(a, 1e-6))[..., None]
        found = lines(ndimage.gaussian_filter(self.cover, .5))
        whole = sum(map(area, found))
        self.lines = sorted((p for p in found if abs(area(p)) > 4e-4 * whole), key=lambda p: -abs(area(p)))
        self.size = float(np.sqrt(max(whole, 0)))
        self._few, self._near, self._around = {}, {}, None

    def smooth(self, wide: float) -> list[np.ndarray]:
        """The outlines of its large pieces without what is thinner than twice this."""
        found = sorted((p for p in lines(smoothed(self.cover, wide)) if area(p) > 0), key=area, reverse=True)
        return [p for p in found if area(p) > .1 * area(found[0])]

    def fewer(self, k: int) -> np.ndarray:
        """Its colours and how much is there, each by itself, on squares k times as large."""
        if k not in self._few:
            self._few[k] = np.ascontiguousarray(np.moveaxis(self.rgba, 2, 0)) if k == 1 else halved(self.fewer(k // 2))
        return self._few[k]

    def seen(self, places: np.ndarray, k: int, which: slice = slice(None)) -> np.ndarray:
        """Its colours and how much is there, or some of these, at these places, a row for each: on squares k times as large."""
        from scipy import ndimage

        few = self.fewer(k)
        if k not in self._near:
            self._near[k] = np.pad(ndimage.maximum_filter(few[3] > 0, 3), 1)
        q = (places + .5) / k - .5
        x, y = np.clip((q + 1.5).astype(int), 0, few.shape[1] + 1).T
        on = np.nonzero(self._near[k][y, x])[0]  # nothing is anywhere else
        out, q = np.zeros((len(few[which]), len(q))), q[on].T[::-1]
        for to, c in zip(out, few[which]):
            to[on] = ndimage.map_coordinates(c, q, order=1, mode="nearest")
        return out

    def around(self) -> tuple:
        """How much is there on discs of three sizes round each place, and its colours: each as a function of places."""
        if self._around is None:
            much = [_spread(self, slice(3, 4), r * self.size) for r in (.035, .08, .16)]
            self._around = [lambda p, f=f: f(p)[0] for f in much], _spread(self, slice(4), .02 * self.size)
        return self._around


def halved(field: np.ndarray) -> np.ndarray:
    """The means over each 2 x 2 squares, of the last two directions."""
    x = field[..., ::2] + field[..., 1::2]
    return (x[..., ::2, :] + x[..., 1::2, :]) / 4


@functools.lru_cache(16)
def _bell(n: int, wide: float, reach: float = 4.0) -> np.ndarray:
    """What each of n places counts at each of them where a line is smoothed over so many, `reach` times as far to each side and no farther."""
    d = np.abs(np.subtract.outer(np.arange(n), np.arange(n)))
    far = int(reach * wide + .5)
    return np.where(d <= far, np.exp(-.5 * (d / wide) ** 2), 0) / np.exp(-.5 * (np.arange(-far, far + 1) / wide) ** 2).sum()


def smoothed(field: np.ndarray, wide: float, reach: float = 4.0) -> np.ndarray:
    """A field smoothed over so many squares, with nothing round it. As a product, which for a wide one is far quicker than walking along each row."""
    rows, columns = (np.nonzero(field.any(d))[0] for d in (1, 0))
    if not len(rows):
        return np.zeros(field.shape)
    r, c = slice(rows[0], rows[-1] + 1), slice(columns[0], columns[-1] + 1)
    up, aside = (_bell(n, wide, reach) for n in field.shape)
    return up[:, r] @ field[r, c].astype(float) @ aside[c]


def _spread(side: Side, which: slice, wide: float):
    """These of a drawing's colours smoothed over so many squares, as a function of places. On larger squares, for as much as nothing is lost by it."""
    k = next(k for k in (8, 4, 2, 1) if wide >= 2.5 * k or k == 1)
    smooth = [smoothed(c, np.sqrt(max(wide ** 2 - (k * k - 1) / 12, 0)) / k, 3) for c in side.fewer(k)[which]]
    return lambda p: [at(c, (p + .5) / k - .5) for c in smooth]


class Walk:
    """A closed outline in even steps, and what each place of it is like. `size`: what lengths are measured by."""

    def __init__(self, side: Side, line: np.ndarray, size: float, count: int | None = None):
        steps = np.linalg.norm(np.roll(line, -1, 0) - line, axis=1)
        s = np.r_[0, np.cumsum(steps)]
        self.line, self.size, self._s = line, size, s
        self.bad = 0.0
        self.n = n = count or int(min(max(24, round(s[-1] / size / STEP)), STEPS))
        self.step = s[-1] / size / n
        self.p = p = self.stretch(np.arange(n) * s[-1] / n)
        self.t = _directions(p)
        much, colours = side.around()
        self.like = np.stack([f(p) for f in much], 1)
        inward = p + .03 * side.size * np.stack([-self.t[:, 1], self.t[:, 0]], 1)
        c = np.stack(colours(inward), 1)
        c = c[:, :3] / np.maximum(c[:, 3:], .05)
        self.colour = c - c.mean(0)
        # what a jump that ends at i and began k steps before leaves out: how wide it is, how much it cuts off (less than 0 for a gap), and whether it can be made
        k = np.arange(min(n // 2, int(LEAVES / self.step)) + 1)
        a, b = p[(np.arange(n)[:, None] - k) % n], p[:, None]
        self.chord = np.linalg.norm(b - a, axis=2) / size
        cross = np.r_[0, np.cumsum(np.tile(p[:, 0] * np.roll(p[:, 1], -1) - p[:, 1] * np.roll(p[:, 0], -1), 2))]
        i = np.arange(n)[:, None] + n
        self.cut = .5 * (cross[i] - cross[i - k] + b[..., 0] * a[..., 1] - b[..., 1] * a[..., 0]) / size ** 2
        u = np.linspace(.12, .88, 9)[:, None, None, None]
        on = at(side.cover, (a * (1 - u) + b * u).reshape(-1, 2)).reshape(9, *self.cut.shape)
        can = np.where(self.cut > 0, on.min(0) > .45, on.max(0) < .55) & (k * self.step > 1.35 * self.chord)
        out = np.abs(self.cut)
        self.price = np.where(can, (JUMPS + LEFT_OUT * out + ROOT * self.chord ** 2 / np.maximum(np.sqrt(out), 1e-3)) * np.where(self.cut > 0, 1, GAP), np.inf)

    def stretch(self, s: np.ndarray) -> np.ndarray:
        """The places so far along it."""
        q = np.vstack([self.line, self.line[:1]])
        return np.stack([np.interp(s, self._s, q[:, d], period=self._s[-1]) for d in (0, 1)], 1)

    def fine(self, i: int, steps: int, fine: float) -> np.ndarray:
        """The places from step i on for so many steps, no farther apart than this."""
        one = self._s[-1] / self.n
        return self.stretch(np.linspace((i % self.n) * one, (i % self.n + steps) * one, max(2, int(np.ceil(steps * one / fine)) + 1)))

    def moved(self, places: np.ndarray, stretched: np.ndarray | None = None) -> Walk:
        """The same, lying there. `stretched`: by how much the drawing is out of shape at each place then."""
        out = object.__new__(Walk)
        out.__dict__.update(self.__dict__, p=places, t=_directions(places))
        if stretched is not None:
            from scipy import ndimage

            much = ndimage.gaussian_filter1d(np.minimum(stretched, 3), .06 / self.step, mode="wrap")
            out.bad = np.clip((much - BAD[0]) / (BAD[1] - BAD[0]), 0, 1)
            sums = np.r_[0, np.cumsum(np.tile(out.bad, 2))]
            i, k = np.arange(self.n)[:, None] + self.n, np.arange(self.price.shape[1])
            out.price = self.price * (1 - LESS * (sums[i] - sums[i - k]) / np.maximum(k, 1))
        return out


def _directions(p: np.ndarray) -> np.ndarray:
    t = np.roll(p, -1, 0) - np.roll(p, 1, 0)
    wide = np.roll(p, -3, 0) - np.roll(p, 3, 0)
    return .4 * _unit(t) + .6 * _unit(wide)


def _unit(t: np.ndarray) -> np.ndarray:
    return t / np.maximum(np.linalg.norm(t, axis=1), 1e-9)[:, None]


class Move(NamedTuple):
    """One step of two walks that go together: to place `i` of the first and `j` of the second, over `k` and `l` steps of each. `jumps`: bit 1 the first
    jumps from where it was to `i`, bit 2 the second."""

    i: int
    j: int
    jumps: int
    k: int
    l: int  # noqa: E741


def together(a: Walk, b: Walk, far: float | None = None, through: tuple[int, int] | None = None, jumps: bool = True) -> tuple[float, list[Move]] | None:
    """Two closed walks along together at the least cost, only where they are nearer than `far`; None where there is no such way. `through`: two places known to
    go together. Without `jumps` every place of each goes with one of the other."""
    n, m = a.n, b.n
    off = ((a.p[:, None] - b.p[None]) ** 2).sum(2) / a.size ** 2
    e = (APART * off + TURNED * (1 - a.t @ b.t.T) + BENT * ((a.like[:, None] - b.like[None]) ** 2).sum(2)
         + COLOURED * np.minimum(((a.colour[:, None] - b.colour[None]) ** 2).sum(2) * 4, 1))
    e = np.minimum(e, MOST) + WALKS * np.maximum(np.reshape(a.bad, (-1, 1)), np.reshape(b.bad, (1, -1)))
    near = np.ones((n, m), bool) if far is None else off < far * far
    if through is None:
        steps = _Steps(a, b, e, near, jumps, 0)
        cost = steps.costs(2 * n)  # two times round finds where a good way goes through
        c = int(cost.argmin())
        if not np.isfinite(cost[c]):
            return None
        on = [(e[r % n, j], r % n, j) for r, j, k, l, jumped in steps.back(c) if not jumped and n // 2 < r <= 3 * n // 2]
        if not on:
            return None
        _, *through = min(on)
    start, first = through
    steps = _Steps(a, b, np.roll(e, (-start, -first), (0, 1)), np.roll(near, (-start, -first), (0, 1)), jumps, start, first)
    cost = steps.costs(n)
    if not np.isfinite(cost[m]):
        return None
    return float(cost[m]), [Move((start + r) % n, (first + c) % m, jumped, k, l) for r, c, k, l, jumped in steps.back(m)][::-1]


#: The steps two walks may take together without a jump.
_SMALL = np.array([(k, l) for k in range(1, 6) for l in range(1, 6) if min(k, l) == 1 or (k, l) in ((2, 3), (3, 2))])


def _stretching(x, y):
    return STRETCHED * (x - y) ** 2 / (x + y + 1e-6)


class _Steps:
    """What two walks together cost up to each step of the first (a row) and of the second (a column). The second goes round and round, or once from its place
    `first` on; `e`, what each pair of places costs, and `near`, whether it may be, begin where the walks begin.

    A row is made from those before it. A jump is looked at only where it could be less than what is found already, by the least that lies before it."""

    def __init__(self, a: Walk, b: Walk, e: np.ndarray, near: np.ndarray, jumps: bool, start: int, first: int | None = None):
        n, m = e.shape
        self.a, self.b, self.start, self.first, self.round = a, b, start, first or 0, first is None
        self.rows, self.wide = n, m if self.round else m + 1
        self.beside = [np.arange(1, max(1, int(.4 / w.step)) + 1) for w in (a, b)]  # how far the one walks on while the other jumps
        i, k = np.nonzero(np.isfinite(a.price) & jumps)
        cuts = np.searchsorted(i, np.arange(n + 1))
        self.ka = [k[x:y] for x, y in zip(cuts, cuts[1:])]
        columns = (np.arange(self.wide) + self.first) % m
        i, self.jl = np.nonzero(np.isfinite(b.price[columns]) & jumps)  # every jump of the second: to which column, over how many, and what it is like
        j, self.jc, self.of = columns[i], i, np.searchsorted(i, np.arange(self.wide + 1))
        self.jprice, self.jchord, self.jpart = b.price[j, self.jl], b.chord[j, self.jl], b.cut[j, self.jl] > 0
        # with so many rows and columns before the first that no step reaches past them
        self.over = max([5, *self.beside[0], *(int(k[-1]) for k in self.ka if len(k))])
        self.left = max([5, *self.beside[1], self.jl.max(initial=0)])
        self.e = e[np.ix_(np.arange(-self.over, n + 1) % n, np.arange(-self.left, self.wide) % m)]
        self.near = near[np.ix_(np.arange(n + 1) % n, np.arange(self.wide) % m)]
        k, l = _SMALL.T  # noqa: E741
        x, y = k * a.step, l * b.step
        self.x, self.y = (x + y) / 4, _stretching(x, y)

    def costs(self, rows: int) -> np.ndarray:
        """What it costs up to each column of the last row."""
        a, b, over, left, wide = self.a, self.b, self.over, self.left, self.wide
        W = left + wide
        cost, least = np.full((over + rows + 1, W), np.inf), np.full((over + rows + 1, wide), np.inf)
        self.cost = cost
        cost[over, slice(None) if self.round else left] = 0
        around = np.arange(-left, 0) % wide  # a short walk is gone round more than once by the longest step
        here, flat, E = np.arange(wide), cost.reshape(-1), self.e.reshape(-1)
        small = left + here - (_SMALL @ (W, 1))[:, None]
        walk0, walk1 = self.beside
        x0, y1 = walk0 * a.step, walk1 * b.step
        beside = np.lib.stride_tricks.sliding_window_view(cost, len(walk1), 1)[:, left - len(walk1):][:, :wide]  # the columns before each
        beside[over].min(1, out=least[over])
        jto, js = self.jc, left + self.jc - self.jl  # to and from where the second jumps
        for r in range(1, rows + 1):
            row = (r - 1) % self.rows + 1  # of what a pair costs
            on = self.near[row]
            at_ = np.nonzero(on)[0]
            if not len(at_):
                continue
            lo, hi, up, ue = int(at_[0]), int(at_[-1]) + 1, (over + r) * W, (over + row) * W
            e = self.e[over + row, left:]
            q = small[:, lo:hi]
            v = (E.take(q + ue) + e[lo:hi]) * self.x[:, None] + self.y[:, None]
            v += flat.take(q + up)
            best = np.full(wide, np.inf)
            v.min(0, out=best[lo:hi])
            best[~on] = -np.inf  # nothing is less
            i = (self.start + r) % a.n
            k = self.ka[i]
            if len(k):
                p, c = a.price[i, k], a.chord[i, k]
                s, t = np.nonzero(least[over + r - k] + p[:, None] < best)
                if len(s):
                    z = (left + t - k[s] * W)[:, None] - walk1
                    d = c[s][:, None]
                    v = flat.take(z + up) + p[s][:, None] + _stretching(d, y1) + (d + y1) / 4 * (e[t][:, None] + E.take(z + ue))
                    np.minimum.at(best, t, v.min(1))
            if self.of[hi] > self.of[lo]:
                js_, jto_ = js[self.of[lo]:self.of[hi]], jto[self.of[lo]:self.of[hi]]
                price, to = self.jprice[self.of[lo]:self.of[hi]], best[jto_]
                s = np.nonzero(cost[over + r - len(walk0):over + r].min(0)[js_] + price < to)[0]
                if len(s):
                    z, t = js_[s][:, None] - walk0 * W, jto_[s]
                    d = self.jchord[self.of[lo]:self.of[hi]][s][:, None]
                    v = flat.take(z + up) + price[s][:, None] + _stretching(d, x0) + (d + x0) / 4 * (e[t][:, None] + E.take(z + ue))
                    np.minimum.at(best, t, v.min(1))
                if len(k):
                    part, before = a.cut[i, k] > 0, cost[over + r - k] + p[:, None]
                    both = np.stack([before[~part].min(0, initial=np.inf), before[part].min(0, initial=np.inf)])  # a lock for a lock, and a gap for a gap
                    is_ = self.jpart[self.of[lo]:self.of[hi]]
                    s = np.nonzero(both[is_ * 1, js_] + price < best[jto_])[0]
                    if len(s):
                        z, t = js_[s][:, None] - k * W, jto_[s]
                        d = self.jchord[self.of[lo]:self.of[hi]][s][:, None]
                        v = flat.take(z + up) + p + price[s][:, None] + _stretching(c, d) + (c + d) / 4 * (e[t][:, None] + E.take(z + ue))
                        np.minimum.at(best, t, np.where(is_[s][:, None] == part, v, np.inf).min(1))
            best[~on] = np.inf
            cost[over + r, left:] = best
            if self.round:
                cost[over + r, :left] = best[around]
            beside[over + r].min(1, out=least[over + r])
        return cost[-1, left:]

    def back(self, c: int):
        """The steps that led to this column of the last row, the last one first: row, column, over how many of each, and which of them jumped."""
        a, b, over, left = self.a, self.b, self.over, self.left
        r = len(self.cost) - 1 - over
        while r > 0:
            row, i = (r - 1) % self.rows + 1, (self.start + r) % a.n
            k, l = _SMALL.T  # noqa: E741
            v = (self.cost[over + r - k, left + c - l] + self.y + self.x * (self.e[over + row, left + c] + self.e[over + row - k, left + c - l]))
            x = int(v.argmin())
            if v[x] <= self.cost[over + r, left + c] + 1e-9:  # no jump was less, as nearly everywhere
                k, l = _SMALL[x].tolist()  # noqa: E741
                yield r, c, k, l, 0
                r, c = r - k, (c - l) % self.wide if self.round else c - l
                continue
            ka, on = self.ka[i], slice(self.of[c], self.of[c + 1])
            lb, gaps = self.jl[on], a.cut[i, ka][:, None] > 0
            pa, ca, pb, cb = a.price[i, ka][:, None], a.chord[i, ka][:, None], self.jprice[on], self.jchord[on]
            found = []
            for k, l, x, y, price, jumped in ((ka[:, None], self.beside[1], ca, self.beside[1] * b.step, pa, 1),
                                              (ka[:, None], lb, ca, cb, pa + np.where(gaps == self.jpart[on], pb, np.inf), 3),
                                              (self.beside[0][:, None], lb, self.beside[0][:, None] * a.step, cb, pb, 2)):  # noqa: E741
                v = (self.cost[over + r - k, left + c - l] + price + _stretching(x, y)
                     + (x + y) / 4 * (self.e[over + row, left + c] + self.e[over + row - k, left + c - l]))
                if v.size:
                    x = int(v.argmin())
                    found.append((float(v.flat[x]), int(np.broadcast_to(k, v.shape).flat[x]), int(np.broadcast_to(l, v.shape).flat[x]), jumped))
            _, k, l, jumped = min(found, key=lambda f: f[0])  # noqa: E741
            yield r, c, k, l, jumped
            r, c = r - k, (c - l) % self.wide if self.round else c - l


def along(p: np.ndarray, q: np.ndarray, band: int, turned: float = 60.0, keep: float = .15) -> np.ndarray:
    """Which place of the second open line goes with each of the first, from end to end, in order. Both have as many places, and the second is looked at
    `band` places before and after."""
    n, wide = len(p), 2 * band + 1

    def directions(x):
        y = np.vstack([np.repeat(x[:1], 3, 0), x, np.repeat(x[-1:], 3, 0)])
        return _unit(y[6:] - y[:-6])

    # what a pair costs, |p - q|^2 + turned (1 - t . u): for each place of the first those of the second within the band, a few rows at a time
    one = np.column_stack([-2 * p, -turned * directions(p), (p ** 2).sum(1) + turned])
    two = np.zeros((n + 2 * band, 6))
    two[:, 5] = np.inf
    two[band:band + n] = np.column_stack([q, directions(q), np.ones(n), (q ** 2).sum(1)])
    e = np.empty((n, wide))
    for i in range(0, n, 128):
        x, y = one[i:i + 128], two[i:i + 128 + 2 * band]
        whole = x @ y[:, :5].T + y[:, 5]
        e[i:i + 128] = np.lib.stride_tricks.as_strided(whole, (len(x), wide), (whole.strides[0] + whole.strides[1], whole.strides[1]))
    cost = np.full((n, wide + 2), np.inf)  # with one more at each end
    cost[0, 1 + band] = e[0, band]
    for old, new, more in zip(cost, cost[1:, 1:-1], e[1:], strict=False):  # from one row to the next the same column is one place on
        np.minimum(old[2:], old[:-2], out=new)
        new += keep
        np.minimum(new, old[1:-1], out=new)
        new += more
    x, out = band, np.empty(n, int)
    for i in range(n - 1, -1, -1):
        out[i] = min(max(i + x - band, 0), n - 1)
        if i:
            low, here, high = cost[i - 1, x:x + 3].tolist()
            x += 0 if here <= min(low, high) + keep else 1 if high <= low else -1
            x = min(max(x, 0), wide - 1)
    return out
