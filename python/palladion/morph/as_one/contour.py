"""One closed curve on its way between the outlines of two drawings that aren't of one thing.

An in-between artist keeps the silhouette simple while a thing is on its way: what is small of the first outline goes first, what is small of the second comes last,
and in the middle there is one clean curve. So of each drawing it is told apart

- its **silhouette**, without the gaps it has: one closed line round each of its pieces;
- the **gaps**: holes, and slits that reach in from outside. A gap closes on its own place, along itself, from its far ends to where it is widest or to its mouth;
- how its silhouette **melts** (`_melted`): a line that goes inward as fast as it is bent. A limb goes back into the body from its tip, as wide as it is and round at its end; a notch
  fills from its ground; corners go first, and what is large is the last to change. That is how an animator lets a thing go, and backward how he lets one come.

The two silhouettes, melted, are walked along together (`_together`), each place of the one going with one of the other in order and without a jump. Then a place of the line is, at the
share `r` of the way,

    what is left of the one, bent into what is left of the other + (1 - r) (the first less what is left of it) + r (the second less what is left of it)

where the first has melted before the middle, and the second takes its form after it. What is left of the one bends into what is left of the other as each stretch of the line turns and grows
from the one direction and length to the other (`_turning`), told at a few shares: so it is nowhere bent more sharply than the two are. All of it is one sum for every place, and nothing
can open or appear. Between two drawings of **one thing** nothing melts: the drawn line itself turns and grows so, and a limb swings and doesn't shrink on its way.

**What lies inside goes along** by mean value coordinates of the line, which say each place as a mean of the line's: at both ends that is where it was drawn, and in between it is within the
line as it is within its own."""

from __future__ import annotations

import math
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion.ir import schema_fb as fb
from palladion.morph.laid.outline import area, lines

#: Squares each way on which the drawings are looked at.
SQUARES = 512
#: Gaps as narrow as this, of the drawing's size, are none in its silhouette; and what of the line is smaller than this is small.
GAPS, SMALL = .05, .028
#: A slit is a gap where it is so many times deeper than its mouth is wide; else the line follows it.
DEEP = .8
#: A piece smaller than this share of all is left where it is.
DUST = 4e-4
#: The places at which it is told how far a gap has closed.
TOLD = (0.0, .25, .5, .75, 1.0)
#: How far a line of area 1 melts at the most, as a time of the flow, and the shares of the way there at which it is told: the time goes with their square.
MELTS, LEVELS = .015, tuple(np.arange(9) / 8)
#: But no further than till the two are as like as this, a wing becomes a wing: by how unlike the ways are that they go along together, 0 to 2, and how far apart, in sizes. So much of `MELTS` is
#: tried first.
LIKE, LESS = .42, (.08, .2)
#: The shares of the way at which it is told how what is left of the two goes over into one another.
BENT = (0.0, .25, .5, .75, 1.0)


class Gap(NamedTuple):
    """A gap in its own drawing's coordinates: the line round all of it, a little under what is painted beside it, and the places of a line that closes, at each of `TOLD`. `hole`: its edge, of
    one that lies within the drawing with nothing in it. `within`: the lines round what stands in it, which it closes on."""

    whole: list
    closing: np.ndarray
    hole: np.ndarray | None = None
    within: list = []


def most(look: np.ndarray) -> float:
    """How much is there where a drawing is, 0 where nothing is."""
    a = look[..., 3]
    there = a[a > min(.02, .5 * float(a.max()))]
    return float(np.quantile(there, .9)) if len(there) else 0.0


