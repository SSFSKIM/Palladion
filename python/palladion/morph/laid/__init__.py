"""Two drawings laid on each other: which places of the one and of the other are the same, what only one of them shows, and whether the two can be one shape.

`lay(first, second)` gives a `Laid`. Halfway between them (`Laid.way`) both have one outline (`Laid.outline`), but for the parts that only one of them has
(`Laid.alone`), and those go behind an edge of it before that. So a drawing can take another's place there and nothing jumps. It knows nothing of what
is drawn: a figure bends its drawings toward each other first, by its joints, and a morph takes them as they are.

The page is `docs/doperpowers/specs/2026-12-26-c2-two-drawings-as-one.md`."""

from __future__ import annotations

import hashlib
from typing import Callable, NamedTuple, Sequence

import numpy as np

from . import inside as _painted
from .flow import Flow
from .outline import Move, Side, Walk, along, area, at, inside, lines, together

#: How many squares the drawings are looked at on along the longer side.
SQUARES = 512
#: How far from one another places of two outlines may be that go together, against the drawings' size, how much a flow found from them costs to bend and to
#: pull, the first time and the second; and by how much more is allowed where nothing goes together.
NEARER, FARTHER = ((.35, .1, .01), (.2, .02, .003)), (1, 1.6, 2.6)
#: How stiff the last fraction is, how often it is looked for, and how far off (in squares) a place may be that still pulls: farther ones are cut.
EASE, OFTEN, PULLS = .02, 6, (6.0, 6.0, 3.0, 1.5)
#: How thick, in squares, what stands past the other's outline must be to be a part of its own. What is thinner is cut on the way.
THICK = 2.5
#: How much of a part, in squares, may be seen when it has gone, and how small it is made for that.
SEEN, SMALLER = 1.0, (1.0, .85, .7, .55, .4, .28, .2)
#: Pulled or pressed more than so, half of the way, a drawing is out of shape.
SHAPE = 1.5

_KEPT: dict[bytes, "Laid"] = {}


class Picture:
    """A picture as a drawing: `pixels`, rows down, red, green, blue and how much, 0 to 255 or 0 to 1; `M`, `t`: take a place in it, x aside and y up in
    pixels from its lower left corner, into the plane."""

    def __init__(self, pixels: np.ndarray, M=((1.0, 0.0), (0.0, 1.0)), t=(0.0, 0.0)):
        a = np.asarray(pixels, np.float32) / (255 if np.asarray(pixels).dtype == np.uint8 else 1)
        self.pixels = np.concatenate([a[..., :3] * a[..., 3:], a[..., 3:]], 2)[::-1]
        self.M, self.t, self._few = np.asarray(M, float), np.asarray(t, float), {}
        y, x = np.nonzero(a[::-1, :, 3] > .02)
        corners = np.array([(i, j) for i in (x.min(), x.max() + 1) for j in (y.min(), y.max() + 1)] if len(x) else [(0, 0)], float) @ self.M.T + self.t
        self.box = (*corners.min(0), *corners.max(0))

    def __call__(self, low, cell: float, size: tuple[int, int]) -> np.ndarray:
        from scipy import ndimage

        k = max(1, int(cell / np.sqrt(abs(np.linalg.det(self.M)))))
        if k not in self._few:
            h, w, _ = self.pixels.shape
            whole = np.pad(self.pixels, ((0, -h % k), (0, -w % k), (0, 0)))
            self._few[k] = whole.reshape(whole.shape[0] // k, k, -1, k, 4).mean((1, 3))
        y, x = np.mgrid[:size[1], :size[0]] + .5
        p = (np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2) - self.t) @ np.linalg.inv(self.M).T / k - .5
        return np.stack([ndimage.map_coordinates(c, p.T[::-1], order=1) for c in np.moveaxis(self._few[k], 2, 0)], 1).reshape(size[1], size[0], 4)


