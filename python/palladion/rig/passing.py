"""How one drawing of a part goes over into another, where a figure is halfway from the stance of the one to that of the other.

What is asked for is one thing (`going_over`): two drawings as they lie there, each bent by its own way, and back come two ways of bending, by which each goes to where the other has the
same places, and how well that does. How these are found is another matter (`meets.met` for now): whatever finds them better goes in here."""

from __future__ import annotations

from functools import cache
from hashlib import blake2b
from pathlib import Path
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion.core import ImagePaint
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.paint.node import _through
from palladion.results import by_content

from .bend import Bendable, Marks, _piece
from .light import covered
from .meets import Lies, Painted, Smooth, Toward, _colour, _picture, _squares, met, toward
from .parts import all_along
from .reads import now
from .sheet import spread
from .skin import Together
from .twins import Along, beside, pairs


class Side(NamedTuple):
    """A drawing where it is to go over into another: `way` bends it, there by `moved`, and `shows` is what it is of, back to front, each path with its outline as it was drawn."""

    way: object
    moved: np.ndarray
    shows: Sequence[tuple[object, Bendable]]


class Over(NamedTuple):
    """How two drawings go over into one another: the way of each to where the other has the same places, how sure it is of what is painted inside them that these are the same,
    0 to 1, how far apart they still have that of the marks both show which they miss by most, as a share of their size, and how much of them has no place in the other however the way goes, and where that lies: too much of it is a drawing that is missing between them. `round`: how
    much farther round, to the right, the first has what is the same than the second, as on a body that is round between the edges of the drawing: by so much it has turned between them.
    `twins`: what both draw by itself on the rest, a button, a lapel, a belt (`twins.pairs`): by its number in the first and in the second, how it goes to its like."""

    one: Toward
    other: Toward
    sure: float
    missed: float
    apart: float
    where: tuple[float, float] | None
    round: float = 0.0
    twins: tuple[dict[int, Toward], dict[int, Toward]] = ({}, {})

    @property
    def lasts(self) -> float:
        """How much of its time the paint of the one may take to go over into the other's, 0 where the two are to change at once."""
        few, many = MISSES
        return min(max((many - self.missed) / (many - few), 0.0), 1.0) if self.sure >= SURE else 0.0


def going_over(a: Side, b: Side, same: Sequence[tuple] = ()) -> Over:
    """The ways by which each of the two goes toward the other. `same`: places of both, as they lie there, that are known to be one.

    It takes some seconds to find, so what is found is kept, in this run and in the project's cache for the next one, by all that it follows from (`_all_of`)."""
    laid = [[Laid(h, shape) for h, shape in s.shows] for s in (a, b)]
    key = _all_of((a, b), laid, same)
    if key not in _FOUND:
        _FOUND[key] = by_content("ways-over", key, lambda: _find((a, b), laid, same))
        while len(_FOUND) > 200:
            del _FOUND[next(iter(_FOUND))]
    (one, two), sure, missed, apart, where, turned, twins = _FOUND[key]
    one, two = _as_way(one, b.way), _as_way(two, a.way)
    return Over(one, two, sure, missed, apart, where, turned, tuple({n: _twin(its, whole) for n, *its in them} for them, whole in zip(twins, (one, two))))


#: How far out of shape the worst of two drawings may be pulled where they change places, a logarithm, and how far their marks may miss one another, of their size, before another way is tried.
TORN, MISSED = 1.15, .012

#: How sure it has to be that two drawings show the same for the paint of the one to go over into the other's; else both would be seen at once, and the one takes the other's place.
SURE = .45
#: How far from one another two drawings of one thing, a button, a belt, may be where they change places, as a share of how wide the drawings are.
LIKE = .5
#: And how far apart, of their size, the two may have any one of what is marked in both, an eye, for the paint of the one to go over into the other's: with more there would be two of it to
#: see. Up to the first it takes its time, from there on less and less, and from the second on it is done at once.
MISSES = .02, .04

_FOUND: dict[str, tuple] = {}  # what has been found in this run