class Silhouette:
    """A drawing as this looks at it. `middle`, `size`: what its coordinates are told by, here and in `Way`. `slits`: whether what reaches in from outside is a gap; else only a hole is."""

    def __init__(self, drawing, middle, size: float, slits: bool = True):
        from scipy import ndimage

        self.middle, self.size = np.asarray(middle, float), size
        x0, y0, x1, y1 = drawing.box
        self.cell = max(x1 - x0, y1 - y0) / (SQUARES - 24)
        self.low = np.array([(x0 + x1) / 2, (y0 + y1) / 2]) - SQUARES / 2 * self.cell
        self.look = drawing(self.low, self.cell, (SQUARES, SQUARES))
        self.most = most(self.look)
        a = np.clip(self.look[..., 3] / self.most, 0, 1)
        k = GAPS / 2 * (SQUARES - 24)
        big = np.pad(a, 40)
        near = ndimage.distance_transform_edt(big < .5) <= k
        shut = np.maximum(np.clip(ndimage.distance_transform_edt(near) - k + .5, 0, 1), big)[40:-40, 40:-40] if slits else a
        full = _filled(shut > .5)
        gaps, count = ndimage.label(full & (a <= .5))
        out = ~full
        keep = []
        for i, box in enumerate(ndimage.find_objects(gaps), 1):
            box = tuple(slice(max(0, s.start - 4), s.stop + 4) for s in box)
            g = gaps[box] == i
            if g.sum() < 24:
                continue
            mouth = ndimage.binary_dilation(g, np.ones((3, 3))) & out[box]
            if mouth.any():
                deep = float(ndimage.distance_transform_edt(~mouth)[g].max())
                wide = mouth.sum() / max(1, ndimage.label(mouth, np.ones((3, 3)))[1])
                if deep < DEEP * wide or deep < 5:
                    continue
            keep.append((box, g, mouth))
            shut[box] = np.where(ndimage.binary_dilation(g, iterations=2) & full[box], np.maximum(shut[box], full[box]), shut[box])
        kept = np.zeros_like(full)
        for box, g, _ in keep:
            kept[box] |= ndimage.binary_dilation(g, iterations=2)
        field = np.where(kept, np.maximum(shut, full * 1.0), a)
        field = np.where(ndimage.binary_erosion(_filled(field > .5), iterations=2), 1.0, field)
        found = [p for p in lines(field) if area(p) > 0]
        whole = sum(map(area, found))
        #: The closed lines round its pieces, the largest first.
        self.outer = [self._out(p) for p in sorted(found, key=area, reverse=True) if area(p) > max(DUST * whole, 12)]
        #: What stands in a gap, which its paint doesn't come from.
        self._stand = np.zeros_like(full)
        self.gaps = [gap for its in keep for gap in self._gap(*its, field, a)]

    def colours(self, places: np.ndarray) -> np.ndarray:
        """What is painted round places told by the middle and the size."""
        from scipy import ndimage

        few = [ndimage.gaussian_filter(self.look[::4, ::4, k], 1.2) for k in range(4)]
        at = ((places / self.size + self.middle - self.low) / self.cell / 4 - .125).T[::-1]
        got = np.stack([ndimage.map_coordinates(c, at, order=1) for c in few], 1)
        return got[:, :3] / np.maximum(got[:, 3:], .05)

    def _out(self, p: np.ndarray) -> np.ndarray:
        return self.low + (p + .5) * self.cell

    def _onto(self, at, room, stand, a, whole) -> list[Gap]:
        """How a gap closes in which something stands: the edge round it moves in until it meets that. It goes the way of a potential that is 0 on the edge and 1 on what stands there, whose
        lines never cross; at each moment it is where that is so much."""
        from scipy import ndimage
        from scipy.sparse import coo_matrix
        from scipy.sparse.linalg import spsolve

        k = max(1, int(math.ceil(math.sqrt(room.sum() / 12000))))  # on larger squares
        h, w = (-(-n // k) + 2 for n in room.shape)
        big = [np.pad(x, ((0, (h - 2) * k - x.shape[0]), (0, (w - 2) * k - x.shape[1]))).reshape(h - 2, k, w - 2, k).mean((1, 3)) for x in (room.astype(float), stand.astype(float))]
        free, on = (np.pad(x, 1) for x in (big[0] > .5, big[1] >= .5))
        free &= ~on
        number = np.full((h, w), -1)
        ys, xs = np.nonzero(free)
        number[ys, xs] = np.arange(len(ys))
        i, j, right = [np.arange(len(ys))], [np.arange(len(ys))], np.zeros(len(ys))
        v = [np.full(len(ys), 4.0)]
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0)):
            y, x = ys + dy, xs + dx
            m = number[y, x]
            right += on[y, x]
            i.append(np.nonzero(m >= 0)[0])
            j.append(m[m >= 0])
            v.append(np.full(len(j[-1]), -1.0))
        i, j, v = map(np.concatenate, (i, j, v))
        field = on.astype(float)
        field[ys, xs] = spsolve(coo_matrix((v, (i, j)), (len(ys), len(ys))).tocsr(), right)
        slopes = np.gradient(ndimage.gaussian_filter(field, .7))[::-1]
        to = lambda p: ((p + .5) / k + .5).T[::-1]  # noqa: E731

        def ways(p, sign):
            """Where each goes along the slope, told at some heights."""
            q = p.copy()
            levels = np.linspace(0, 1, 33)
            out = np.full((len(levels), len(p), 2), np.nan)
            last = np.where(sign > 0, np.zeros(len(p)), 1.0)
            out[0 if sign > 0 else -1] = p
            for _ in range(int(3 * max(room.shape) / (.35 * k))):
                d = np.stack([ndimage.map_coordinates(c, to(q), order=1) for c in slopes], 1)
                d /= np.maximum(np.linalg.norm(d, axis=1), 1e-9)[:, None]
                there = q + sign * .35 * k * d
                now = np.clip(ndimage.map_coordinates(field, to(there), order=1), 0, 1)
                now = np.maximum(now, last) if sign > 0 else np.minimum(now, last)
                low, up = np.minimum(last, now), np.maximum(last, now)
                for n_, level in enumerate(levels):
                    m = (low < level) & (level <= up) if sign > 0 else (low <= level) & (level < up)
                    if m.any():
                        u = ((level - last) / np.where(now == last, 1, now - last))[m, None]
                        out[n_, m] = q[m] * (1 - u) + there[m] * u
                moved = (now != last) | (now < .02) & (sign > 0) | (now > .98) & (sign < 0)
                q = np.where(moved[:, None], there, q)
                last = now
                if (last > .995).all() if sign > 0 else (last < .005).all():
                    break
            rows = np.arange(len(levels))
            for m in range(len(p)):  # what isn't reached is as the nearest that is
                for c in (0, 1):
                    ok = np.isfinite(out[:, m, c])
                    out[:, m, c] = np.interp(rows, rows[ok], out[ok, m, c])
            return out

        rim = lambda x: [p[_needed(p, .2, 5)] for p in lines(x) if len(p) > 6]  # noqa: E731
        gap = np.where(room | stand, np.where(stand, 1.0, 1 - a), 0)
        edge = max(rim(gap), key=lambda p: abs(area(p)))
        filled = _filled(stand & (a > .5))
        isles = [p for p in rim(np.where(ndimage.binary_erosion(filled, iterations=2), 1.0, np.where(stand, a, 0))) if area(p) > 0]
        if not isles:
            return []
        first, second = ways(edge, 1), ways(np.concatenate(isles), -1)
        # the ones that come from what stands there begin where they meet the edge: in their order along it
        s = np.r_[0, np.cumsum(np.linalg.norm(np.roll(edge, -1, 0) - edge, axis=1))]
        d, n = np.roll(edge, -1, 0) - edge, len(edge)
        x = second[0]
        u = np.clip(((x[:, None] - edge[None]) * d[None]).sum(2) / np.maximum((d ** 2).sum(1), 1e-12), 0, 1)
        near = np.linalg.norm(edge[None] + u[..., None] * d[None] - x[:, None], axis=2)
        m = near.argmin(1)
        r = np.arange(len(x))
        good = near[r, m] < 3 * k
        second[0] = edge[m] + u[r, m][:, None] * d[m]
        along = s[m] + u[r, m] * np.linalg.norm(d[m], axis=1)
        every = np.concatenate([first, second[:, good]], 1)[:, np.argsort(np.r_[s[:n], along[good]], kind="stable")]
        told = every[np.rint(np.array(TOLD) * (len(every) - 1)).astype(int)]
        # each to its place on what it closes on, a little within the edge
        of, last = np.empty(told.shape[1], int), np.empty(told.shape[1:])
        best = np.full(len(of), np.inf)
        for i, p in enumerate(isles):
            d = np.roll(p, -1, 0) - p
            x = told[-1][:, None] - p[None]
            u = np.clip((x * d[None]).sum(2) / np.maximum((d ** 2).sum(1), 1e-12), 0, 1)
            off = np.linalg.norm(x - u[..., None] * d[None], axis=2)
            m = off.argmin(1)
            r = np.arange(len(m))
            mine = off[r, m] < best
            best[mine], of[mine] = off[r, m][mine], i
            on = p[m] + u[r, m][:, None] * d[m] + .8 * np.stack([-d[m, 1], d[m, 0]], 1) / np.maximum(np.linalg.norm(d[m], axis=1), 1e-9)[:, None]
            last[mine] = on[mine]
        runs = np.split(np.arange(len(of)), np.flatnonzero(np.diff(of)) + 1)
        keep = np.concatenate([x for x in runs if len(x) > 2])
        told, of, last = told[:, keep], of[keep], last[keep]
        told = told + (np.array(TOLD) ** 4)[:, None, None] * (last - told[-1])
        # Where it parts round two of them, it lies on itself from the one to the other.
        jumps = [i for i in range(len(of)) if of[i] != of[i - 1]]  # from i - 1 to i
        turn = jumps[0] if jumps else 0
        told, of, jumps = np.roll(told, -turn, 1), np.roll(of, -turn), [j - turn for j in jumps]
        for i in range(1, len(TOLD) - 1):
            told[i] = np.concatenate([ndimage.gaussian_filter1d(x, 1.0, axis=0, mode="nearest" if jumps else "wrap") for x in np.split(told[i], jumps[1:])])
        for i in jumps:
            back = [j for j in jumps if j > i and of[j] == of[i - 1] and of[j - 1] == of[i]]
            if not back:
                continue
            j = min(back, key=lambda j: np.linalg.norm(told[-1, j] - told[-1, i - 1]) + np.linalg.norm(told[-1, j - 1] - told[-1, i]))
            for x, y in ((i - 1, j), (i, j - 1)):
                off = np.linalg.norm(told[:, x] - told[:, y], axis=1) < 4 * k
                on = np.logical_or.accumulate(off)
                told[on, x] = told[on, y] = (told[on, x] + told[on, y]) / 2
        return [Gap(whole, self._out(told + at), None, [self._out(p + at) for p in isles])]

    def _gap(self, box, g, mouth, field, a) -> list[Gap]:
        """How a gap closes: each place of its edge runs down its own way through the gap, all of them to one place."""
        from scipy import ndimage
        from scipy.sparse import coo_matrix
        from scipy.sparse.csgraph import dijkstra

        at = np.array([box[1].start, box[0].start])
        field, a = field[box], a[box]
        whole = lines(np.minimum(ndimage.maximum_filter(np.where(g, 1 - a, 0), 3), field))
        room = g.copy()
        if mouth.any():  # it closes to its widest mouth, and past the silhouette's line there
            its, n = ndimage.label(mouth, np.ones((3, 3)))
            widest = its == 1 + int(np.argmax(ndimage.sum_labels(mouth, its, range(1, n + 1))))
            room |= ndimage.binary_dilation(mouth, iterations=2) & (field < .5) | mouth
            y, x = np.nonzero(widest)
            r = np.argmin((y - y.mean()) ** 2 + (x - x.mean()) ** 2)
            root = y[r], x[r]
        deep = ndimage.distance_transform_edt(np.pad(room, 1))[1:-1, 1:-1]
        if not mouth.any():
            root = np.unravel_index(np.argmax(deep), deep.shape)

        def ways(room):
            """How far each square is from the root through the gap, and the next one on the way there."""
            number = np.full(room.shape, -1)
            ys, xs = np.nonzero(room)
            number[ys, xs] = np.arange(len(ys))
            i, j, w = [], [], []
            for dy, dx in ((0, 1), (1, 0), (1, 1), (1, -1), (1, 2), (2, 1), (1, -2), (2, -1)):
                y, x = ys + dy, xs + dx
                ok = (y < room.shape[0]) & (x < room.shape[1]) & (x >= 0)
                ok[ok] = number[y[ok], x[ok]] >= 0
                i.append(np.nonzero(ok)[0])
                j.append(number[y[ok], x[ok]])
                w.append(math.hypot(dy, dx) * (1 + 1.5 / deep[ys[ok], xs[ok]]))
            i, j, w = map(np.concatenate, (i, j, w))
            far, before = dijkstra(coo_matrix((w, (i, j)), (len(ys), len(ys))), directed=False, indices=number[root], return_predecessors=True)
            return number, ys, xs, far, before

        whole = [self._out(p + at) for p in whole if abs(area(p)) > 2]
        islands, n = ndimage.label(np.pad(~room, 1, constant_values=True))
        islands = islands[1:-1, 1:-1]
        outside = islands[0, 0] or 1
        isles = [i for i in range(1, n + 1) if i != outside]
        small = [i for i in isles if (islands == i).sum() < 6]
        room |= np.isin(islands, small)
        if len(isles) > len(small):
            stand = (islands > 0) & (islands != outside) & ~np.isin(islands, small)
            self._stand[tuple(slice(k, k + d) for k, d in zip(at[::-1], stand.shape))] |= stand & (a > .02)
            return self._onto(at, room, stand, a, whole)
        number, ys, xs, far, before = ways(room)
        room[ys[~np.isfinite(far)], xs[~np.isfinite(far)]] = False
        edge = np.where(room, np.where(g, 1 - a, 1.0), 0)
        edge = np.maximum(edge, np.where(ndimage.binary_dilation(room) & (a > .02) & ~room, 1 - a, 0))
        rings = [p for p in lines(edge) if len(p) > 6]
        if not rings:
            return []
        ring = max(rings, key=lambda p: abs(area(p)))
        ring = ring[_needed(ring, .2, 6)]
        # each place's way, told at even shares of its length, and smoothed along the ring
        inside = ndimage.distance_transform_edt(~room | (number < 0), return_distances=False, return_indices=True)
        q = np.clip(np.rint(ring).astype(int), 0, np.array(room.shape)[::-1] - 1)
        start = number[tuple(inside[:, q[:, 1], q[:, 0]])]
        told = np.empty((len(TOLD), len(ring), 2))
        for k, s in enumerate(start):
            way = []
            while s >= 0:
                way.append(s)
                s = before[s]
            way = np.vstack([ring[k], np.stack([xs[way], ys[way]], 1).astype(float)])
            if len(way) > 9:
                way = np.vstack([way[:1], ndimage.gaussian_filter1d(way, 2.0, axis=0, mode="nearest")[1:-1], way[-1:]])
            d = np.r_[0, np.cumsum(np.linalg.norm(np.diff(way, axis=0), axis=1))]
            told[:, k] = np.stack([np.interp(np.array(TOLD) * d[-1], d, way[:, c]) for c in (0, 1)], 1)
        for i in range(1, len(TOLD) - 1):
            told[i] = ndimage.gaussian_filter1d(told[i], 2.0, axis=0, mode="wrap")
        hole = None
        if not mouth.any():
            hole = max(lines(np.where(ndimage.binary_dilation(g, iterations=2), 1 - a, 0)), key=lambda p: abs(area(p)))
            hole = self._out(hole + at)
        return [Gap(whole, self._out(told + at), hole)]