class Alone(NamedTuple):
    """A part that only one of two drawings has."""

    #: Whose it is, 0 the first's, 1 the second's.
    of: int
    #: Its outline, closed, in its own drawing; and the stretch of that behind which it goes.
    line: np.ndarray
    edge: np.ndarray
    #: How far it goes until halfway, as the drawings lie then, and how much smaller it gets about `root` so that it is out of sight.
    away: np.ndarray
    small: float
    root: np.ndarray
    #: How large it is, as a share of what both show.
    size: float


class Laid:
    """Two drawings laid on each other. Places are rows of x and y; `of`: 0, the first drawing's, or 1, the second's."""

    def __init__(self, low: np.ndarray, cell: float, flow: Flow):
        self._low, self._cell, self._flow = low, cell, flow
        self.outline: list[np.ndarray] = []
        self.alone: list[Alone] = []
        #: How far the two are from being one shape, 0 to 1, and the place halfway where they are farthest from it.
        self.apart: tuple[float, np.ndarray | None] = (0.0, None)
        self.turned = False

    def _in(self, places) -> np.ndarray:
        return (np.asarray(places, float).reshape(-1, 2) - self._low) / self._cell - .5

    def _out(self, places: np.ndarray) -> np.ndarray:
        return self._low + (places + .5) * self._cell

    def way(self, places, of: int = 0, share: float = .5) -> np.ndarray:
        """Where these are at this share of the way to the other drawing: 0 as they were drawn, .5 halfway, where both have one outline."""
        return self._out(self._flow.go(self._in(places), -share if of ^ self.turned else share, steps=8))

    def same(self, places, of: int = 0) -> np.ndarray:
        """The places of the other drawing that are the same as these of this one."""
        return self.way(places, of, 1.0)

    def back(self, places, of: int = 0) -> np.ndarray:
        """The places of this drawing that lie there halfway."""
        return self._out(self._flow.go(self._in(places), .5 if of ^ self.turned else -.5, steps=8))

    def sure(self, places, of: int = 0) -> np.ndarray:
        """How sure it is that these are the same in the other drawing, 0 to 1. 0: there is nothing like it."""
        return np.clip(at(self._sure, (self._in(self.way(places, of)) - 1.5) / 4), 0, 1)

    def common(self, of: int = 0) -> list[np.ndarray]:
        """The outline that both have halfway, as it lies in this drawing."""
        return [self.back(p, of) for p in self.outline]


def lay(first: Callable, second: Callable, marks: Sequence[tuple] = ()) -> Laid:
    """Lays two drawings on each other. A drawing has a `box`, (left, bottom, right, top), and says what is on squares: called with the lower left corner, the
    side of a square and how many aside and up, it gives rows upward of red, green and blue by how much is there, and how much (`Picture`). `marks`: places of the
    first and of the second that are known to be the same."""
    boxes = np.array([first.box, second.box], float)
    low, high = boxes[:, :2].min(0), boxes[:, 2:].max(0)
    cell = max(float((high - low).max()), 1e-9) * 1.1 / SQUARES
    low = (low + high) / 2 - SQUARES * cell / 2
    pictures = [np.asarray(d(low, cell, (SQUARES, SQUARES)), np.float32) for d in (first, second)]
    marks = np.asarray(marks, float).reshape(-1, 2, 2)
    # which of the two is taken first makes no difference to what is found: that is settled by what they are
    names = [hashlib.blake2b(np.round(p * 255).astype(np.uint8).tobytes(), digest_size=16).digest() for p in pictures]
    turned = names[1] < names[0]
    if turned:
        pictures, names, marks = pictures[::-1], names[::-1], marks[:, ::-1]
    key = b"".join(names) + np.round((marks - low) / cell, 3).tobytes()
    if key not in _KEPT:
        if len(_KEPT) > 256:
            _KEPT.clear()
        _KEPT[key] = _Laying(*map(Side, pictures), (marks - low) / cell - .5).laid()
    return _KEPT[key]._as(low, cell, turned)


