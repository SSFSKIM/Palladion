"""The outlines of two drawings walked along together: which place of the one goes with which of the other, and what only one of them has."""

from __future__ import annotations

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

    def smooth(self, wide: float) -> list[np.ndarray]:
        """The outlines of its large pieces without what is thinner than twice this."""
        from scipy import ndimage

        found = sorted((p for p in lines(ndimage.gaussian_filter(self.cover, wide, mode="constant")) if area(p) > 0), key=area, reverse=True)
        return [p for p in found if area(p) > .1 * area(found[0])]

    def around(self) -> tuple[list, np.ndarray]:
        """How much is there on discs of three sizes round each place, and its colours."""
        from scipy import ndimage

        if not hasattr(self, "_around"):
            much = [ndimage.gaussian_filter(self.cover, r * self.size, mode="constant", truncate=3) for r in (.035, .08, .16)]
            c = ndimage.gaussian_filter(self.rgba, (.02 * self.size, .02 * self.size, 0), truncate=3)
            self._around = much, c[..., :3] / np.maximum(c[..., 3:], .05)
        return self._around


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
        self.like = np.stack([at(f, p) for f in much], 1)
        inward = p + .03 * side.size * np.stack([-self.t[:, 1], self.t[:, 0]], 1)
        c = np.stack([at(colours[..., k], inward) for k in range(3)], 1)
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
    stretched = lambda x, y: STRETCHED * (x - y) ** 2 / (x + y + 1e-6)  # noqa: E731
    small = np.array([(k, l) for k in range(1, 6) for l in range(1, 6) if min(k, l) == 1 or (k, l) in ((2, 3), (3, 2))])
    beside = [np.arange(1, max(1, int(.4 / w.step)) + 1) for w in (a, b)]  # how far the one walks on while the other jumps
    ka = [np.nonzero(np.isfinite(p) & jumps)[0] for p in a.price]
    kb = [np.nonzero(np.isfinite(p) & jumps)[0] for p in b.price]
    most = max(1, *map(len, kb))
    lb = np.zeros((m, most), int)
    for j, q in enumerate(kb):
        lb[j, :len(q)] = q
    of = lambda x: np.take_along_axis(x, lb, 1)  # noqa: E731
    pb, cb, sb = np.where(lb > 0, of(b.price), np.inf), of(b.chord), of(b.cut) > 0

    def run(rows: int, start: int, first: int | None = None):
        """The costs after each step of the first walk; the second goes round and round, or once from `first` on."""
        round_ = first is None
        wide, first = (m, 0) if round_ else (2 * m + 1, first)
        cost, back = np.full((rows + 1, wide), np.inf), np.zeros((rows + 1, wide, 3), np.int16)
        cost[0, slice(None) if round_ else 0] = 0
        whole = (np.arange(wide) + first) % m

        def before(row, q):
            return cost[row, q % m] if round_ else np.where(q >= 0, cost[row, np.maximum(q, 0)], np.inf)

        for r in range(1, rows + 1):
            i = (start + r) % n
            at_ = np.nonzero(near[i][whole])[0]
            if not len(at_):
                continue
            j, on = whole[at_], np.arange(len(at_))
            here, costs, steps = e[i, j], [], []
            there = lambda k, q: e[(i - k) % n, (q + first) % m]  # noqa: E731
            go = small[small[:, 0] <= r]
            k, l = go[:, 0, None], go[:, 1, None]  # noqa: E741
            x, y = k * a.step, l * b.step
            v = before(r - k, at_ - l) + (here + there(k, at_ - l)) * (x + y) / 4 + stretched(x, y)
            x = v.argmin(0)
            costs.append(v[x, on])
            steps.append((go[x, 0], go[x, 1], 0))
            q = at_[:, None] - lb[j]
            k = ka[i][ka[i] <= r]
            if len(k):
                k2, c, p = (x[:, None, None] for x in (k, a.chord[i, k], a.price[i, k]))
                l, y = beside[1][:, None], beside[1][:, None] * b.step  # noqa: E741
                v = (before(r - k2, (at_ - l)[None]) + p + stretched(c, y) + (c + y) / 4 * (here + there(k2, (at_ - l)[None]))).reshape(-1, len(at_))
                x = v.argmin(0)
                costs.append(v[x, on])
                steps.append((k[x // len(l)], beside[1][x % len(l)], 1))
                y = cb[j][None]
                v = before(r - k2, q[None]) + p + pb[j][None] + stretched(c, y) + (c + y) / 4 * (here[None, :, None] + there(k2, q[None]))
                v = np.where((a.cut[i, k] > 0)[:, None, None] == sb[j][None], v, np.inf)  # a lock for a lock, and a gap for a gap
                v = np.moveaxis(v, 1, 0).reshape(len(at_), -1)
                x = v.argmin(1)
                costs.append(v[on, x])
                steps.append((k[x // most], lb[j, x % most], 3))
            k = beside[0][beside[0] <= r]
            k2, x = k[:, None, None], k[:, None, None] * a.step
            v = before(r - k2, q[None]) + pb[j] + stretched(cb[j], x) + (cb[j] + x) / 4 * (here[None, :, None] + there(k2, q[None]))
            v = np.moveaxis(v, 1, 0).reshape(len(at_), -1)
            x = v.argmin(1)
            costs.append(v[on, x])
            steps.append((k[x // most], lb[j, x % most], 2))
            costs = np.stack(costs)
            best = costs.argmin(0)
            cost[r, at_] = costs[best, on]
            for d in range(3):
                back[r, at_, d] = np.stack([np.broadcast_to(s[d], len(at_)) for s in steps])[best, on]
        return cost, back

    if through is None:
        cost, back = run(2 * n, 0)  # two times round finds where a good way goes through
        j = int(cost[-1].argmin())
        if not np.isfinite(cost[-1, j]):
            return None
        r, on = 2 * n, []
        while r > 0:
            k, l, jumps = back[r, j].tolist()  # noqa: E741
            if not jumps and n // 2 < r <= 3 * n // 2:
                on.append((e[r % n, j], r % n, j))
            r, j = r - k, (j - l) % m
        if not on:
            return None
        _, *through = min(on)
    start, first = through
    cost, back = run(n, start, first)
    if not np.isfinite(cost[n, m]):
        return None
    r, c, out = n, m, []
    while r > 0:
        k, l, jumps = back[r, c].tolist()  # noqa: E741
        out.append(Move((start + r) % n, (first + c) % m, jumps, k, l))
        r, c = r - k, c - l
    return float(cost[n, m]), out[::-1]


def along(p: np.ndarray, q: np.ndarray, band: int, turned: float = 60.0, keep: float = .15) -> np.ndarray:
    """Which place of the second open line goes with each of the first, from end to end, in order. Both have as many places, and the second is looked at
    `band` places before and after."""
    n, wide = len(p), 2 * band + 1

    def directions(x):
        y = np.vstack([np.repeat(x[:1], 3, 0), x, np.repeat(x[-1:], 3, 0)])
        return _unit(y[6:] - y[:-6])

    j = np.arange(n)[:, None] + np.arange(-band, band + 1)
    there, j = (j >= 0) & (j < n), np.clip(j, 0, n - 1)
    e = np.where(there, ((p[:, None] - q[j]) ** 2).sum(2) + turned * (1 - (directions(p)[:, None] * directions(q)[j]).sum(2)), np.inf)
    old, back = np.full(wide + 2, np.inf), np.zeros((n, wide), np.int8)  # with one more at each end
    old[1 + band] = e[0, band]
    for i in range(1, n):  # from one row to the next the same column is one place on
        three = np.stack([old[1:-1], old[2:] + keep, old[:-2] + keep])
        back[i] = best = three.argmin(0)
        old[1:-1] = three[best, np.arange(wide)] + e[i]
    x, out = band, np.empty(n, int)
    for i in range(n - 1, -1, -1):
        out[i] = min(max(i + x - band, 0), n - 1)
        x = min(max(x + (0, 1, -1)[back[i, x]], 0), wide - 1)
    return out