def _filled(on: np.ndarray) -> np.ndarray:
    """It with its holes."""
    from scipy import ndimage

    off, _ = ndimage.label(~np.pad(on, 1))
    return (off != off[0, 0])[1:-1, 1:-1]


def _needed(p: np.ndarray, slack: float, longest: float) -> np.ndarray:
    """Which of a closed line's places don't lie on the line between others, and so many more that none are farther apart than `longest`."""
    n = len(p)
    if n < 4:
        return np.ones(n, bool)
    keep = np.zeros(n + 1, bool)
    far = int(np.argmax(((p - p[0]) ** 2).sum(1)))
    keep[[0, far, n]] = True
    q, todo = np.vstack([p, p[:1]]), [(0, far), (far, n)]
    while todo:
        a, b = todo.pop()
        if b - a < 2:
            continue
        d = q[b] - q[a]
        long = math.hypot(*d)
        x = q[a + 1:b] - q[a]
        off = np.abs(x[:, 0] * d[1] - x[:, 1] * d[0]) / long if long > 1e-9 else np.linalg.norm(x, axis=1)
        k = int(off.argmax())
        if off[k] <= slack:
            if long <= longest:
                continue
            k = (b - a) // 2 - 1
        k += a + 1
        keep[k] = True
        todo += [(a, k), (k, b)]
    return keep[:n]


