"""Two drawings laid on each other: which places of the one and of the other are the same, what only one of them shows, and whether the two can be one shape.

`lay(first, second)` gives a `Laid`. Halfway between them (`Laid.way`) both have one outline (`Laid.outline`), but for the parts that only one of them has
(`Laid.alone`), and those go behind an edge of it before that. So a drawing can take another's place there and nothing jumps. It knows nothing of what
is drawn: a figure bends its drawings toward each other first, by its joints, and a morph takes them as they are.

Two drawings are laid once: what was found is kept for later runs (`kept`), until one of the two, a mark or this module is another.

The page is `docs/doperpowers/specs/2026-12-26-c2-two-drawings-as-one.md`."""

from __future__ import annotations

import hashlib
from typing import Callable, NamedTuple, Sequence

import numpy as np

from . import inside as _painted
from . import kept
from .dense import smoothed
from .flow import STRIDE, Flow, Way
from .outline import Move, Side, Walk, along, area, at, halved, inside, lines, together

#: How many squares the drawings are looked at on along the longer side.
SQUARES = 512
#: How far from one another places of two outlines may be that go together, against the drawings' size, how much a flow found from them costs to bend and to
#: pull, the first time and the second; and by how much more is allowed where nothing goes together.
NEARER, FARTHER = ((.35, .1, .01), (.2, .02, .003)), (1, 1.6, 2.6)
#: How stiff the last fraction is, and where the one becomes the other whole; how often it is looked for, and how far off (in squares) a place may be that still pulls: farther ones are cut.
EASE, OFTEN, PULLS = (.02, .4), 6, (6.0, 6.0, 3.0, 1.5)
#: How thick, in squares, what stands past the other's outline must be to be a part of its own. What is thinner is cut on the way.
THICK = 2.5
#: How much of a part, in squares, may be seen when it has gone, and how small it is made for that.
SEEN, SMALLER = 1.0, (1.0, .85, .7, .55, .4, .28, .2, .1, .02)
#: How many squares apart the way of a whole drawing is told, for what is smooth between.
EVERY = 4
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

        h, w, _ = self.pixels.shape
        k = min(max(1, int(cell / np.sqrt(abs(np.linalg.det(self.M))))), max(h, w))
        if k not in self._few:
            whole = np.pad(self.pixels, ((0, -h % k), (0, -w % k), (0, 0)))
            self._few[k] = np.pad(whole.reshape(-(-h // k), k, -(-w // k), k, 4).mean((1, 3)), ((1, 1), (1, 1), (0, 0)))  # with nothing round it
        y, x = np.mgrid[:size[1], :size[0]] + .5
        x, y = (low[0] + x * cell - self.t[0]).ravel(), (low[1] + y * cell - self.t[1]).ravel()
        p = np.stack([a * x + b * y for a, b in np.linalg.inv(self.M)], 1) / k + .5
        return np.stack([ndimage.map_coordinates(c, p.T[::-1], order=1) for c in np.moveaxis(self._few[k], 2, 0)], 1).reshape(size[1], size[0], 4)


class Alone(NamedTuple):
    """A part that only one of two drawings has."""

    #: Whose it is, 0 the first's, 1 the second's.
    of: int
    #: Its outline, closed, in its own drawing; and the stretch of that behind which it goes.
    line: np.ndarray
    edge: np.ndarray
    #: The outlines of its holes, where what both show is seen through it.
    holes: list[np.ndarray]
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
        self.turned, self._put = False, None

    def _in(self, places) -> np.ndarray:
        return (np.asarray(places, float).reshape(-1, 2) - self._low) / self._cell - .5

    def _out(self, places: np.ndarray) -> np.ndarray:
        return self._low + (places + .5) * self._cell

    def way(self, places, of: int = 0, share: float = .5) -> np.ndarray:
        """Where these are at this share of the way to the other drawing: 0 as they were drawn, .5 halfway, where both have one outline."""
        p = np.asarray(places, float).reshape(-1, 2)
        if self._put is not None:
            p = self._put(p, -.5 if of else .5)
        p = self._out(self._flow.go(self._in(p), -share if of ^ self.turned else share))
        return p if self._put is None else self._put(p, (.5 - share) * (1 if of else -1))

    def same(self, places, of: int = 0) -> np.ndarray:
        """The places of the other drawing that are the same as these of this one."""
        return self.way(places, of, 1.0)

    def back(self, places, of: int = 0) -> np.ndarray:
        """The places of this drawing that lie there halfway."""
        p = self._out(self._flow.go(self._in(places), .5 if of ^ self.turned else -.5))
        return p if self._put is None else self._put(p, .5 if of else -.5)

    def sure(self, places, of: int = 0) -> np.ndarray:
        """How sure it is that these are the same in the other drawing, 0 to 1. 0: there is nothing like it."""
        return np.clip(at(self._sure, (self._in(self.way(places, of)) - 1.5) / 4), 0, 1)

    def common(self, of: int = 0) -> list[np.ndarray]:
        """The outline that both have halfway, as it lies in this drawing."""
        return [self.back(p, of) for p in self.outline]

    def numbers(self) -> dict[str, np.ndarray]:
        """All of it in arrays, from which `of_numbers` makes the same again."""
        lines = [*self.outline, *(q for p in self.alone for q in (p.line, p.edge, *p.holes))]
        much, where = self.apart
        return {"low": self._low, "cell": np.array(self._cell), "flow": self._flow.v, "squares": np.array([self._flow.low, self._flow.cell]), "sure": self._sure,
                "lines": np.concatenate([*lines, np.zeros((0, 2))]), "ends": np.cumsum([0, *map(len, lines)]),
                "alone": np.array([(p.of, len(p.holes), *p.away, p.small, *p.root, p.size) for p in self.alone], float).reshape(-1, 8),
                "apart": np.array([much] if where is None else [much, *where], float)}

    @classmethod
    def of_numbers(cls, a: dict[str, np.ndarray]) -> Laid:
        flow = Flow(*map(float, a["squares"]), a["flow"].shape[1])
        flow.v = a["flow"]
        out = cls(a["low"], float(a["cell"]), flow)
        lines = [a["lines"][i:j] for i, j in zip(a["ends"], a["ends"][1:])]
        many = len(lines) - int(sum(2 + r[1] for r in a["alone"]))
        out.outline, lines = lines[:many], iter(lines[many:])
        for of, holes, x, y, small, u, v, size in a["alone"].tolist():
            out.alone.append(Alone(int(of), next(lines), next(lines), [next(lines) for _ in range(int(holes))], np.array([x, y]), small, np.array([u, v]), size))
        out.apart = float(a["apart"][0]), a["apart"][1:] if len(a["apart"]) > 1 else None
        out._sure = a["sure"]
        return out


def lay(first: Callable, second: Callable, marks: Sequence[tuple] = (), whole: bool = False) -> Laid:
    """Lays two drawings on each other. A drawing has a `box`, (left, bottom, right, top), and says what is on squares: called with the lower left corner, the
    side of a square and how many aside and up, it gives rows upward of red, green and blue by how much is there, and how much (`Picture`). `marks`: places of the
    first and of the second that are known to be the same. `whole`: all of the one becomes all of the other, however far that pulls it, and nothing goes behind."""
    marks = np.asarray(marks, float).reshape(-1, 2, 2)
    boxes = np.array([first.box, second.box], float)
    put = _Put.found(boxes, marks)
    if put is not None:
        half = [_Moved(d, put, way) for d, way in ((first, .5), (second, -.5))]
        marks = np.stack([put(marks[:, 0], .5), put(marks[:, 1], -.5)], 1)
        boxes = np.array([d.box for d in half], float)
    low, high = boxes[:, :2].min(0), boxes[:, 2:].max(0)
    cell = max(float((high - low).max()), 1e-9) * 1.1 / SQUARES
    low = (low + high) / 2 - SQUARES * cell / 2
    pictures = [np.asarray(d(low, cell, (SQUARES, SQUARES)), np.float32) for d in (half if put is not None else (first, second))]
    # which of the two is taken first makes no difference to what is found: that is settled by what they are
    marks = np.round((marks - low) / cell - .5, 6)
    names = [hashlib.blake2b(p.tobytes(), digest_size=16).digest() + marks[:, k].tobytes() for k, p in enumerate(pictures)]
    turned = names[1] < names[0]
    if turned:
        pictures, names, marks = pictures[::-1], names[::-1], marks[:, ::-1]
    key = b"".join(names) + bytes([whole])
    if key not in _KEPT:
        if len(_KEPT) > 256:
            _KEPT.clear()
        if (numbers := kept.read(key)) is None:
            numbers = _Laying(*map(Side, pictures), marks, whole).laid().numbers()
            kept.write(key, numbers)
        _KEPT[key] = Laid.of_numbers(numbers)
    return _KEPT[key]._as(low, cell, turned, put)


class _Put:
    """The one drawing turned, sized and shifted onto the other, where they don't lie near each other to begin with: a place z, as one number, goes to
    a z + b, and to any share of that way."""

    def __init__(self, a: complex, b: complex):
        self.a, self.b = a, b

    @staticmethod
    def found(boxes: np.ndarray, marks: np.ndarray) -> _Put | None:
        z = lambda p: p[..., 0] + 1j * p[..., 1]  # noqa: E731
        if len(marks) > 1:
            p, q = z(marks[:, 0]), z(marks[:, 1])
            u, v = p - p.mean(), q - q.mean()
            if (much := float(np.abs(u) @ np.abs(u))) > 0:
                a = np.vdot(u, v) / much
                if abs(np.angle(a)) > .6 and np.abs(v - a * u).max() < .5 * np.abs(v).max():
                    return _Put(complex(a), complex(q.mean() - a * p.mean()))
        size = boxes[:, 2:] - boxes[:, :2]
        shared = np.minimum(*boxes[:, 2:]) - np.maximum(*boxes[:, :2])
        if (shared > .15 * size.min(0)).all() or (size <= 0).any():
            return None
        a = float(np.sqrt(np.prod(size[1]) / np.prod(size[0])))
        p, q = z((boxes[:, 2:] + boxes[:, :2]) / 2)
        return _Put(a, complex(q - a * p))

    def __call__(self, places: np.ndarray, share: float) -> np.ndarray:
        a = np.exp(share * np.log(complex(self.a)))
        b = self.b * (share if abs(self.a - 1) < 1e-9 else (a - 1) / (self.a - 1))
        w = a * (places[..., 0] + 1j * places[..., 1]) + b
        return np.stack([w.real, w.imag], -1)


class _Moved:
    """A drawing put elsewhere."""

    def __init__(self, drawing: Callable, put: _Put, share: float):
        self.drawing, self.put, self.share = drawing, put, share
        x0, y0, x1, y1 = drawing.box
        corners = put(np.array([(x0, y0), (x1, y0), (x1, y1), (x0, y1)], float), share)
        self.box = (*corners.min(0), *corners.max(0))

    def __call__(self, low, cell: float, size: tuple[int, int]) -> np.ndarray:
        from scipy import ndimage

        side = cell / abs(self.put.a) ** self.share / 1.5
        x0, y0, x1, y1 = self.drawing.box
        many = int(np.ceil((x1 - x0) / side)) + 4, int(np.ceil((y1 - y0) / side)) + 4
        own = np.asarray(self.drawing((x0 - 2 * side, y0 - 2 * side), side, many))
        y, x = np.mgrid[:size[1], :size[0]] + .5
        p = self.put(np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2), -self.share)
        q = ((p - (x0, y0)) / side + 1.5).T[::-1]
        return np.stack([ndimage.map_coordinates(c, q, order=1) for c in np.moveaxis(own, 2, 0)], 1).reshape(size[1], size[0], 4)


class _Laying:
    """The work of it, all in squares."""

    def __init__(self, a: Side, b: Side, marks: np.ndarray, whole: bool = False):
        self.whole = whole
        self.a, self.b, self.marks, self.size = a, b, marks, (a.size + b.size) / 2
        self.n = n = a.cover.shape[0]
        self.flow = Flow(-.5 - n / 24, n / 48, 54)
        self._ways: dict[float, Way] = {}
        self.pairs = []  # of outlines that go together: two walks and their moves

    def laid(self) -> Laid:
        out = Laid(np.full(2, .5), 1.0, self.flow)
        if not (self.a.lines and self.b.lines):
            raise ValueError("a drawing with nothing in it can't be laid on another")
        if len(self.marks) or not np.array_equal(self.a.rgba, self.b.rgba):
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
        self._ways.clear()

    def _outlines(self) -> None:
        a, b, size = self.a, self.b, self.size
        if len(self.marks):
            self._fit(np.zeros((0, 2)), np.zeros((0, 2)), np.zeros(0), 2.0, .1)
        halfway = lambda w, way: w.moved(self.flow.go(w.p, way / 2))  # noqa: E731
        plain = [[Walk(s, p, size, 96) for p in s.smooth(.07 * size)] for s in (a, b)]  # what is thin comes later
        pairs = [(one, two, go[1]) for one, two in self._partners(*plain)
                 if (go := together(halfway(one, 1), halfway(two, -1), jumps=not self.whole)) is not None]
        if pairs:
            self._fit(*(np.concatenate(x) for x in zip(*(_ends(*p) for p in pairs))), .5, .02)
        walks = [[Walk(s, p, size) for p in s.lines] for s in (a, b)]
        for far, bend, pull in NEARER:
            before, self.pairs = {(id(one), id(two)): moves for one, two, moves in self.pairs}, []
            for one, two in self._partners(*walks):
                for more in FARTHER:
                    p, q = (w.moved(self.flow.go(w.p, way), self._stretched(w.p, way) if before and not self.whole else None) for w, way in ((one, .5), (two, -.5)))
                    through = min((m for m in before.get((id(one), id(two)), ()) if not m.jumps), default=None,
                                  key=lambda m: np.linalg.norm(p.p[m.i] - q.p[m.j]) + 20 * (1 - p.t[m.i] @ q.t[m.j]))
                    if (go := together(p, q, None if self.whole else far * more, through and through[:2], not self.whole)) is not None:
                        self.pairs.append((one, two, go[1]))
                        break
            if not self.pairs:
                break
            ends = [_ends(*p) for p in self.pairs]
            self.outer = [np.concatenate(x) for x in zip(*ends)]
            self._fit(*self.outer, bend, pull)

    def _stretched(self, places: np.ndarray, way: float) -> np.ndarray:
        """By how much a drawing is pulled or pressed at these places after this time, the most in any direction."""
        return _pulled(*((self.flow.go(places + e, way) - self.flow.go(places - e, way)).T / 2 for e in np.eye(2)))

    def _partners(self, ours: list, theirs: list):
        """Which outlines go with which: those that lie on one another and are about as large, the nearest first; and the largest two if they have no other."""
        there = [[(p.mean(0), area(p)) for p in (self.flow.go(w.p, way) for w in them)] for them, way in ((ours, .5), (theirs, -.5))]
        near = []
        for i, (p, x) in enumerate(there[0]):
            for j, (q, y) in enumerate(there[1]):
                if x * y > 0:
                    off, ratio = np.linalg.norm(p - q) / np.sqrt(abs(x) + abs(y)), abs(np.log(x / y))
                    if off < .6 and ratio < 1 or len(ours) == len(theirs) == 1:
                        near.append((off + .3 * ratio, i, j))
        taken, out = (set(), set()), []
        for _, i, j in sorted(near):
            if i not in taken[0] and j not in taken[1]:
                taken[0].add(i), taken[1].add(j)
                out.append((ours[i], theirs[j]))
        if ours and theirs and 0 not in taken[0] and 0 not in taken[1]:
            out.append((ours[0], theirs[0]))
        return out

    def _way(self, time: float) -> Way:
        """The whole way in this time, of the flow as it is now."""
        if time not in self._ways:
            every = EVERY if self.flow.cell < 2 * EVERY else 2 * EVERY
            self._ways[time] = Way(self.flow, time, -every, every, self.n // every + 3)
        return self._ways[time]

    def _halfway(self, k: int = 1) -> list[np.ndarray]:
        """Where the middle of each k x k squares halfway lies in the one drawing and in the other."""
        x = (np.arange(self.n // k) + .5) * k - .5
        return [np.stack([aside + x, up + x[:, None]], -1).reshape(-1, 2) for aside, up in (self._way(time).on(x, x) for time in (-.5, .5))]

    def _seen(self, k: int) -> list[np.ndarray]:
        """The two drawings as they lie halfway, the mean over each k x k squares, by a few places a side."""
        few, out = k // (4 if k > 4 else 2), []
        for s, q in zip((self.a, self.b), self._halfway(few)):
            c = s.seen(q, few).reshape(4, self.n // few, -1)
            while c.shape[1] > self.n // k:
                c = halved(c)
            out.append(np.moveaxis(c, 0, 2))
        return out

    def _inside(self) -> None:
        for level in _painted.LEVELS if self.pairs else ():
            p, way, count = _painted.found(*self._seen(level[0]), level)
            if len(p):
                a, b, w = self.outer
                first, second = self.flow.go(p - way / 2, -.5), self.flow.go(p + way / 2, .5)
                self._fit(np.r_[a, first], np.r_[b, second], np.r_[w[:, None, None] * np.eye(2), count * 8 / self.size ** 2], *NEARER[-1][1:], often=2)

    def _followed(self, lines: list[np.ndarray], time: float, last: bool) -> list[np.ndarray]:
        """Where these lines are after this time. Before the last look at them every second place is followed, in longer steps, and those between go as the places
        beside them do."""
        ends = np.cumsum([len(p) for p in lines])[:-1]
        if last:
            return np.split(self.flow.go(np.concatenate(lines), time), ends)
        few = np.concatenate([p[::2] for p in lines])
        far = np.split(self.flow.go(few, time, stride=2 * STRIDE) - few, np.cumsum([len(p[::2]) for p in lines])[:-1])
        return [p + _between(d, len(p)) for p, d in zip(lines, far)]

    def _last(self) -> None:
        """What is left between the stretches of outline that go together is taken out on small squares, as far as that pulls nothing out of shape."""
        from scipy import ndimage

        n = self.n
        self.flow = self.flow.finer(n / 170, 175, -.5 - n / 85)
        self._ways.clear()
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
        firsts, seconds = zip(*runs)
        add = self.flow.settle(self.flow.go(np.concatenate(firsts), .5), EASE[self.whole])
        for turn in range(OFTEN + 1):
            there = list(zip(self._followed(firsts, .5, turn == OFTEN), self._followed(seconds, -.5, turn == OFTEN)))
            if turn in (0, 2, 4):
                go = [along(a, b, max(10, len(a) // 8)) for a, b in there]
            p = np.concatenate([(a + b[j]) / 2 for (a, b), j in zip(there, go)])
            off = np.concatenate([ndimage.gaussian_filter1d(b[j] - a, 3, axis=0, mode="nearest") for (a, b), j in zip(there, go)])  # what is rough stays so
            t = np.concatenate([np.gradient(b, axis=0)[j] for (_, b), j in zip(there, go)])
            aside = np.abs(off[:, 0] * t[:, 1] - off[:, 1] * t[:, 0]) / np.maximum(np.linalg.norm(t, axis=1), 1e-9)
            if turn < OFTEN:
                add(p, off, 1 / (1 + (0 if self.whole else aside / PULLS[min(turn, len(PULLS) - 1)]) ** 2) * np.ones(len(p)))
        self.left = p, aside
        self._ways.clear()

    # -- what that makes of them -----------------------------------------------------------------------

    def _shapes(self, out: Laid) -> None:
        """The outline both have, the parts only one has, how alike they are and how far from one shape."""
        from scipy import ndimage

        n, out._flow = self.n, self.flow
        covers = [s.seen(q, 1, slice(3, 4))[0].reshape(n, n) for s, q in zip((self.a, self.b), self._halfway())]
        both = np.minimum(*covers)
        for one, two, moves in self.pairs:
            for m in moves:
                for w, jumps, i, k, way in (one, m.jumps & 1, m.i, m.k, .5), (two, m.jumps & 2, m.j, m.l, -.5):
                    if jumps and w.cut[i, k] > 0:
                        both = np.minimum(both, 1 - _cut(self.flow.go(w.fine(i - k, k, 1), way), n))
        parts, many = ndimage.label(both > .5)
        if many > 1:  # two parts that have nothing to do with each other may still cross: such an island isn't what both show
            pieces, count = ndimage.label(np.maximum(*covers) > .5)
            large, whole = np.bincount(parts.ravel()), np.bincount(pieces.ravel())
            of = ndimage.maximum(pieces, parts, np.arange(many + 1))
            small = large < np.minimum(.02 * large[1:].max(), .3 * whole[np.asarray(of, int)])
            small[0] = False
            both[small[parts]] = 0
        on = both > .5
        deep = ndimage.distance_transform_edt(on) - ndimage.distance_transform_edt(~on)
        whole = max(int(on.sum()), 1)
        out.outline = [p for p in lines(both) if abs(area(p)) > 1e-4 * whole]
        out.alone, bad = [], np.zeros((n, n))
        hidden = _Hidden(on, deep)
        for of, cover in enumerate(covers):
            rest = (cover > .5) & (deep < 0)
            parts, many = ndimage.label(rest)
            each = np.arange(1, many + 1)
            thick, far = (np.asarray(ndimage.maximum(x, parts, each)) if many else np.zeros(0) for x in (ndimage.distance_transform_edt(rest), -deep))
            many = np.bincount(parts.ravel(), minlength=many + 1)[1:]
            boxes = ndimage.find_objects(parts)
            for q in np.nonzero((thick >= THICK) | (far >= 2 * THICK) & (many >= 2 * THICK ** 2))[0] + 1 if on.any() else ():
                bad[boxes[q - 1]] += parts[boxes[q - 1]] == q
                out.alone.append(self._part(of, parts, q, boxes[q - 1], deep, hidden, whole))
        out.alone.sort(key=lambda p: -p.size)
        # out of shape
        k = 8
        x, there = np.arange(n // k) * float(k) + (k - 1) / 2, on[k // 2::k, k // 2::k]
        worst = np.maximum(*(_pulled(*((w.on(x + a, x + b) - w.on(x - a, x - b)) / 2 + np.array((a, b))[:, None, None] for a, b in ((1, 0), (0, 1))))
                             for w in map(self._way, (-.5, .5))))
        bad += np.repeat(np.repeat(there * np.clip(worst / SHAPE - 1, 0, 1), k, 0), k, 1)
        if len(self.marks):  # what is known to be the same and isn't
            p, q = self.flow.go(self.marks[:, 0], .5), self.flow.go(self.marks[:, 1], -.5)
            for (x, y), off in zip(np.clip(np.round((p + q) / 2).astype(int), 0, n - 1), np.linalg.norm(p - q, axis=1)):
                bad[y, x] += off ** 2 if off > .05 * self.size else 0
        if not on.any():
            bad += np.maximum(*covers) + 1e-3
        wide = smoothed(bad, .06 * self.size)
        where = np.array(np.unravel_index(wide.argmax(), wide.shape)[::-1], float) if bad.any() else None
        out.apart = float(min(1, bad.sum() / (whole + bad.sum()))) if on.any() else 1.0, where
        # how sure
        k = 4
        sure = _painted.alike(*self._seen(k), k)
        if hasattr(self, "left"):
            p, aside = self.left
            line = np.zeros((n // k, n // k))
            x, y = np.clip(np.round((p - 1.5) / k).astype(int), 0, n // k - 1).T
            line[y, x] = np.exp(-(aside / 2) ** 2)
            sure = np.maximum(sure, np.minimum(1, 1.5 * ndimage.gaussian_filter(ndimage.maximum_filter(line, 5), 1.5)))
        out._sure = sure * np.repeat(np.repeat(np.clip(2.5 - worst / SHAPE, 0, 1), 2, 0), 2, 1) * (deep[k // 2::k, k // 2::k] > -k)

    def _part(self, of: int, parts: np.ndarray, q: int, box: tuple, deep: np.ndarray, hidden: _Hidden, whole: int) -> Alone:
        from scipy import ndimage

        low = np.array([max(b.start - 4, 0) for b in box])  # only round it
        part = parts[tuple(slice(a, b.stop + 4) for a, b in zip(low, box))] == q
        found = [p + low[::-1] for p in lines(ndimage.gaussian_filter(part.astype(float), .6)) or lines(part.astype(float))]
        found.sort(key=lambda p: -area(p))
        line, holes = found[0], [p for p in found[1:] if area(p) < -THICK]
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
        if at(deep, root[None])[0] < 2:  # inside what hides it, where that is nearest
            x, y = hidden.deepest
            root = hidden.deepest[:, ((x - root[0]) ** 2 + (y - root[1]) ** 2).argmin()] if len(x) else root
        away, small = hidden.way((np.argwhere(part) + low)[:, ::-1].astype(float), root, self.size)
        back = -.5 if of == 0 else .5
        line, edge, *holes = np.split(self.flow.go(np.concatenate([line, edge, *holes]), back), np.cumsum([len(line), len(edge), *map(len, holes)])[:-1])
        return Alone(of, line, edge, holes, away, small, root, float(part.sum()) / whole)


class _Hidden:
    """The shortest way for a part to go out of sight behind what both drawings show. All ways are looked at together."""

    def __init__(self, on: np.ndarray, deep: np.ndarray, k: int = 4):
        n = on.shape[0] // k
        self.k, self.n = k, n
        self.deepest = np.argwhere(deep >= min(3, deep.max()))[:, ::-1].T.astype(float)
        self._on = np.fft.rfft2(on.reshape(n, k, n, k).min((1, 3)), (2 * n, 2 * n))  # only what is hidden wholly
        self._aside = np.fft.fftfreq(2 * n, 1 / (2 * n))
        self._far = np.hypot(self._aside[:, None], self._aside[None])

    def way(self, places: np.ndarray, root: np.ndarray, size: float) -> tuple[np.ndarray, float]:
        """`size`: of the drawings, for a part is rather made smaller than sent far; and rather sent where it is hidden from the first than across a gap."""
        n, k, best = self.n, self.k, (np.inf, np.zeros(2), 1.0)
        half = np.round(np.stack(np.meshgrid(self._aside, self._aside, indexing="ij")) / 2).astype(int)
        for small in SMALLER:
            if (1 - small) * size >= best[0]:  # it can only get dearer
                break
            x, y = np.clip((root + small * (places - root)) / k, 0, n - 1).astype(int).T
            p = np.bincount(y * n + x, minlength=n * n).reshape(n, n) / len(places)
            seen = 1 - np.fft.irfft2(self._on * np.conj(np.fft.rfft2(p, (2 * n, 2 * n))), (2 * n, 2 * n))
            cost = self._far * k * (1 + 2 * seen[half[0], half[1]]) + (1 - small) * size + 100 * size * np.maximum(seen * len(places) - SEEN, 0) / len(places)
            r, c = np.unravel_index(cost.argmin(), cost.shape)
            if cost[r, c] < best[0]:
                best = cost[r, c], np.array([self._aside[c], self._aside[r]]) * k, small
        return best[1:]


def _between(few: np.ndarray, many: int) -> np.ndarray:
    """So many rows, of which these are every second one, smooth between them."""
    out, step = np.empty((many, few.shape[1])), few[-1:] - few[-2:-1]
    out[::2] = few
    p = np.vstack([2 * few[:1] - few[1:2], few, few[-1:] + step, few[-1:] + 2 * step])  # straight on past its ends
    out[1::2] = ((9 * (p[1:-2] + p[2:-1]) - p[:-3] - p[3:]) / 16)[:many // 2]
    return out


def _pulled(aside: np.ndarray, up: np.ndarray) -> np.ndarray:
    """By how much a square that becomes this is pulled or pressed, the most in any direction. The two of it: where a step aside and a step up go."""
    a, b = (aside ** 2).sum(0) + (up ** 2).sum(0), 2 * np.abs(aside[0] * up[1] - aside[1] * up[0])
    p, q = np.sqrt(a + b), np.sqrt(np.maximum(a - b, 0))  # the sum and the difference of the longest and the shortest
    return np.maximum((p + q) / 2, 2 / np.maximum(p - q, 2e-3))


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


def _as(self: Laid, low: np.ndarray, cell: float, turned: bool, put_: _Put | None) -> Laid:
    """The same, found on squares, as it lies in the plane."""
    put, long = lambda p: low + (p + .5) * cell, lambda v: v * cell
    out = Laid(low, cell, self._flow)
    out.turned, out._put, out._sure = turned, put_, self._sure
    own = lambda p, of: put(p) if put_ is None else put_(put(p), .5 if of else -.5)  # noqa: E731  (in its own drawing)
    out.outline = [put(p) for p in self.outline]
    for p in self.alone:
        of = p.of ^ turned
        out.alone.append(Alone(of, own(p.line, of), own(p.edge, of), [own(h, of) for h in p.holes], long(p.away), p.small, put(p.root), p.size))
    out.apart = self.apart[0], None if self.apart[1] is None else put(self.apart[1])
    return out


Laid._as = _as