class _Laying:
    """The work of it, all in squares."""

    def __init__(self, a: Side, b: Side, marks: np.ndarray):
        self.a, self.b, self.marks, self.size = a, b, marks, (a.size + b.size) / 2
        self.n = n = a.cover.shape[0]
        self.flow = Flow(-.5 - n / 24, n / 48, 54)
        self.pairs, self.fine = [], []  # of outlines that go together: two walks and their moves

    def laid(self) -> Laid:
        out = Laid(np.full(2, .5), 1.0, self.flow)
        if not (self.a.lines and self.b.lines):
            raise ValueError("a drawing with nothing in it can't be laid on another")
        if self.a.rgba is not self.b.rgba and not np.array_equal(self.a.rgba, self.b.rgba):
            self._outlines()
            self._inside()
            self._last()
        self._shapes(out)
        return out

    # -- which places go together ----------------------------------------------------------------------

    def _fit(self, first, second, count, bend: float, pull: float, often: int = 4) -> None:
        if len(self.marks):
            much = np.full(len(self.marks), .5)
            count = np.r_[count, much if np.ndim(count) == 1 else much[:, None, None] * np.eye(2)]
            first, second = np.r_[first, self.marks[:, 0]], np.r_[second, self.marks[:, 1]]
        self.flow.fit(first, second, count, bend, pull, often)

    def _outlines(self) -> None:
        a, b, size = self.a, self.b, self.size
        if len(self.marks):
            self._fit(np.zeros((0, 2)), np.zeros((0, 2)), np.zeros(0), 2.0, .1)
        halfway = lambda w, way: w.moved(self.flow.go(w.p, way / 2))  # noqa: E731
        plain = [s.smooth(.07 * size) for s in (a, b)]
        if all(p is not None for p in plain):  # what is thin comes later
            one, two = (Walk(s, p, size, 96) for s, p in zip((a, b), plain))
            if (go := together(halfway(one, 1), halfway(two, -1))) is not None:
                self._fit(*_ends(one, two, go[1]), .5, .02)
        walks = [[Walk(s, p, size) for p in s.lines] for s in (a, b)]
        for far, bend, pull in NEARER:
            before, self.pairs = {(id(one), id(two)): moves for one, two, moves in self.pairs}, []
            for one, two in self._partners(*walks):
                for more in FARTHER if one is walks[0][0] and two is walks[1][0] else FARTHER[:1]:
                    p, q = halfway(one, 1), halfway(two, -1)
                    through = min((m for m in before.get((id(one), id(two)), ()) if not m.jumps), default=None,
                                  key=lambda m: np.linalg.norm(p.p[m.i] - q.p[m.j]) + 20 * (1 - p.t[m.i] @ q.t[m.j]))
                    if (go := together(p, q, far * more, through and through[:2])) is not None:
                        self.pairs.append((one, two, go[1]))
                        break
            if not self.pairs:
                break
            ends = [_ends(*p) for p in self.pairs]
            self.outer = [np.concatenate(x) for x in zip(*ends)]
            self._fit(*self.outer, bend, pull)

    def _partners(self, ours: list, theirs: list):
        """Which outlines go with which: the largest with the largest, and of the others and of the holes those that lie on one another."""
        yield ours[0], theirs[0]
        left = list(theirs[1:])
        for w in ours[1:]:
            p, way = self.flow.go(w.p, .5), np.sign(area(w.p))
            best = None
            for u in left:
                q = self.flow.go(u.p, -.5)
                off = np.linalg.norm(p.mean(0) - q.mean(0)) / np.sqrt(abs(area(p)) + abs(area(q)))
                if np.sign(area(u.p)) == way and .4 < abs(area(p) / area(q)) < 2.5 and off < .5 and (best is None or off < best[0]):
                    best = off, u
            if best:
                left = [u for u in left if u is not best[1]]
                yield w, best[1]

    def _halfway(self, every: int = 4) -> list[np.ndarray]:
        """Where each square halfway lies in the one drawing and in the other."""
        n, out = self.n, []
        g = np.arange(-every, n + 2 * every, float(every))
        few = np.stack(np.meshgrid(g, g), -1).reshape(-1, 2)
        y, x = np.mgrid[:n, :n]
        on = np.stack([x, y], -1).reshape(-1, 2) / every + 1
        for way in (-.5, .5):
            q = self.flow.go(few, way) - few
            out.append(np.stack([at(c.reshape(len(g), len(g)), on, 3) for c in q.T], 1) + (on - 1) * every)
        return out

    def _seen(self) -> list[np.ndarray]:
        return [np.stack([at(c, q) for c in np.moveaxis(s.rgba, 2, 0)], 1).reshape(self.n, self.n, 4) for s, q in zip((self.a, self.b), self._halfway())]

    def _inside(self) -> None:
        for level in _painted.LEVELS if self.pairs else ():
            p, way, count = _painted.found(*self._seen(), level)
            if len(p):
                a, b, w = self.outer
                first, second = self.flow.go(p - way / 2, -.5), self.flow.go(p + way / 2, .5)
                self._fit(np.r_[a, first], np.r_[b, second], np.r_[w[:, None, None] * np.eye(2), count * 8 / self.size ** 2], *NEARER[-1][1:], often=2)

    def _last(self) -> None:
        """What is left between the stretches of outline that go together is taken out on small squares, as far as that pulls nothing out of shape."""
        from scipy import ndimage

        n = self.n
        self.flow = self.flow.finer(n / 170, 175, -.5 - n / 85)
        runs = []
        for one, two, moves in self.pairs:
            start = next((x for x, m in enumerate(moves) if m.jumps), 0)
            run: list[Move] = []
            for m in (*moves[start:], *moves[:start], None):
                if m is not None and not m.jumps:
                    run.append(m)
                elif run:
                    i, k, j, l = run[0].i - run[0].k, sum(m.k for m in run), run[0].j - run[0].l, sum(m.l for m in run)  # noqa: E741
                    many = max(len(one.fine(i, k, 1)), len(two.fine(j, l, 1)))
                    if many > 6:
                        runs.append([w.stretch(np.linspace(x % w.n, x % w.n + y, many) * w._s[-1] / w.n) for w, x, y in ((one, i, k), (two, j, l))])
                    run = []
        self.runs = runs
        if not runs:
            return
        add = self.flow.settle(np.concatenate([self.flow.go(a, .5) for a, _ in runs]), EASE)
        for turn in range(OFTEN + 1):
            there = [(self.flow.go(a, .5), self.flow.go(b, -.5)) for a, b in runs]
            if turn in (0, 2, 4):
                go = [along(a, b, max(10, len(a) // 8)) for a, b in there]
            p = np.concatenate([(a + b[j]) / 2 for (a, b), j in zip(there, go)])
            off = np.concatenate([ndimage.gaussian_filter1d(b[j] - a, 3, axis=0, mode="nearest") for (a, b), j in zip(there, go)])  # what is rough stays so
            t = np.concatenate([np.gradient(b, axis=0)[j] for (_, b), j in zip(there, go)])
            aside = np.abs(off[:, 0] * t[:, 1] - off[:, 1] * t[:, 0]) / np.maximum(np.linalg.norm(t, axis=1), 1e-9)
            if turn < OFTEN:
                add(p, off, 1 / (1 + (aside / PULLS[min(turn, len(PULLS) - 1)]) ** 2))
        self.left = p, aside

    # -- what that makes of them -----------------------------------------------------------------------

    def _shapes(self, out: Laid) -> None:
        """The outline both have, the parts only one has, how alike they are and how far from one shape."""
        from scipy import ndimage

        n, out._flow = self.n, self.flow
        back = self._halfway()
        seen = [np.stack([at(c, q) for c in np.moveaxis(s.rgba, 2, 0)], 1).reshape(n, n, 4) for s, q in zip((self.a, self.b), back)]
        covers = [at(s.cover, q).reshape(n, n) for s, q in zip((self.a, self.b), back)]
        both = np.minimum(*covers)
        for one, two, moves in self.pairs:
            for m in moves:
                for w, jumps, i, k, way in (one, m.jumps & 1, m.i, m.k, .5), (two, m.jumps & 2, m.j, m.l, -.5):
                    if jumps and w.cut[i, k] > 0:
                        both = np.minimum(both, 1 - _cut(self.flow.go(w.fine(i - k, k, 1), way), n))
        parts, many = ndimage.label(both > .5)
        if many > 1:
            large = np.bincount(parts.ravel())
            large[0] = 0
            both[(large < .02 * large.max())[parts] & (parts > 0)] = 0
        on = both > .5
        deep = ndimage.distance_transform_edt(on) - ndimage.distance_transform_edt(~on)
        whole = max(int(on.sum()), 1)
        out.outline = [p for p in lines(both) if abs(area(p)) > 1e-4 * whole]
        out.alone, bad = [], np.zeros((n, n))
        hidden = _Hidden(on)
        for of, cover in enumerate(covers):
            rest = (cover > .5) & (deep < 0)
            parts, many = ndimage.label(rest)
            thick = ndimage.maximum(ndimage.distance_transform_edt(rest), parts, np.arange(1, many + 1)) if many else ()
            for q in np.nonzero(np.asarray(thick) >= THICK)[0] + 1:
                part = parts == q
                bad += part
                out.alone.append(self._part(of, part, deep, hidden, whole))
        out.alone.sort(key=lambda p: -p.size)
        # out of shape
        k = 8
        y, x = np.mgrid[:n // k, :n // k] * float(k) + (k - 1) / 2
        few, there = np.stack([x, y], -1).reshape(-1, 2), on[k // 2::k, k // 2::k]
        d = np.array([(1.0, 0.0), (0.0, 1.0)])
        worst = np.ones(n * n // k // k)
        for way in (-.5, .5):
            j = np.stack([self.flow.go(few + e, way) - self.flow.go(few - e, way) for e in d], 1) / 2
            s = np.linalg.svd(j, compute_uv=False)
            worst = np.maximum(worst, np.maximum(s[:, 0], 1 / np.maximum(s[:, 1], 1e-3)))
        worst = worst.reshape(n // k, n // k)
        bad += np.repeat(np.repeat(there * np.clip(worst / SHAPE - 1, 0, 1), k, 0), k, 1)
        wide = ndimage.gaussian_filter(bad, .06 * self.size)
        out.apart = float(min(1, bad.sum() / (whole + bad.sum()))), np.array(np.unravel_index(wide.argmax(), wide.shape)[::-1], float) if bad.any() else None
        # how sure
        k, sure = 4, _painted.alike(*seen)
        if hasattr(self, "left"):
            p, aside = self.left
            line = np.zeros((n // k, n // k))
            x, y = np.clip(np.round((p - 1.5) / k).astype(int), 0, n // k - 1).T
            line[y, x] = np.exp(-(aside / 2) ** 2)
            sure = np.maximum(sure, np.minimum(1, 1.5 * ndimage.gaussian_filter(ndimage.maximum_filter(line, 5), 1.5)))
        out._sure = sure * np.repeat(np.repeat(np.clip(2.5 - worst / SHAPE, 0, 1), 2, 0), 2, 1) * (deep[k // 2::k, k // 2::k] > -k)

    def _part(self, of: int, part: np.ndarray, deep: np.ndarray, hidden: _Hidden, whole: int) -> Alone:
        from scipy import ndimage

        line = max(lines(ndimage.gaussian_filter(part.astype(float), .6)), key=lambda p: abs(area(p)))
        near = at(deep, line) > -1.8
        if near.any() and not near.all():  # its longest stretch that lies on what both show
            start = int(np.nonzero(~near)[0][0])
            turned = np.roll(near, -start)
            ends = np.nonzero(np.diff(np.r_[0, turned.astype(int), 0]))[0].reshape(-1, 2)
            i, j = ends[np.diff(ends, axis=1).argmax()]
            edge = np.roll(line, -start, 0)[i:j]
        else:
            edge = line if near.any() else line[[at(deep, line).argmax()]]
        root = edge.mean(0)
        away, small = hidden.way(np.argwhere(part)[:, ::-1].astype(float), root, self.size)
        back = -.5 if of == 0 else .5
        return Alone(of, self.flow.go(line, back), self.flow.go(edge, back), away, small, root, float(part.sum()) / whole)


class _Hidden:
    """The shortest way for a part to go out of sight behind what both drawings show. All ways are looked at together."""

    def __init__(self, on: np.ndarray, k: int = 4):
        n = on.shape[0] // k
        self.k, self.n = k, n
        self._on = np.fft.rfft2(on.reshape(n, k, n, k).min((1, 3)), (2 * n, 2 * n))  # only what is hidden wholly
        self._aside = np.fft.fftfreq(2 * n, 1 / (2 * n))
        self._far = np.hypot(self._aside[:, None], self._aside[None])

    def way(self, places: np.ndarray, root: np.ndarray, size: float) -> tuple[np.ndarray, float]:
        """`size`: of the drawings, for a part is rather made smaller than sent far; and rather sent where it is hidden from the first than across a gap."""
        n, k, best = self.n, self.k, (np.inf, np.zeros(2), 1.0)
        half = np.round(np.stack(np.meshgrid(self._aside, self._aside, indexing="ij")) / 2).astype(int)
        for small in SMALLER:
            x, y = np.clip((root + small * (places - root)) / k, 0, n - 1).astype(int).T
            p = np.bincount(y * n + x, minlength=n * n).reshape(n, n) / len(places)
            seen = 1 - np.fft.irfft2(self._on * np.conj(np.fft.rfft2(p, (2 * n, 2 * n))), (2 * n, 2 * n))
            cost = self._far * k * (1 + 2 * seen[half[0], half[1]]) + (1 - small) * size + 100 * size * np.maximum(seen * len(places) - SEEN, 0) / len(places)
            r, c = np.unravel_index(cost.argmin(), cost.shape)
            if cost[r, c] < best[0]:
                best = cost[r, c], np.array([self._aside[c], self._aside[r]]) * k, small
        return best[1:]


def _ends(one: Walk, two: Walk, moves: list[Move]) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The pairs of places that two walks together give, and how much each counts: along a jump the two ends of its root and what lies between them."""
    a, b, w = [], [], []
    for m in moves:
        if not m.jumps:
            a.append(one.p[[m.i]])
            b.append(two.p[[m.j]])
            w.append([(m.k * one.step + m.l * two.step) / 2])
            continue
        wide = (one.chord[m.i, m.k] + two.chord[m.j, m.l]) / 2
        u = np.arange(1, max(2, int(wide / .05)) + 1) / max(2, int(wide / .05))
        for out, x, i, k, jumps in (a, one, m.i, m.k, m.jumps & 1), (b, two, m.j, m.l, m.jumps & 2):
            start = (i - k) % x.n
            out.append(x.p[start] * (1 - u[:, None]) + x.p[i] * u[:, None] if jumps else x.stretch((start + u * k) * x._s[-1] / x.n))
        w.append(np.full(len(u), .5 * wide / len(u)))
    return np.concatenate(a), np.concatenate(b), np.concatenate(w)


def _cut(line: np.ndarray, n: int) -> np.ndarray:
    """What is taken from a drawing where a part of it that ends in this open line has no partner: not straight across its root, but rounded on, as if it ended."""
    p, q = line[0], line[-1]
    wide = float(np.linalg.norm(q - p))
    few = max(1, min(len(line) // 4, int(wide / 4)))
    way = [d / max(float(np.linalg.norm(d)), 1e-9) * wide * .9 for d in (line[few] - p, line[-1 - few] - q)]
    u = np.linspace(0, 1, 24)[:, None]
    end = p * (1 - u) ** 3 + 3 * u * (1 - u) ** 2 * (p + way[0] / 3) + 3 * u * u * (1 - u) * (q + way[1] / 3) + q * u ** 3
    return inside(np.vstack([line, end[::-1]]), n)


def _as(self: Laid, low: np.ndarray, cell: float, turned: bool) -> Laid:
    """The same, found on squares, as it lies in the plane."""
    put, long = lambda p: low + (p + .5) * cell, lambda v: v * cell
    out = Laid(low, cell, self._flow)
    out.turned, out._sure = turned, self._sure
    out.outline = [put(p) for p in self.outline]
    out.alone = [Alone(p.of ^ turned, put(p.line), put(p.edge), long(p.away), p.small, put(p.root), p.size) for p in self.alone]
    out.apart = self.apart[0], None if self.apart[1] is None else put(self.apart[1])
    return out


Laid._as = _as