class _Round:
    """A closed line told by how far along it one is, 0 to 1 and round again; and the same line smoothed, or melted, by so much of `MELTS` (`melts`)."""

    N = 2048

    def __init__(self, line: np.ndarray, wide: float, colour: Callable | None = None, melts: float = 0.0):
        from scipy import ndimage

        self.line, self.colour, self.melted = line, colour, None
        s = np.r_[0, np.cumsum(np.linalg.norm(np.roll(line, -1, 0) - line, axis=1))]
        self.long = s[-1]
        self.s = s / s[-1]
        even = self(np.arange(self.N) / self.N)
        k = min(wide / self.long, .06) * self.N
        once = ndimage.gaussian_filter1d(even, k, axis=0, mode="wrap")
        self._large = 2 * once - ndimage.gaussian_filter1d(once, k, axis=0, mode="wrap")  # it does not shrink by being smoothed
        if melts:
            self.melted = _melted(even, [melts * MELTS * abs(area(line)) * v * v for v in LEVELS[1:]])
            its = self._large = self.melted[-1]
            s = np.r_[0, np.cumsum(np.linalg.norm(np.roll(its, -1, 0) - its, axis=1) + 1e-9)]
            self._along = s / s[-1]

    def own(self, u) -> np.ndarray:
        """How far along itself the places are that lie evenly told along what is left of it."""
        u = np.asarray(u, float)
        return u if self.melted is None else np.floor(u) + np.interp(u - np.floor(u), self._along, np.arange(self.N + 1) / self.N)

    def levels(self, u) -> list[np.ndarray]:
        """Its places as it was drawn, and as it has melted so far, at each of `LEVELS`."""
        return [self(u), *(self._of(x, u) for x in self.melted)]

    def round(self, u) -> np.ndarray:
        """How much of what it goes round lies within some distances of its places."""
        from scipy import ndimage

        from .drawn import cover

        n = 160
        low, high = self.line.min(0) - .3, self.line.max(0) + .3
        cell = float((high - low).max()) / n
        verbs = np.r_[fb.PathVerb.MoveTo, np.full(len(self.line) - 1, fb.PathVerb.LineTo), fb.PathVerb.Close].astype(np.uint8)
        full = cover(verbs, self.line, low, cell, (n, n)).astype(float)
        at = ((self.large(u) - low) / cell - .5).T[::-1]
        return np.stack([ndimage.map_coordinates(ndimage.gaussian_filter(full, w / cell), at, order=1) for w in WITHIN], 1)

    def colours(self, u) -> np.ndarray:
        """What is painted a little within the line."""
        p = self.large(u)
        t = np.roll(p, -1, 0) - np.roll(p, 1, 0)
        t /= np.maximum(np.linalg.norm(t, axis=1), 1e-12)[:, None]
        return self.colour(p + .04 * np.stack([-t[:, 1], t[:, 0]], 1))

    def __call__(self, u) -> np.ndarray:
        q = np.vstack([self.line, self.line[:1]])
        return np.stack([np.interp(np.mod(u, 1), self.s, q[:, d]) for d in (0, 1)], 1)

    def large(self, u) -> np.ndarray:
        return self._of(self._large, self.own(u))

    def _of(self, its: np.ndarray, u) -> np.ndarray:
        x = np.mod(u, 1) * self.N
        i = np.floor(x).astype(int)
        f = (x - i)[:, None]
        return its[i % self.N] * (1 - f) + its[(i + 1) % self.N] * f