@cache
def _made_by() -> bytes:
    """A digest of the code that finds them, so that what an older one found isn't taken for its own."""
    from palladion.morph import laid

    from . import light, meets, twins

    out = blake2b()
    for file in sorted([Path(__file__), Path(light.__file__), Path(meets.__file__), Path(twins.__file__), *Path(laid.__file__).parent.glob("*.py")]):
        out.update(file.read_bytes())
    return out.digest()


def _all_of(sides: Sequence[Side], laid: Sequence, same: Sequence[tuple]) -> str:
    """The name of all that the way from one drawing to another follows from: the code, how each of them lies there, its outlines with their colours and widths, and its pictures and where these lie."""
    out = blake2b(_made_by() + np.asarray(same, float).tobytes())
    for side, them in zip(sides, laid):
        out.update(repr((len(them), len(side.way))).encode() + np.asarray(side.moved, float).tobytes())
        for p in them:
            few = p.shape.points[:: max(1, len(p.shape.points) // 64)]
            for a in (p.shape.verbs, p.shape.points, np.round(side.way.weights(few), 9), *p.by):
                out.update(np.ascontiguousarray(a).tobytes())
            out.update(repr((_colour(p.h, "fill"), _colour(p.h, "stroke"), p.inside)).encode())
            if p.use is not None:
                out.update(repr((p.use.node.pixels.shape, tuple(map(float, p.use.place)))).encode() + np.ascontiguousarray(p.use.node.pixels).tobytes())
    return out.hexdigest()


def _find(sides: Sequence[Side], laid: Sequence, same: Sequence[tuple]) -> tuple:
    """The numbers of an `Over`. Where marks are known, the two are laid on each other as they are, the marks saying what goes where, which is right where these go over an
    edge that stays, a face under a hood; and where that tears one of them or misses the marks they are brought together by the marks before, as one brings a sheet over another by a few
    points, which is right where the edge goes with what the marks are on, a face's in profile. The better of the two is kept."""
    best = _Laid(sides, laid, same)
    if len(same) > 1 and (best.torn > TORN or best.missed > MISSED):
        best = min(best, _Laid(sides, laid, same, first=True), key=lambda f: (f.missed > MISSES[1], f.torn + 8 * f.off + 1 - f.sure))
    apart, where = best.met.apart
    return tuple(map(_numbers, best.ways)), best.sure, best.missed, float(apart), None if where is None else tuple(np.asarray(where, float).ravel()[:2].tolist()), best.round, best.twins


class _Laid:
    """Two drawings laid on each other, `first`: after their marks were brought together. `ways`: how each goes to the other; `torn`: how far the worst two hundredth of what is painted
    is pulled out of shape halfway, a logarithm; `twins`: what both draw by itself, which goes from the one to the other by itself, and the rest is laid on the rest without it; `missed`: how far apart the two have the mark there that they miss by most, as a share of the drawing's size, and `off`: in the mean of all; `sure`: how much of the paint agrees."""

    def __init__(self, sides: Sequence[Side], laid: Sequence, same: Sequence[tuple], first: bool = False):
        plain = lies = [Lies(s.way, np.asarray(s.moved, float), np.eye(2), np.zeros(2), _painted(s, them)) for s, them in zip(sides, laid)]
        marks = np.asarray(same, float).reshape(-1, 2, 2)
        them = [[(l, p.h, p.shape) for p in of] for l, of in zip(plain, laid)]
        wide = max(float(np.ptp(np.concatenate([l.there(shape.points) for l, _, shape in of])[:, 0])) for of in them)
        both = pairs(*them, LIKE * wide)
        self.twins = [(n, *beside(own, its, *plain)) for n, (own, its, _) in both.items()], [(m, *beside(its, own, *plain[::-1])) for own, its, m in both.values()]
        laid = [[p for n, p in enumerate(of) if n not in own] for of, own in zip(laid, (both.keys(), {m for *_, m in both.values()}))]
        self.by: Sequence = (None, None)
        if first:
            self.by = [(Marks({str(i): p for i, p in enumerate(marks[:, k])}, loose=1e-3), marks.mean(1) - marks[:, k]) for k in (0, 1)]
            lies = [l._replace(way=Then(l.way, l.moved, by), moved=np.concatenate([l.moved, moves])) for l, (by, moves) in zip(lies, self.by)]
        self.met = met(*([(l, p) for p in them] for l, them in zip(lies, laid)), () if first else same)
        about = [np.concatenate([shape.points for _, shape in s.shows]) for s in sides]
        self.ways = toward(plain[0], plain[1], self, 1, about[0]), toward(plain[1], plain[0], self, -1, about[1])
        size = float(np.ptp(np.concatenate([l.there(p) for l, p in zip(plain, about)]), axis=0).max())
        torn, sure, turned, seen = [], [], [], [_Round(l.paint, *_squares(p)) for l, p in zip(plain, about)]
        for k, (l, way) in enumerate(zip(plain, self.ways)):
            low, cell, many = _squares(about[k])
            x, y = np.meshgrid(low[0] + (np.arange(many[0]) + .5) * cell, low[1] + (np.arange(many[1]) + .5) * cell)
            p = np.stack([x, y], -1).reshape(-1, 2)
            on = l.paint(p) > .5
            if not on.any():
                continue
            own, others = way.halfway
            to = (p + l.way.weights(p) @ own + way.weights(p) @ others).reshape(many[1], many[0], 2)
            (ay, ax), (by, bx) = np.gradient(to[..., 0], cell), np.gradient(to[..., 1], cell)
            pulled = np.linalg.svd(np.stack([ax, ay, bx, by], -1).reshape(-1, 2, 2)[on], compute_uv=False)
            torn.append(np.percentile(np.abs(np.log(np.maximum(pulled, 1e-3))).max(1), 99.5))
            alike = self.met.laid.sure(lies[k].there(p[on]), k)
            sure.append(alike.mean())
            by = (seen[k](p[on]) - seen[1 - k](way.same(p[on])))[alike > .5]
            turned.append((1 - 2 * k) * by[np.isfinite(by)])
        self.torn, self.sure = max(torn, default=0.0), float(np.mean(sure)) if sure else 0.0
        turned = np.concatenate(turned) if turned else np.zeros(0)
        self.round = float(np.median(turned)) if len(turned) else 0.0
        off = np.linalg.norm(self.half(marks[:, 0], 1) - self.half(marks[:, 1], -1), axis=1) / size if len(marks) else np.zeros(1)
        self.missed, self.off = float(off.max()), float(off.mean())

    def half(self, places: np.ndarray, way: int) -> np.ndarray:
        """Where the two have these where they change places."""
        by = self.by[0 if way > 0 else 1]
        return self.met.half(places if by is None else by[0].bent(places, by[1]), way)


class _Round:
    """How far round the places of a drawing are to the right, as on a body that is round from its left edge to its right one at each height; no number where nothing is painted."""

    def __init__(self, paint: Callable, low: np.ndarray, cell: float, size: np.ndarray):
        x, y = np.meshgrid(low[0] + (np.arange(size[0]) + .5) * cell, low[1] + (np.arange(size[1]) + .5) * cell)
        on = np.pad(paint(np.stack([x, y], -1).reshape(-1, 2)).reshape(size[1], size[0]) > .5, ((0, 0), (1, 1)))
        at = np.arange(on.shape[1])
        first = np.maximum.accumulate(np.where(on & ~np.roll(on, 1, 1), at, 0), 1)
        last = np.minimum.accumulate(np.where(on & ~np.roll(on, -1, 1), at, on.shape[1])[:, ::-1], 1)[:, ::-1]
        self.low, self.cell = low, cell
        self.by = np.where(on, np.arcsin(np.clip((2 * at - first - last) / (last - first + 1), -1, 1)), np.nan)[:, 1:-1]

    def __call__(self, places: np.ndarray) -> np.ndarray:
        x, y = np.floor((places - self.low) / self.cell).astype(int).T
        inside = (x >= 0) & (y >= 0) & (x < self.by.shape[1]) & (y < self.by.shape[0])
        return np.where(inside, self.by[np.where(inside, y, 0), np.where(inside, x, 0)], np.nan)


class Then:
    """A way of bending, and after it, as it lies there, a map by marks."""

    def __init__(self, way, moved: np.ndarray, marks: Marks):
        self.way, self.moved, self.marks = way, moved, marks

    def __len__(self) -> int:
        return len(self.way) + len(self.marks)

    def weights(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        w = self.way.weights(p)
        return np.c_[w, self.marks.weights(p + w @ self.moved)]

    def slopes(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        s = self.way.slopes(p)
        j = np.eye(2) + s @ self.moved  # n x along x and along y x where that goes
        return np.concatenate([s, j @ self.marks.slopes(p + self.way.weights(p) @ self.moved)], axis=2)


def _numbers(w: Toward) -> tuple:
    return tuple((s.low, s.cell, np.stack(s._by, -1)) for s in (w.across, w.rest, w.off)), w.A, w.b, w.M, w.t, *w.halfway


def _twin(numbers: Sequence, whole: Toward) -> Toward:
    """The way of what goes to its like by itself, where the rest of the drawing goes by `whole`."""
    line, across, left = numbers
    out = Toward(Along(line, across), np.eye(2), np.zeros(2), Along(line, left), whole.other, whole.M, whole.t, np.zeros((0, 2)), np.zeros((0, 2)))
    out.halfway = whole.halfway
    return out


def _as_way(numbers: tuple, other) -> Toward:
    """The way again, toward a drawing that bends by `other`."""
    smooth, A, b, M, t, own, others = numbers
    across, rest, off = (Smooth.told(*s) for s in smooth)
    out = Toward(across, A, b, rest, other, M, t, own, np.zeros((0, 2)))
    out.off, out.halfway = off, (own, others)
    return out


def _painted(side: Side, them: Sequence["Laid"]) -> Callable:
    """How much is painted at places of a drawing."""
    from scipy import ndimage

    as_drawn = Lies(side.way, np.zeros_like(side.moved, float), np.eye(2), np.zeros(2))
    low, cell, size = _squares(np.concatenate([p.shape.points for p in them]))
    much = _picture([(as_drawn, p) for p in them], low, cell, size)[..., 3]
    return lambda points: ndimage.map_coordinates(much, ((np.asarray(points, float) - low) / cell - .5).T[::-1], order=1, mode="constant")


class Laid(Painted):
    """A path as it is painted; what is an outline with a picture laid in has the picture's colours within that outline."""

    def __init__(self, h, shape, by: tuple | None = None):
        super().__init__(h, shape, by)
        self.inside = False
        use = h.node.fill_paint
        if self.use is None and use is not None and isinstance(use.node, ImagePaint) and use.unit in ("box", "user") and use.node.pixels is not None:
            place = use.placed(h.node)
            if use.unit == "box":
                x0, y0, x1, y1 = _box(self.by, shape)
                box = x1 - x0, 0.0, 0.0, y1 - y0, x0, y0
                place = box if place is None else _through(box, place)
            try:
                own = _own(use.node)
                self.use, self.inside = _Use(use.node, tuple(map(float, own if place is None else _through(place, own)))), True
            except (DiagnosticError, TypeError, ValueError):  # it lies by a value: only the outline tells
                pass

    def on(self, lies, places, low, cell, size):
        out = super().on(lies, places, low, cell, size)
        if not self.inside:
            return out
        points = self._goes(lies)
        much = covered([(self.shape.verbs, points)], (*low, *(low + size * cell)), (int(size[1]), int(size[0])))[::-1, :, None]
        return out / np.maximum(out[..., 3:], 1e-6) * much * (out[..., 3:] > 1e-3)


class _Use(NamedTuple):
    node: object
    place: tuple


def _own(paint) -> tuple:
    """Where a picture's own square lies before its use's place, by what moves the paint itself."""
    angle = paint.base("angle")
    x, y, w, h, turn = map(float, now([*paint.base("translation")[:2], *paint.base("scale")[:2], angle[0] if isinstance(angle, tuple) else angle], "where a picture lies"))
    c, s = np.cos(turn), np.sin(turn)
    return w * c, w * s, -h * s, h * c, x, y


def _box(by: tuple, shape) -> tuple:
    """The box of an outline as it was drawn, in the path's own coordinates, which is where a picture without a size of its own lies."""
    p = (all_along(shape.verbs, shape.points) - by[1]) @ np.linalg.inv(by[0]).T
    return *p.min(0), *p.max(0)


class Joined(Together):
    """A drawing's own way of bending with those by which it goes toward others. `poses`: some values of all of it, by which outlines are cut and a net is made."""

    def __init__(self, own, towards: Sequence[Toward], own_poses: Sequence[np.ndarray], there: Sequence[tuple[np.ndarray, np.ndarray]]):
        super().__init__((own, *towards))
        self.own = own
        rest = [np.zeros((len(w), 2)) for w in self.ways]
        self._poses = [np.concatenate([np.asarray(p, float), *rest[1:]]) for p in own_poses]
        for k, (mine, theirs) in enumerate(there, 1):  # as it is where the two change places, and all the way there
            for much in (.5, 1.0):
                to = np.concatenate([much * np.eye(2), much * np.asarray(theirs, float) @ self.ways[k].M.T])
                self._poses.append(np.concatenate([(1 - much) * np.asarray(mine, float), *(to if i == k else r for i, r in enumerate(rest[1:], 1))]))

    @property
    def crossing(self):
        return getattr(self.own, "crossing", None)

    def poses(self) -> list[np.ndarray]:
        return self._poses


class Mixture:
    """The way of drawings that have the same points, each bent by its own way: `goes`, how far places of the first go to where each of the others has them,
    and `ways`, how each is bent. What lies on the drawing, its light and its grain, goes by it."""

    def __init__(self, places: np.ndarray, goes: Sequence[np.ndarray], ways: Sequence):
        some = spread(places, 96)
        self.marks, self.goes, self.ways = Marks({str(i): places[i] for i in some}, loose=1e-3), [g[some] for g in goes], tuple(ways)

    def __len__(self) -> int:
        return 2 * len(self.goes) + sum(map(len, self.ways))

    def weights(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        goes = [np.zeros_like(p), *(self.marks.weights(p) @ g for g in self.goes)]
        return np.concatenate(goes[1:] + [w.weights(p + g) for g, w in zip(goes, self.ways)], axis=1)

    def slopes(self, points) -> np.ndarray:
        p, h = np.asarray(points, float).reshape(-1, 2), 1e-4 * self.marks.spread
        return np.stack([(self.weights(p + e) - self.weights(p - e)) / (2 * h) for e in (np.array([h, 0]), np.array([0, h]))], axis=1)

    def poses(self) -> list[np.ndarray]:
        out, at = [], 2 * len(self.goes)
        for k in range(len(self.goes)):
            out.append(np.zeros((len(self), 2)))
            out[-1][2 * k, 0] = out[-1][2 * k + 1, 1] = 1
        for w in self.ways:
            for p in w.poses() if hasattr(w, "poses") else ():
                out.append(np.zeros((len(self), 2)))
                out[-1][at:at + len(w)] = p
            at += len(w)
        return out


def cut(curves: np.ndarray, pieces: int = 6) -> np.ndarray:
    """Each cubic (n x 4 x 2) as so many that are the same curve: enough to bend."""
    k = np.arange(pieces) / pieces
    n = len(curves)
    return _piece(np.repeat(curves, pieces, axis=0), np.tile(k, n), np.tile(k + 1 / pieces, n))


def as_outline(curves: Sequence[np.ndarray], closed: Sequence[bool]) -> tuple[np.ndarray, np.ndarray]:
    """Outlines of cubics as verbs and points."""
    V = fb.PathVerb
    verbs = np.concatenate([np.r_[V.MoveTo, np.full(len(c), V.CubicTo), [V.Close] * bool(shut)] for c, shut in zip(curves, closed)]).astype(np.uint8)
    return verbs, np.concatenate([np.concatenate([c[:1, 0], c[:, 1:].reshape(-1, 2)]) for c in curves])


__all__ = ["Joined", "Mixture", "Over", "Side", "as_outline", "cut", "going_over"]