def _melted(line: np.ndarray, times: Sequence[float]) -> list[np.ndarray]:
    """A closed line, told by many places, after such times of a flow in which each place goes inward as fast as the line is bent there. A limb goes back into the body from its tip, as wide as it is
    and round at its end, a notch fills from its ground; a line that didn't cross itself never does, and what is left is ever smoother. What is lost of the area all of it grows."""
    from scipy.linalg import solve_banded

    n, much = len(line), area(line)
    out, x, last = [], line.copy(), 0.0
    for end in times:
        k = 25
        for dt in np.diff((math.sqrt(last) + (math.sqrt(end) - math.sqrt(last)) * np.arange(k + 1) / k) ** 2):
            long = np.linalg.norm(np.roll(x, -1, 0) - x, axis=1) + 1e-7
            mass, on = (long + np.roll(long, 1)) / 2, dt / long
            before = np.roll(on, 1)
            # (mass + dt stiffness) x' = mass x, round and round: one row and column more than a band
            main, g = mass + on + before, on[-1]
            c = -main[0]
            band = np.zeros((3, n))
            band[0, 1:], band[1], band[2, :-1] = -on[:-1], main, -on[:-1]
            band[1, 0] -= c
            band[1, -1] -= g * g / c
            u, v = np.zeros(n), np.zeros(n)
            u[0], u[-1], v[0], v[-1] = c, -g, 1.0, -g / c
            y = solve_banded((1, 1), band, np.column_stack([mass[:, None] * x, u]))
            f = y[:, 2]
            x = y[:, :2] - f[:, None] * ((v @ y[:, :2]) / (1 + v @ f))
            a = area(x)
            z = np.roll(x, -1, 0)
            cross = x[:, 0] * z[:, 1] - x[:, 1] * z[:, 0]
            middle = ((x + z) * cross[:, None]).sum(0) / (3 * cross.sum())
            x = middle + (x - middle) * math.sqrt(max(much / a, 1.0))
        last = end
        out.append(x)
    return out


#: What a pair of places costs, by how far apart they lie and how unlike the ways the lines go there; what it costs that only one of the two goes on; and how unlike the shape is round
#: them, by how much of it lies within some distances, how unlike what is painted there; and how
#: evenly they go along together then, as a share of the way round and of an even walk. Of drawings of two things, and of one, whose limbs may have turned.
OF_TWO, OF_ONE, WITHIN = (5.0, 1.0, 1.0, 0.0, 0.0, .025, .12), (1.0, .2, .7, 20.0, 12.0, .008, .03), (.04, .08, .16)
#: How a known pair counts, and how far round it, in sizes of the drawing.
KNOWN, ROUND = 5.0, .06


def _together(a: _Round, b: _Round, marks: Sequence[tuple] = (), costs: tuple = OF_TWO, apart_by=0.0, n: int = 256) -> np.ndarray:
    """Two closed lines along together, once round: how far along each, a row for each step, both going on all the time. By the least sum of what the pairs cost. `marks`: places of the
    two drawings known to be the same. `apart_by`: how far the second lies from the first, which is no difference between them."""
    from scipy import ndimage

    u = np.arange(n) / n
    p, q = a.large(u), b.large(u) - apart_by
    marks = [(x, y - apart_by) for x, y in marks]

    def ways(x):
        t = np.roll(x, -2, 0) - np.roll(x, 2, 0)
        return t / np.maximum(np.linalg.norm(t, axis=1), 1e-12)[:, None]

    apart, turned, still, like, painted, soft, even = costs
    e = apart * ((p[:, None] - q[None]) ** 2).sum(2) + turned * (1 - ways(p) @ ways(q).T)
    if like:
        e += like * ((a.round(u)[:, None] - b.round(u)[None]) ** 2).sum(2)
        if painted:
            e += painted * np.minimum(((a.colours(u)[:, None] - b.colours(u)[None]) ** 2).sum(2), .5)
    for x, y in marks:  # what is near the one is as near the other
        near = [np.exp(-.5 * ((z - c) ** 2).sum(1) / ROUND ** 2) for z, c in ((p, x), (q, y))]
        e += KNOWN * np.abs(near[0][:, None] - near[1][None]) - apart * ((p[:, None] - q[None]) ** 2).sum(2) * np.minimum(near[0][:, None], near[1][None])
    starts = np.arange(0, n, 8)
    # for every place of the second that the first one's beginning may go with: rows are steps of the first, columns of the second
    E = np.stack([np.pad(np.roll(e, -s, 1), ((0, 1), (0, 1)), mode="wrap") for s in starts])
    cost = np.full((len(starts), n + 3, n + 3), np.inf)
    cost[:, 2, 2] = E[:, 0, 0]
    for d in range(1, 2 * n + 1):
        i = np.arange(max(0, d - n), min(n, d) + 1)
        j = d - i
        c = E[:, i, j]
        cost[:, i + 2, j + 2] = np.minimum(np.minimum(cost[:, i + 1, j + 2], cost[:, i + 2, j + 1]) + .5 * c + still / 4, cost[:, i + 1, j + 1] + c)
    k = int(cost[:, -1, -1].argmin())
    i = j = n
    steps = [(i, j)]
    while i or j:
        c, w = E[k, i, j], cost[k]
        i, j = min(((w[i + 1, j + 1] + c, i - 1, j - 1), (w[i + 1, j + 2] + .5 * c + still / 4, i - 1, j), (w[i + 2, j + 1] + .5 * c + still / 4, i, j - 1)))[1:]
        steps.append((i, j))
    s = np.array(steps[::-1][:-1], float) / n
    # a way without corners: where the one stood still it goes on a little
    m = len(s)
    on = s - np.arange(m)[:, None] / m
    s = ndimage.gaussian_filter1d(on, soft * m, axis=0, mode="wrap") + np.arange(m)[:, None] / m
    s = (1 - even) * s + even * (np.arange(m)[:, None] / m)
    s = s + (0, starts[k] / n)
    return np.stack([a.own(s[:, 0]), b.own(s[:, 1])], 1)


class Line(NamedTuple):
    """A closed line on its way, with those of the holes in it that both drawings have: where its places are in the first drawing and in the second, the parts of which it is a sum at any
    share (`stage.Curve.parts` says how much each counts), and how many places each of its rings has. Told about the middles and by the sizes of the two."""

    ends: tuple[np.ndarray, np.ndarray]
    parts: np.ndarray  # places x parts x 2
    counts: tuple = ()


def pair(first: Silhouette, second: Silhouette, marks: Sequence[tuple] = (), told: Sequence[float] | None = None) -> list[Line]:
    """The lines on their way. Of pieces that only one of the two has each comes out of the other's line at the nearest place, or goes in there.

    `told`: the shares at which a line is told, of two drawings of one thing, whose limbs turn on the way; else its parts are those of `_parts`."""
    from scipy.optimize import linear_sum_assignment

    sides = [[(p - s.middle) * s.size for p in s.outer] for s in (first, second)]
    size = math.sqrt(max(sum(map(area, x)) for x in sides))
    rounds = [[_Round(p / size, SMALL, lambda q, s=s: s.colours(q * size), float(told is None)) for p in x] for x, s in zip(sides, (first, second))]
    middles = [np.array([r(np.arange(64) / 64).mean(0) for r in x]) for x in rounds]
    much = [np.array([area(r.line) for r in x]) for x in rounds]
    far = ((middles[0][:, None] - middles[1][None]) ** 2).sum(2) + (np.sqrt(much[0])[:, None] - np.sqrt(much[1])[None]) ** 2
    far -= 4 * ((np.arange(len(much[0])) == 0)[:, None] & (np.arange(len(much[1])) == 0)[None])  # the two largest
    out, taken = [], (set(), set())
    known = [((np.asarray(a) - first.middle) * first.size / size, (np.asarray(b) - second.middle) * second.size / size) for a, b in marks]
    costs = OF_TWO if told is None else OF_ONE
    said = {tuple(min(range(len(x)), key=lambda k: float(_off(x[k].line, p[None])[0])) for x, p in zip(rounds, m)) for m in known if all(rounds)}
    for i, j in said:  # the pieces in which a mark lies go together
        far[i, j] -= 100
    for i, j in zip(*linear_sum_assignment(far)):
        a, b = rounds[0][i], rounds[1][j]
        if i and j and (i, j) not in said and min(much[0][i], much[1][j]) < .15 * max(much[0][i], much[1][j]):
            continue
        taken[0].add(i)
        taken[1].add(j)
        apart = middles[1][j] - middles[0][i] if (i, j) in said and (i or j) else 0.0
        kin = _kin(a, b, known, apart) if told is None else None
        out.append(_line(*(kin or (a, b, _together(a, b, known, costs, apart))), size, told))
    for of, (mine, its) in enumerate(zip(rounds, taken)):
        for k, r in enumerate(mine):
            if k in its:
                continue
            main = rounds[1 - of][0]
            p = r.line[_needed(r.line, .25 / SQUARES, 9 / SQUARES)]
            root = .9 * main(np.array([_nearest(main, middles[of][k])]))[0] + .1 * middles[1 - of][0]
            point = np.broadcast_to(root + 1e-4 * (p - middles[of][k]), p.shape)
            ends = (p, point) if of == 0 else (point, p)
            parts = _parts([ends[0]] * len(LEVELS), [ends[1]] * len(LEVELS), False) if told is None else [(1 - t) * ends[0] + t * ends[1] for t in told]
            out.append(Line(tuple(x * size for x in ends), np.stack(parts, 1) * size, (len(p),)))
    return _with_holes(out, first, second, size, told)


def kin(first: Silhouette, second: Silhouette) -> bool:
    """Whether two drawings of two things are built alike: their largest pieces go along together as they are, or nearly."""
    sides = [(s.outer[0] - s.middle) * s.size for s in (first, second)]
    size = math.sqrt(max(map(area, sides)))
    return _kin(*(_Round(p / size, SMALL) for p in sides)) is not None


def _kin(a: _Round, b: _Round, marks: Sequence[tuple] = (), apart=0.0) -> tuple | None:
    """Two lines melted no more than they must be for the one to go the ways of the other, but for one turn of all, and how they are walked along together; None where nothing short of all does."""
    for less in LESS:
        a, b = (_Round(r.line, SMALL, r.colour, less) for r in (a, b))
        steps = _together(a, b, marks, OF_TWO, apart)
        p, q = a._of(a.melted[-1], steps[:, 0]), b._of(b.melted[-1], steps[:, 1])
        d, e = ((np.roll(x, -1, 0) - x) @ (1, 1j) for x in (p, q))
        much, turn = np.abs(d) + np.abs(e), e * np.conj(d) / np.maximum(np.abs(e * d), 1e-30)
        far = math.sqrt((much * ((p - q + apart) ** 2).sum(1)).sum() / much.sum())
        if 1 - np.abs((much * turn).sum()) / much.sum() + far < LIKE and not _crossed(_turning(p, q, (.5,))[0]):
            return a, b, steps
    return None


def _crossed(x: np.ndarray) -> bool:
    """Whether a closed line crosses itself."""
    cross = lambda o, u, v: (u[..., 0] - o[..., 0]) * (v[..., 1] - o[..., 1]) - (u[..., 1] - o[..., 1]) * (v[..., 0] - o[..., 0])  # noqa: E731
    y = np.roll(x, -1, 0)
    r, s, t, v = x[:, None], y[:, None], x[None], y[None]
    over = (cross(r, s, t) * cross(r, s, v) < 0) & (cross(t, v, r) * cross(t, v, s) < 0)
    return bool(over[~np.eye(len(x), dtype=bool)].any())


def _with_holes(out: list[Line], first: Silhouette, second: Silhouette, size: float, told) -> list[Line]:
    """The lines with the holes that both drawings have in one place: such a hole goes over into the other, as the outline does. They are no gaps from then on."""
    its = []
    for of, s in enumerate((first, second)):
        for g in s.gaps:
            if g.hole is None:
                continue
            p = (g.hole - s.middle) * s.size
            p = p[::-1] if area(p) > 0 else p  # round the other way
            middle = (p.min(0) + p.max(0)) / 2
            for k, line in enumerate(out):
                if _within(line.ends[of][:line.counts[0]], middle[None])[0]:
                    w = means(line.ends[of], middle[None], line.counts)
                    its.append((of, g, p, k, (w @ (line.ends[0] + line.ends[1]))[0] / 2, abs(area(p))))
                    break
    left = [x for x in its if x[0] == 0]
    for _, g, p, k, at, much in sorted(left, key=lambda x: -x[-1]):
        near = [x for x in its if x[0] == 1 and x[3] == k and np.linalg.norm(x[4] - at) < .5 * math.sqrt(max(much, x[5])) and 1 / 5 < x[5] / much < 5]
        if not near:
            continue
        other = min(near, key=lambda x: np.linalg.norm(x[4] - at))
        its = [x for x in its if x is not other]
        a, b = (_Round(q / size, SMALL, None, float(told is None)) for q in (p, other[2]))
        ring = _line(a, b, _together(a, b), size, told)
        was = out[k]
        out[k] = Line(tuple(np.vstack([x, y]) for x, y in zip(was.ends, ring.ends)), np.concatenate([was.parts, ring.parts]), (*was.counts, *ring.counts))
        for s, gap in ((first, g), (second, other[1])):
            s.gaps = [x for x in s.gaps if x is not gap]
    return out


def _off(line: np.ndarray, points: np.ndarray) -> np.ndarray:
    """How far points lie outside of a closed line, less than 0 within it."""
    out = np.empty(len(points))
    a, d = line, np.roll(line, -1, 0) - line
    long = np.maximum((d ** 2).sum(1), 1e-300)
    for at in range(0, len(points), 4096):
        x = points[at:at + 4096]
        s = a[None] - x[:, None]
        u = np.clip(-(s * d[None]).sum(2) / long, 0, 1)
        off = np.sqrt(((s + u[..., None] * d[None]) ** 2).sum(2)).min(1)
        out[at:at + 4096] = np.where(_within(line, x), -off, off)
    return out


def _inside(rings: np.ndarray, points: np.ndarray, counts: Sequence[int]) -> np.ndarray:
    """Which places lie in a line with its holes, told by how many places each ring of it has."""
    its = [_within(ring, points) for ring in np.split(rings, np.cumsum(counts)[:-1])]
    return np.logical_xor.reduce(its)


def _onto(rings: np.ndarray, points: np.ndarray, counts: Sequence[int]) -> np.ndarray:
    """The nearest places of some closed lines."""
    best, out = np.full(len(points), np.inf), np.empty((len(points), 2))
    for a in np.split(rings, np.cumsum(counts)[:-1]):
        d = np.roll(a, -1, 0) - a
        long = np.maximum((d ** 2).sum(1), 1e-300)
        for at in range(0, len(points), 4096):
            x = points[at:at + 4096]
            u = np.clip(((x[:, None] - a[None]) * d[None]).sum(2) / long, 0, 1)
            near = a[None] + u[..., None] * d[None]
            off = ((x[:, None] - near) ** 2).sum(2)
            k, i = off.argmin(1), np.arange(len(x))
            new = off[i, k] < best[at:at + 4096]
            out[at:at + 4096][new], best[at:at + 4096][new] = near[i, k][new], off[i, k][new]
    return out


def _within(line: np.ndarray, points: np.ndarray) -> np.ndarray:
    """Which places lie in a closed line."""
    a, z = line[None], np.roll(line, -1, 0)[None]
    x, y = points[:, 0, None], points[:, 1, None]
    crosses = (a[..., 1] > y) != (z[..., 1] > y)
    with np.errstate(all="ignore"):
        left = x < a[..., 0] + (y - a[..., 1]) * (z[..., 0] - a[..., 0]) / (z[..., 1] - a[..., 1])
    return (crosses & left).sum(1) % 2 == 1


def _nearest(r: _Round, p) -> float:
    """How far along a line its place nearest to another is."""
    u = np.arange(r.N) / r.N
    return u[int(np.linalg.norm(r(u) - p, axis=1).argmin())]


def _line(a: _Round, b: _Round, steps: np.ndarray, size: float, told: Sequence[float] | None) -> Line:
    """The line of the places that either of the two needs to be as it was drawn."""
    m = len(steps)
    v = np.arange(-m, 2 * m + 1)
    long = np.vstack([steps - 1, steps, steps + 1, steps[:1] + 2])
    at = [np.arange(m) + 0.0]
    for d, r in enumerate((a, b)):
        s = r.s[:-1][_needed(r.line, .25 / SQUARES, 9 / SQUARES)]
        s = np.concatenate([s - 1, s, s + 1, s + 2])
        x = np.interp(s, long[:, d], v)
        at.append(x[(x >= 0) & (x < m)])
    at = np.unique(np.round(np.concatenate(at), 5))
    s, t = (np.interp(at, v, long[:, d]) for d in (0, 1))
    p, q = a(s), b(t)
    if told is not None:
        return Line((p * size, q * size), np.stack(_turning(p, q, told), 1) * size, (len(p),))
    return Line((p * size, q * size), np.stack(_parts(a.levels(s), b.levels(t)), 1) * size, (len(p),))


def _parts(first: list, second: list, turns: bool = True) -> list[np.ndarray]:
    """The parts of a line between two of two things: how each melts, and how what is left of the one bends into what is left of the other between."""
    p, q = first[-1], second[-1]
    return [*first, *second, *(_turning(p, q, BENT[1:-1]) if turns else [(1 - t) * p + t * q for t in BENT[1:-1]])]


def _turning(p: np.ndarray, q: np.ndarray, told: Sequence[float]) -> list[np.ndarray]:
    """A closed line on its way from p to q at some shares, each piece of it turning and growing evenly, so an arm that is raised turns at the shoulder and stays as long as it is."""
    from scipy import ndimage

    d, e = np.roll(p, -1, 0) - p, np.roll(q, -1, 0) - q
    long, much = np.linalg.norm(d, axis=1), np.linalg.norm(e, axis=1)
    counts = np.minimum(long, much) + 1e-9
    turn = np.arctan2(d[:, 0] * e[:, 1] - d[:, 1] * e[:, 0], (d * e).sum(1))
    # the shorter way round, as its neighbours turn, for a short piece may point anywhere
    vector = ndimage.gaussian_filter1d(np.stack([np.cos(turn), np.sin(turn)], 1) * counts[:, None], 4, axis=0, mode="wrap")
    even = np.arctan2(vector[:, 1], vector[:, 0])
    turn = even + (turn - even + np.pi) % (2 * np.pi) - np.pi

    def turned(x, a):
        c, s = np.cos(a), np.sin(a)
        return np.stack([c * x[:, 0] - s * x[:, 1], s * x[:, 0] + c * x[:, 1]], 1)

    def middle(x, w):
        return (w[:, None] * (x + np.roll(x, -1, 0)) / 2).sum(0) / w.sum()

    out = []
    for t in told:
        if t in (0.0, 1.0):
            out.append(q if t else p)
            continue
        step = (1 - t) * turned(d, t * turn) + t * turned(e, (t - 1) * turn)
        size = np.linalg.norm(step, axis=1)
        step -= step.sum(0) * (size / size.sum())[:, None]
        x = np.r_[np.zeros((1, 2)), np.cumsum(step, 0)[:-1]]
        # it lies between the two by what turns least
        w = counts * np.exp(-.5 * (even / .35) ** 2)
        out.append(x + (1 - t) * middle(p, w) + t * middle(q, w) - middle(x, w))
    return out


def means(line: np.ndarray, points: np.ndarray, counts: Sequence[int] = ()) -> np.ndarray:
    """Mean value coordinates: each point as a mean of the places of a closed line, a row for each. On the line it is what lies between two neighbours. `counts`: how many places
    each ring has, where it is several, a hole's going round the other way."""
    line, points = np.asarray(line, float), np.asarray(points, float).reshape(-1, 2)
    n = len(line)
    out, near = np.empty((len(points), n)), 1e-14 * np.ptp(line, 0).max() ** 2
    after = np.arange(1, n + 1)
    last = np.cumsum(counts or [n]) - 1
    after[last] = np.r_[0, last[:-1] + 1]
    before = np.argsort(after)
    d = line[after] - line
    long = np.maximum((d ** 2).sum(1), 1e-300)
    few = max(16, 60000 // n)
    for at in range(0, len(points), few):
        x = points[at:at + few]
        sx, sy = line[:, 0] - x[:, 0, None], line[:, 1] - x[:, 1, None]
        r = np.sqrt(sx * sx + sy * sy)
        tx, ty, t = sx[:, after], sy[:, after], r[:, after]
        with np.errstate(all="ignore"):
            half = (sx * ty - sy * tx) / (r * t + sx * tx + sy * ty)  # the tangent of half the angle under which each side is seen
            w = (half + half[:, before]) / r
            w /= w.sum(1)[:, None]
        # on the line itself
        u = np.clip(-(sx * d[:, 0] + sy * d[:, 1]) / long, 0, 1)
        off = (sx + u * d[:, 0]) ** 2 + (sy + u * d[:, 1]) ** 2
        k, i = off.argmin(1), np.arange(len(x))
        on = (off[i, k] < near) | ~np.isfinite(w).all(1)
        w[on] = 0
        w[i[on], k[on]] = 1 - u[i[on], k[on]]
        w[i[on], after[k[on]]] += u[i[on], k[on]]
        out[at:at + few] = w
    return out


__all__ = ["Gap", "Line", "Silhouette", "kin", "means", "pair"]
