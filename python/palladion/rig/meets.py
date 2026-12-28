"""Two drawings that change places have each place of the one where the other has the same.

**Nobody says which places those are: they are found** (`met`). Both drawings are bent to how they stand where they change places and laid on each other
(`morph.laid`): what is alike lies on what is alike, an outline, a nose, an ear, a lock of hair, and what has nothing like it in the other pulls nothing. The hair is
laid on the hair and the head on the head, for the one slides over the other as they turn.

**From there each place of the one drawing is a place of the other** (`Toward`), and near the change a drawing goes toward the one beside it: each of its
places to where that has its own, by half of the way when they change. So the two are one shape there, turned, nodded or tilted however they are, and what
hangs as late as it is, and all that is left to do is to go over from the paint of the one to that of the other (`turnaround.Head`)."""

from __future__ import annotations

import contextlib
import math
import zlib
from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.morph.laid import Laid, lay

from .light import covered
from .parts import all_along
from .reads import as_it_begins, now
from .sheet import _picture as picture_of

#: How many squares a picture of them has along its longer side when it is asked what of the one is behind the other.
SQUARES = 128
#: At how many places each way the way back from where a drawing lies is begun.
TRIED = 72
#: How many squares the way from a drawing to the other is told on: the two agree to a fraction of a pixel.
TOLD = 170
#: How much of what lies behind a head may be seen past the other view, and how small it gets at the least so that no more is.
SHOWS, LEAST = .003, .4
#: How many times as long as wide a stiff thing is, a pair of glasses, that is seen to be aslant.
LONG = 1.5
#: How much a thing covers of what lies behind it at the least, or it is not seen.
THIN = .02


class Smooth:
    """Numbers that change smoothly over the plane, told in squares of the side `cell` from `low` on, rows upward: rows x columns x how many."""

    def __init__(self, low: np.ndarray, cell: float, values: np.ndarray):
        from scipy import ndimage

        self.low, self.cell = np.asarray(low, float), float(cell)
        self._by = [ndimage.spline_filter(v, order=3, mode="nearest") for v in np.moveaxis(values, -1, 0)]

    @classmethod
    def told(cls, low: np.ndarray, cell: float, by: np.ndarray) -> "Smooth":
        """One of the numbers that another keeps, `by` its `_by` side by side."""
        out = object.__new__(cls)
        out.low, out.cell, out._by = np.asarray(low, float), float(cell), list(np.ascontiguousarray(np.moveaxis(by, -1, 0)))
        return out

    def __call__(self, points) -> np.ndarray:
        from scipy import ndimage

        at = ((np.asarray(points, float).reshape(-1, 2) - self.low) / self.cell - .5).T[::-1]
        return np.stack([ndimage.map_coordinates(v, at, order=3, mode="nearest", prefilter=False) for v in self._by], 1)


class Lies(NamedTuple):
    """A drawing as it lies in the head at the turn where its view changes places with another: `way` bends it by `moved`, None not at all, and `M`, `t` take
    it into the head. `paint`: how much is painted at places of it, for one that is folded where it bends, which then has more than one place there."""

    way: object
    moved: np.ndarray
    M: np.ndarray
    t: np.ndarray
    paint: Callable | None = None

    def there(self, points) -> np.ndarray:
        return (points + self.way.weights(points) @ self.moved) @ self.M.T + self.t

    def _comes_from(self, low: np.ndarray, high: np.ndarray, at_least: float) -> float:
        """How far round a box the places are drawn that lie in it: as far as nothing within that is moved farther."""
        for _ in range(8):
            many = np.stack(np.meshgrid(*(np.linspace(a - at_least, b + at_least, 9) for a, b in zip(low, high))), -1).reshape(-1, 2)
            if (far := float(np.linalg.norm(self.way.weights(many) @ self.moved, axis=1).max())) <= at_least:
                break
            at_least = 1.1 * far
        return at_least

    def back(self, places: np.ndarray, often: int = 7) -> tuple[np.ndarray, np.ndarray]:
        """The places of the drawing that lie there, or as near to there as any does, and how far they are off. A form that turns away presses what is near
        its edge nearly flat, so it is begun at the nearest of many places of the drawing, and no step is taken that leads farther off."""
        from scipy.spatial import cKDTree

        z = (places - self.t) @ np.linalg.inv(self.M).T
        low, high = z.min(0), z.max(0)
        size = float((high - low).max())
        round_ = self._comes_from(low, high, .2 * size)
        size = max(size, float((high - low).max() + 2 * round_) / 1.4)  # of what little lies far from where it is drawn, by how far that is
        many = np.stack(np.meshgrid(*(np.linspace(a - round_, b + round_, TRIED) for a, b in zip(low, high))), -1).reshape(-1, 2)
        goes = many + self.way.weights(many) @ self.moved
        far, which = cKDTree(goes).query(z)
        p = many[which]
        if self.paint is not None and (on := self.paint(many) > .3).any():
            near, which = cKDTree(goes[on]).query(z)
            p = np.where((near < far + 1.5 * 1.4 * size / TRIED)[:, None], many[on][which], p)
        off = z - p - self.way.weights(p) @ self.moved
        on, much = np.arange(len(p)), np.ones(len(p))  # what is not there yet, and how much of a step it takes
        for _ in range(often):
            j = np.eye(2) + self.way.slopes(p[on]) @ self.moved  # n x along x and along y x where that goes
            (a, b), (c, d) = (j[:, 0, 0], j[:, 0, 1]), (j[:, 1, 0], j[:, 1, 1])
            xx, xy, yy, (rx, ry) = a * a + b * b + 1e-3, a * c + b * d, c * c + d * d + 1e-3, off[on].T
            x, y = a * rx + b * ry, c * rx + d * ry
            step = np.stack([yy * x - xy * y, xx * y - xy * x], 1) / (xx * yy - xy * xy)[:, None] * much[on, None]
            step *= np.minimum(1, .1 * size / np.maximum(np.hypot(*step.T), 1e-12))[:, None]
            to = p[on] + step
            left = z[on] - to - self.way.weights(to) @ self.moved
            nearer = np.hypot(*left.T) < np.hypot(*off[on].T)
            p[on[nearer]], off[on[nearer]] = to[nearer], left[nearer]
            much[on] = np.where(nearer, 1, much[on] / 3)
            on = on[np.hypot(*off[on].T) > 1e-4 * size]
            if not len(on):
                break
        return p, off


class Toward:
    """The way of bending that takes a drawing to where the view beside it has the same places. `across`: how far each place is from the other's that is the
    same, after `A`, `b`; `other`: how that one bends, whose places `M`, `t` take to this one's; `rest`: what is left between the two where they change. Its
    values are how much of it there is, aside and up, and the other's own so much of them."""

    def __init__(self, across: Smooth, A: np.ndarray, b: np.ndarray, rest: Smooth, other, M: np.ndarray, t: np.ndarray, own: np.ndarray, others: np.ndarray):
        self.across, self.A, self.b, self.rest, self.other, self.M, self.t = across, A, b, rest, other, M, t
        self.off: Smooth | None = None  # how far each place is from any that the other drawing has there
        self.opened = slice(0), 1.0  # which of the other's values open its mouth, and how much of those it has beside the rest (`view.View.opens_by`)
        self.alike: dict[int, tuple] = {}  # for the paths, by their numbers, that go into their like: which places of the other drawing are the same (`_found`)
        self.alone: dict = {}  # how far off those are that are drawn by themselves and go somewhere of their own (`twins.onto`)
        self.goes: set[int] = set()  # those of them that are gone where the two change, a lock back to its root
        self.ear = None  # what of the drawing goes behind the rest (`edge.Ear`), and how what is no painting goes there
        self.flat: Toward | None = None
        #: Where the two change places, half of the way: what is left of the drawing's own values, and these.
        self.halfway = own / 2, np.concatenate([np.eye(2) / 2, others @ M.T / 2])

    def __deepcopy__(self, memo) -> "Toward":
        return self  # it never changes

    def __len__(self) -> int:
        return 2 + len(self.other)

    def moves(self, much, values: Sequence[tuple]) -> list[tuple]:
        (a, b), (c, d) = self.M.tolist()
        return [(much, 0.0), (0.0, much), *((much * (a * x + b * y), much * (c * x + d * y)) for x, y in values)]

    def rows(self, verbs, points: np.ndarray, whole: bool, nth: int) -> np.ndarray:
        """The weights of the points of an outline, the `nth` of what is drawn. `whole`: it is a drawing by itself that lies under the rest of the head."""
        if self.ear is not None and whole and self.ear.holds(points):
            return self.weights(self.ear.out(points))
        if nth in self.alike:
            return self.at(points, *self.alike[nth])
        if nth in self.alone:
            out = self.weights(points)  # a handle's by where it is, as how far off it is was found
            out[:, :2] += 2 * self.alone[nth]  # it is all there when the two are halfway
            return out
        # Where an ear begins the way breaks, so a handle goes by where it is itself and not by the slope at its end.
        return rows(verbs, points, self) if self.ear is None else self.flat.weights(points)

    def same(self, points) -> np.ndarray:
        """The places of the other drawing."""
        return points @ self.A.T + self.b + self.across(points)

    def weights(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        return self.at(p, self.same(p), self.rest(p))

    def put(self, nth: int, its: Lies, other: Lies, to: np.ndarray, same: np.ndarray) -> None:
        """Has the `nth` path of the drawing go into another of the other one, whose places are `to` in the head then and `same` as that is drawn. As it goes by how that
        one bends there, the two are one however the head is held."""
        self.alike[nth] = same, (to - other.there(same)) @ np.linalg.inv(its.M).T

    def comes(self, nth: int, points: np.ndarray, its: Lies, other: Lies, to: np.ndarray, between: Met, way: int) -> None:
        """Has the `nth` path, which has these `points`, be at the places `to` of the head where the two change, whatever the other drawing has there."""
        self.alike[nth] = _found(its, other, 2 * to - its.there(points))  # half of the way is gone then

    def at(self, points: np.ndarray, same: np.ndarray, left: np.ndarray) -> np.ndarray:
        """The weights of points of which it is known which places of the other are the `same`, and what is `left` between the two (`_found`)."""
        its = self.other.weights(same)
        its[:, self.opened[0]] *= self.opened[1]
        return np.c_[same @ self.M.T + self.t + left - points, its]

    def slopes(self, points) -> np.ndarray:
        return _slopes(self, points, 1e-3 * self.across.cell)


class Returning:
    """The way of bending by which hair that one view alone has goes back onto the head, before a view comes that has none. A place that lies fast on the head goes
    with its skin, however that is turned, and the hair by itself goes another way. So it leaves its own way as it goes there, and takes that of the skin of both
    views, `mine` and `its`, each a `Toward` to the place it comes to. Its values are how much of it there is, aside and up, and so much of its own, of those of the
    one skin and of the other's."""

    ear = flat = None

    def __init__(self, own: Lies, mine: Toward, its: Toward, skins: Sequence[Lies]):
        self.own, self.mine, self.its, self.skins = own, mine, its, tuple(skins)
        self.alone: dict[int, tuple] = {}  # of paths that are drawn by themselves, each about a root of its own (`put`)
        self.goes: set[int] = set()
        self.halfway = own.moved / 2, np.concatenate([np.eye(2) / 2, own.moved / 2, mine.halfway[1][2:], its.halfway[1][2:]])

    def __deepcopy__(self, memo) -> "Returning":
        return self  # as a `Toward`

    def __len__(self) -> int:
        return len(self.own.way) + len(self.mine) + len(self.its) - 2

    def _with(self, points: np.ndarray, mine: np.ndarray, its: np.ndarray) -> np.ndarray:
        return np.c_[mine[:, :2] + its[:, :2], -self.own.way.weights(points), mine[:, 2:], its[:, 2:]]

    def weights(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        return self._with(p, self.mine.weights(p), self.its.weights(p))

    def slopes(self, points) -> np.ndarray:
        return _slopes(self, points, 1e-3 * self.mine.across.cell)

    def rows(self, verbs, points: np.ndarray, whole: bool, nth: int) -> np.ndarray:
        """As `Toward.rows`."""
        if nth not in self.alone:
            return rows(verbs, points, self)
        mine, its = self.alone[nth]
        return self._with(points, self.mine.at(points, *mine), self.its.at(points, *its))

    def comes(self, nth: int, points: np.ndarray, its: Lies, other: Lies, to: np.ndarray, between: Met, way: int) -> None:
        """As of `Toward`."""
        self.alone[nth] = tuple(_found(its, skin, p) for skin, p in zip(self.skins, _on_both(between, way, to, None)))

    def put(self, nth: int, points: np.ndarray, skins: Sequence[Lies], between: Met, way: int, within: tuple[np.ndarray, float]) -> None:
        """Has the `nth` path of the hair be so much smaller where the two views change, about its root."""
        self.alone[nth] = tuple(_found(self.own, skin, to) for skin, to in zip(skins, _on_both(between, way, between.half(self.own.there(points), way), within)))


def _slopes(way, points, h: float) -> np.ndarray:
    p = np.asarray(points, float).reshape(-1, 2)
    return np.stack([(way.weights(p + e) - way.weights(p - e)) / (2 * h) for e in (np.array([h, 0]), np.array([0, h]))], axis=1)


class Met:
    """Two pictures laid on each other, places of the first with `way` 1 and of the second with -1, all where the drawings lie. `laid`: what only one of them
    shows (`alone`), and how far they are from being one shape (`apart`)."""

    def __init__(self, laid: Laid):
        self.laid, self.alone, self.apart = laid, laid.alone, laid.apart

    @staticmethod
    def _of(way: int) -> int:
        return 0 if way > 0 else 1

    def other(self, places: np.ndarray, way: int) -> np.ndarray:
        """The places of the other picture that are the same."""
        return self.laid.same(places, self._of(way))

    def half(self, places: np.ndarray, way: int) -> np.ndarray:
        """Where the two have these where they change places: in the middle between them."""
        return (places + self.other(places, way)) / 2

    def back(self, places: np.ndarray, way: int) -> np.ndarray:
        """The places of a picture that are there then."""
        p = self.laid.back(places, self._of(way))
        for _ in range(3):
            p = p + places - self.half(p, way)
        return p


class _Shown:
    """What a view shows, as `lay` takes a drawing; `outline`: only where something is, and not how it is painted."""

    def __init__(self, them: Sequence, outline: bool = False):
        p = np.concatenate([lies.there(p.shape.points) for lies, p in them])
        self.them, self.outline, self.box = them, outline, (*p.min(0), *p.max(0))

    def __call__(self, low, cell: float, size) -> np.ndarray:
        out = _picture(self.them, np.asarray(low, float), cell, np.asarray(size))
        return out * (0, 0, 0, 1) if self.outline else out


def met(first: Sequence, second: Sequence, marks: Sequence[tuple] = (), outline: bool = False) -> Met:
    """`first`, `second`: what each view shows, back to front, each a `Lies` and what is `Painted` there; `marks`: places of the one and of the other
    that are known to be the same; `outline`: only where something is counts."""
    return Met(lay(_Shown(first, outline), _Shown(second, outline), marks))


def toward(its: Lies, other: Lies, between: Met, way: int, about: np.ndarray, ear=None, within: tuple[np.ndarray, float] | None = None) -> Toward:
    """How a drawing goes toward another, `way` 1 from the first of the two that were `met`; `about`: places all of it lies between. `ear`: one on the far
    side, which is out of sight where the two change (`edge.Ear`); `within`: about which place it is so much smaller then."""
    out = _toward(its, other, between, way, about, None if ear is None else ear.behind, within)
    if ear is not None:
        out.ear, out.flat = ear, _toward(its, other, between, way, about, ear.flat, within)
    return out


class Whole:
    """How two drawings of one stiff thing meet, or one and what the head does under it (`by`): neither bends, and each is seen there as the mean of the two. `one`, `other`: where the drawings lie there; `drawn`: the same
    points as they were drawn, which says what of the one is what of the other: they are as long, as wide and as aslant."""

    def __init__(self, one: np.ndarray, other: np.ndarray | None = None, drawn: tuple[np.ndarray, np.ndarray] | None = None, by: Callable | None = None):
        if other is None:
            middle = (one.min(0) + one.max(0)) / 2
            self.A, self.b = np.eye(2), np.zeros(2) if by is None else by(middle[None])[0] - middle
            return
        onto = _affine(drawn[1], other)
        to = _affine(one, _as_the_other(*drawn) @ onto[0].T + onto[1])
        self.A, self.b = (np.eye(2) + to[0]) / 2, to[1] / 2

    def half(self, points: np.ndarray, way: int = 1) -> np.ndarray:
        return points @ self.A.T + self.b


def _affine(points: np.ndarray, to: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    middle, there = points.mean(0), to.mean(0)
    A = np.linalg.lstsq(points - middle, to - there, rcond=1e-6)[0].T
    return A, there - A @ middle


def _as_the_other(one: np.ndarray, other: np.ndarray) -> np.ndarray:
    """Where the points of a drawing are when it lies on another."""
    ways = [_slant(one), _slant(other)]
    if min(w[1] for w in ways) < LONG or abs(ways[0][0] - ways[1][0]) > math.pi / 4:  # as round as long, or drawn another way round: upright
        ways = [(0.0, 1.0)] * 2
    out = []
    for p, (a, _) in zip((one, other), ways):
        R = np.array([[math.cos(a), math.sin(a)], [-math.sin(a), math.cos(a)]])
        low, high = (p @ R.T).min(0), (p @ R.T).max(0)
        out.append((R, (low + high) / 2, np.maximum(high - low, 1e-9)))
    (R, middle, size), (S, there, long) = out
    return ((one @ R.T - middle) * long / size + there) @ S


def _slant(points: np.ndarray) -> tuple[float, float]:
    """Which way a drawing is long, an angle between a quarter turn down and one up, and how many times as long as wide."""
    values, ways = np.linalg.eigh(np.cov(points.T) + 1e-18 * np.eye(2))
    x, y = ways[:, 1]
    return math.atan2(y, x) if x > 0 else math.atan2(-y, -x), math.sqrt(values[1] / max(values[0], 1e-18))


def _toward(its: Lies, other: Lies, between: Met, way: int, about: np.ndarray, hides: Callable | None, within: tuple | None) -> Toward:
    """`hides`: takes places that are out of sight where the two change to where they are then, in the drawing."""
    low, cell, size, p = _told(about)
    at = its.there(p)
    on = between.half(at if hides is None else its.there(hides(p)), way)
    if within is not None:
        on = within[0] + within[1] * (on - within[0])
    return _led(its, other, p, 2 * on - at, low, cell, size)


def returning(own: Lies, skins: Sequence[Lies], between: Met, way: int, about: np.ndarray, within: tuple[np.ndarray, float] | None = None) -> Returning:
    """How hair goes back onto the head: `skins`, how that of its view lies and that of the other; the rest as of `toward`."""
    low, cell, size, p = _told(about)
    return Returning(own, *(_led(own, skin, p, to, low, cell, size) for skin, to in zip(skins, _on_both(between, way, between.half(own.there(p), way), within))), skins)


def _on_both(between: Met, way: int, half: np.ndarray, within: tuple[np.ndarray, float] | None) -> tuple[np.ndarray, np.ndarray]:
    """Where in the one picture and in the other the places are that both have there where they change."""
    if within is not None:
        half = within[0] + within[1] * (half - within[0])
    mine = between.back(half, way)
    return mine, 2 * half - mine


def _told(about: np.ndarray) -> tuple[np.ndarray, float, np.ndarray, np.ndarray]:
    """Squares over a drawing, for whose middles it is worked out where they go."""
    low, high = about.min(0), about.max(0)
    cell = max(float((high - low).max()), 1e-6) * 1.1 / TOLD
    size = np.maximum(np.ceil((high - low) * 1.1 / cell).astype(int), 4)
    low = (low + high) / 2 - size * cell / 2
    y, x = np.mgrid[:size[1], :size[0]] + .5
    return low, cell, size, np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2)


def _led(its: Lies, other: Lies, p: np.ndarray, to: np.ndarray, low: np.ndarray, cell: float, size: np.ndarray) -> Toward:
    """How a drawing goes toward another so that its places `p`, the middles of squares, come `to` where that has the same."""
    same, off = other.back(to)
    Mi = np.linalg.inv(its.M)
    M, t = Mi @ other.M, Mi @ (other.t - its.t)
    # Where they change places, the other's place is where that is to be, though the other turns away before it: what is left goes on top.
    on = np.linalg.lstsq(np.c_[p, np.ones(len(p))], same, rcond=None)[0]
    grid = lambda a: a.reshape(size[1], size[0], 2)  # noqa: E731
    from scipy import ndimage

    across = ndimage.gaussian_filter(grid(same - p @ on[:2] - on[2]), (1, 1, 0), mode="nearest")
    out = Toward(Smooth(low, cell, across), on[:2].T, on[2], Smooth(low, cell, grid(np.zeros_like(p))), other.way, M, t, its.moved, other.moved)
    q = out.same(p)
    left = (to - other.there(q)) @ Mi.T
    out.rest = Smooth(low, cell, ndimage.gaussian_filter(grid(left), (.7, .7, 0), mode="nearest"))
    out.off = Smooth(low, cell, np.linalg.norm(off, axis=1).reshape(size[1], size[0], 1))
    return out


def _found(its: Lies, other: Lies, to: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """For places of the head by themselves, those of the other drawing that lie there, and what is left between, in the coordinates of this one (`Toward.at`)."""
    same, _ = other.back(to)
    return same, (to - other.there(same)) @ np.linalg.inv(its.M).T


def looks(h) -> tuple:
    """The colour of a path, its fill's or its line's, and which of the two it has."""
    fill, line = _colour(h, "fill"), _colour(h, "stroke")
    return (*fill[:3], 1.0) if fill[3] > 0 else (*line[:3], 0.0)


def _squares(places: np.ndarray, count: int = SQUARES) -> tuple[np.ndarray, float, np.ndarray]:
    """The squares that these places lie on: from where on, how large each is, and how many aside and up."""
    low, high, most = places.min(0), places.max(0), 8
    cell = max(float((high - low).max()), 1e-6) * 1.12 / count
    size = np.maximum(np.ceil((high - low) * 1.12 / cell / most).astype(int), 2) * most
    return (low + high) / 2 - size * cell / 2, cell, size


def out_of_sight(it: Sequence, between: Met, others: Sequence[tuple], way: int) -> tuple[np.ndarray, float]:
    """About which place, and how much smaller, what one view shows is all behind what the other shows, where the two change. `others`: drawings of that one that
    lie on this one's together, and how those have `met`."""
    from scipy import ndimage

    low, cell, size = _squares(np.concatenate([lies.there(p.shape.points) for them in (it, *(o for o, _ in others)) for lies, p in them]))
    much, *hide = (_picture(them, low, cell, size)[..., 3] for them in (it, *(o for o, _ in others)))
    at, about = between.half(_there(it, much, low, cell), way), np.concatenate([its.half(_there(o, h, low, cell), -way) for h, (o, its) in zip(hide, others)]).mean(0)
    for small in np.arange(1, LEAST, -.04):
        to = about + small * (at - about)
        seen = np.ones(len(to), bool)
        for h, (_, its) in zip(hide, others):
            seen &= ndimage.map_coordinates(h, ((its.back(to, -way) - low) / cell - .5).T[::-1], order=1) < .5
        if seen.mean() < SHOWS:
            break
    return about, float(small)


def drawn_back(places: np.ndarray, outline: Sequence[np.ndarray]) -> tuple[np.ndarray, float] | None:
    """About which place, and how much smaller, something is within these closed lines, a lock that hangs before a head: about its root, the middle of what of it is
    within them already, or where they are nearest. `places`: all over it, or all along its own line. None where it is within them, or there are none."""
    if not len(places) or not len(outline) or 1 - (inside := _within(places, outline)).mean() < SHOWS:
        return None
    if inside.any():
        root = places[inside].mean(0)
    else:
        line = np.concatenate(outline)
        near = line[np.linalg.norm(line[:, None] - places[None], axis=2).min(1).argmin()]
        root = near + .05 * (line.mean(0) - near)
    small = next((s for s in np.arange(1, 0, -.04) if 1 - _within(root + s * (places - root), outline).mean() < SHOWS), .02)
    return root, float(small)


def painted(it: Sequence) -> np.ndarray:
    """Places all over what a view shows, a `Lies` and what is `Painted` there."""
    low, cell, size = _squares(np.concatenate([lies.there(p.shape.points) for lies, p in it]))
    return _there(it, _picture(it, low, cell, size)[..., 3], low, cell)


def _there(it: Sequence, much: np.ndarray, low: np.ndarray, cell: float) -> np.ndarray:
    """The places of the squares that it covers by more than half, or, where it is thin all over, by any; and all along its outline where it is finer than they are."""
    on = much > (.5 if much.max() > .5 else THIN)
    if on.any():
        return low + (np.argwhere(on)[:, ::-1] + .5) * cell
    return np.concatenate([lies.there(all_along(p.shape.verbs, p.shape.points)) for lies, p in it])


def _within(places: np.ndarray, outline: Sequence[np.ndarray]) -> np.ndarray:
    """Which places lie in closed lines."""
    out, (x, y) = np.zeros(len(places), int), places.T[..., None]
    for a in outline:
        b = np.roll(a, -1, axis=0)
        over = (a[:, 1] > y) != (b[:, 1] > y)
        out += (over & (x < a[:, 0] + (y - a[:, 1]) / np.where(over, b[:, 1] - a[:, 1], 1) * (b[:, 0] - a[:, 0]))).sum(1)
    return out % 2 == 1


# -- what a view shows ------------------------------------------------------------------------------


class Painted:
    """A path of a view, a picture or a shape in its colour. `shape`: its outline in the view's own coordinates, which `by` takes its own to; `hides`: takes
    what of it is not to be seen elsewhere."""

    def __init__(self, h, shape, by: tuple | None = None):
        self.h, self.shape, self.use, self.hides, self.by = h, shape, picture_of(h), None, by or (h._bent.M, h._bent.t)
        self._few: dict = {}  # its pixels, fewer

    def but(self, hides: Callable[[np.ndarray], np.ndarray]) -> "Painted":
        out = object.__new__(Painted)
        out.__dict__.update(self.__dict__, hides=hides)
        return out

    def on(self, lies: Lies, places: Callable[[], tuple], low: np.ndarray, cell: float, size: np.ndarray) -> np.ndarray:
        """Its colour by how much is there, and how much, on `size` squares from `low` on, rows upward, where it `lies`. `places`: where on the drawing these
        squares are, and on which there is one."""
        if self.use is not None and self.hides is None and lies.paint is not None and self._folds(lies):
            return self._laid_down(lies, low, cell, size)
        if self.use is not None:
            (q, on), out = places(), np.zeros((size[0] * size[1], 4))
            a = self._at(q[on], cell / float(np.sqrt(abs(np.linalg.det(lies.M)))))
            if self.hides is not None:
                a *= np.clip(1 - np.linalg.norm(self.hides(q[on]) - q[on], axis=1) / cell, 0, 1)[:, None]
            out[on] = a
            return out.reshape(size[1], size[0], 4)
        if lies.way is None:
            points = self.shape.points
        elif self.hides is None:
            points = self._goes(lies)
        else:
            points = lies.there(self.hides(self.shape.points))
        out = np.zeros((size[1], size[0], 4))
        fill, line = _colour(self.h, "fill"), _colour(self.h, "stroke")
        if fill[3] > 0:
            out += covered([(self.shape.verbs, points)], (*low, *(low + size * cell)), (int(size[1]), int(size[0])))[::-1, :, None] * fill[3] * np.array([*fill[:3], 1.0])
        if line[3] > 0:
            much = _stroke(all_along(self.shape.verbs, points), line[4] * float(np.sqrt(abs(np.linalg.det(lies.M)))), low, cell, size)[..., None] * line[3]
            out = out * (1 - much) + much * np.array([*line[:3], 1.0])
        return out

    def _goes(self, lies: Lies) -> np.ndarray:
        """Where its outline's points are."""
        known = self.shape.weights.shape[1] == len(lies.moved)  # else more is done to it there than the outline was cut for
        return (self.shape.points + self.shape.weights @ lies.moved) @ lies.M.T + lies.t if known else lies.there(self.shape.points)

    def _grid(self, count: np.ndarray) -> np.ndarray:
        """So many places aside and up in the middle of squares over all of it, rows upward."""
        low, high = self.shape.points.min(0), self.shape.points.max(0)
        x, y = (low[i] + (np.arange(count[i]) + .5) * (high[i] - low[i]) / count[i] for i in (0, 1))
        return np.stack(np.meshgrid(x, y), -1)

    def _folds(self, lies: Lies) -> bool:
        """Whether bending lays some of what is painted over other parts of it, a leg's calf over its thigh."""
        p = self._grid(np.array([40, 40])).reshape(-1, 2)
        painted = self._at(p, float(np.ptp(self.shape.points, axis=0).max()) / 40)[:, 3] > .3
        j = np.eye(2) + lies.way.slopes(p[painted]) @ lies.moved
        return bool(np.any(np.linalg.det(j) < .02))

    def _laid_down(self, lies: Lies, low: np.ndarray, cell: float, size: np.ndarray) -> np.ndarray:
        """Its picture where it is folded, and so no way leads back from a square to one place of it: every place of it is laid down where it goes."""
        wide, side = np.ptp(self.shape.points, axis=0), .45 * cell / float(np.sqrt(abs(np.linalg.det(lies.M))))
        count = np.clip(np.ceil(wide / side).astype(int), 8, 600)
        p = self._grid(count)
        colour = self._at(p.reshape(-1, 2), float((wide / count).max()))
        to = lies.there(p.reshape(-1, 2)).reshape(p.shape)
        (ay, ax), (by, bx) = np.gradient(to[..., 0]), np.gradient(to[..., 1])
        area = np.abs(ax * by - ay * bx).ravel() / cell ** 2
        at = (to.reshape(-1, 2) - low) / cell - .5
        k, n = np.floor(at).astype(int), size[0] * size[1]
        u, out = at - k, np.zeros((5, n))
        for i, j in ((0, 0), (0, 1), (1, 0), (1, 1)):
            c, r = k[:, 0] + i, k[:, 1] + j
            on = (c >= 0) & (c < size[0]) & (r >= 0) & (r < size[1])
            w = (np.abs(1 - i - u[:, 0]) * np.abs(1 - j - u[:, 1]) * area)[on]
            for m, v in enumerate((*colour[on].T, np.ones(on.sum()))):
                out[m] += np.bincount(r[on] * size[0] + c[on], w * v, n)
        much = np.clip(out[3] / np.clip(out[4], .3, 1), 0, 1)
        return (np.c_[(out[:3] / np.maximum(out[3], 1e-9)).T, np.ones(n)] * much[:, None]).reshape(size[1], size[0], 4)

    def row(self, start: np.ndarray, end: float, count: int = 61) -> np.ndarray:
        """How much is there of it as it was drawn, in as many places from one on a level line to the other at `end`."""
        x, wide = np.linspace(start[0], end, count), abs(end - start[0]) / count
        if self.use is not None:
            return self._at(np.c_[x, np.full(count, start[1])], wide)[:, 3]
        left, right = sorted((start[0], end))
        out = covered([(self.shape.verbs, self.shape.points)], (left, start[1] - wide, right, start[1] + wide), (1, count))[0] * (_colour(self.h, "fill")[3] > 0)
        return out if start[0] < end else out[::-1]

    def _at(self, points: np.ndarray, cell: float) -> np.ndarray:
        """A picture's colours at places of the drawing, evened out over squares of this side."""
        place, (M, t), pixels = self.use.place, self.by, self.use.node.pixels
        m, at = np.reshape(place[:4], (2, 2)) @ M.T, M @ place[4:] + t
        wide = cell * pixels.shape[1] / float(np.linalg.norm(m[0]))  # how many pixels a square has
        stride = max(1, int(wide / 3))
        block = max(1, round(wide / stride))
        if (stride, block) not in self._few:
            a = pixels[stride // 2::stride, stride // 2::stride]
            r, c = (-(-n // block) * block for n in a.shape[:2])
            whole = np.zeros((r, c, 4), np.float32)
            whole[:a.shape[0], :a.shape[1]] = a
            whole[..., :3] *= whole[..., 3:] / 255
            self._few[stride, block] = whole.reshape(r // block, block, c // block, block, 4).mean((1, 3)) / 255
        a, side = self._few[stride, block], stride * block
        (h, w), q = a.shape[:2], (points - at) @ np.linalg.inv(m)
        x, y = q[:, 0] * pixels.shape[1] / side - .5, (1 - q[:, 1]) * pixels.shape[0] / side - .5
        i, j = np.floor(y).astype(int), np.floor(x).astype(int)
        u, v, out = (x - j)[:, None], (y - i)[:, None], np.zeros((len(points), 4))
        for k, l, share in ((0, 0, (1 - u) * (1 - v)), (0, 1, u * (1 - v)), (1, 0, (1 - u) * v), (1, 1, u * v)):
            on = (i + k >= 0) & (i + k < h) & (j + l >= 0) & (j + l < w)
            out[on] += share[on] * a[i[on] + k, j[on] + l]
        return out


def _colour(h, part: str) -> tuple:
    """Red, green, blue, how much, and how wide, as it is at this line, or as the film begins where that isn't known, or some colour that all have alike whose own is made
    in the same way: two views have one part by what its colour is and not by what that is now."""
    from .lining import _colour as mean

    colour = _known(mean(h, lambda n: n.base("fill_color")[:3]) if part == "fill" else h.node.base("stroke_color")[:3],
                    lambda c: [.1 + .8 * b / 255 for b in zlib.crc32(repr(tuple(c)).encode()).to_bytes(4, "big")[:3]])
    much, wide = _known([h.node.base(f"{part}_opacity"), h.node.base("stroke_width")], lambda _: (float(part == "fill"), 0.0))
    return *colour, float(much) * (part == "fill" or wide > 0), float(wide)


def _known(values: Sequence, else_: Callable) -> Sequence:
    for read in (lambda: now(values, "the colour of a head"), lambda: [as_it_begins(v) if isinstance(v, X.Expr) else float(v) for v in values]):
        with contextlib.suppress(DiagnosticError, TypeError, ValueError):
            return read()
    return else_(values)


def _stroke(line: np.ndarray, wide: float, low: np.ndarray, cell: float, size) -> np.ndarray:
    """How much of each square a line covers that goes along these places, rows upward."""
    from scipy import ndimage

    out = np.zeros((size[1], size[0]))
    step = np.linalg.norm(np.diff(line, axis=0, append=line[-1:]), axis=1)
    step[step > 20 * np.median(step) + cell] = 0  # from the end of a piece to where the next begins
    n = np.maximum(1, np.ceil(step / (.5 * cell)).astype(int))
    k = np.repeat(np.arange(len(line)), n)
    u = (np.arange(len(k)) - np.repeat(np.cumsum(n) - n, n)) / n[k]
    at = line[k] + u[:, None] * (np.roll(line, -1, axis=0)[k] - line[k]) * (step[k] > 0)[:, None]
    j, i = np.clip(((at - low) / cell).astype(int), 0, np.asarray(size) - 1).T
    np.add.at(out, (i, j), step[k] / n[k] * wide / cell ** 2)
    return np.clip(ndimage.gaussian_filter(out, max(.4, .3 * wide / cell)), 0, 1)


def _picture(them: Sequence, low: np.ndarray, cell: float, size: np.ndarray) -> np.ndarray:
    """A view's picture on squares: how much of red, green and blue, and how much is there, rows upward."""
    out, known = np.zeros((size[1], size[0], 4)), {}
    for lies, p in them:
        def places(lies=lies) -> tuple:
            if id(lies) not in known:
                known[id(lies)] = _places(lies, low, cell, size)
            return known[id(lies)]

        own = p.on(lies, places, low, cell, size)
        out = own + out * (1 - own[..., 3:])
    return out


def _places(lies: Lies, low: np.ndarray, cell: float, size: np.ndarray, few: int = 4) -> tuple[np.ndarray, np.ndarray]:
    """Where on a drawing the squares are, and on which there is a place of it. The way back is smooth, so it is found for one square in `few` each way."""
    from scipy import ndimage

    y, x = np.mgrid[:size[1], :size[0]] + .5
    s = np.ceil(size / few).astype(int) + 2
    v, u = np.mgrid[:s[1], :s[0]] - .5
    coarse = np.stack([low[0] + u * few * cell, low[1] + v * few * cell], -1).reshape(-1, 2)
    back, off = lies.back(coarse)
    told, at = np.c_[back - coarse, off].reshape(s[1], s[0], 4), np.stack([(y / few + .5).ravel(), (x / few + .5).ravel()])
    told = np.stack([ndimage.map_coordinates(c, at, order=1, mode="nearest") for c in np.moveaxis(told, -1, 0)], 1)
    return np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2) + told[:, :2], np.linalg.norm(told[:, 2:] @ lies.M.T, axis=1) < .35 * cell


def rows(verbs, points: np.ndarray, way) -> np.ndarray:
    """The weights of an outline's points by a way of bending: an end's own, a handle's by the slope at the end that it stands on."""
    V = fb.PathVerb
    on, at = np.arange(len(points)), 0
    for v in verbs:
        if v == V.MoveTo:
            at += 1
        elif v == V.CubicTo:
            on[at], on[at + 1] = at - 1, at + 2
            at += 3
    ends, of = np.unique(on, return_inverse=True)
    w, s = way.weights(points[ends]), way.slopes(points[ends])
    return w[of] + np.einsum("nd,ndk->nk", points - points[on], s[of])


def in_order(verbs, points: np.ndarray, others: np.ndarray) -> np.ndarray:
    """Which of the points of an outline with the same curves goes with each of these. In a mirror picture an outline goes round the other way, and begins
    elsewhere on it."""
    V, n = fb.PathVerb, len(points) - 1
    out = [np.arange(n + 1)]
    if [*verbs[:1], *verbs[-1:]] == [V.MoveTo, V.Close] and all(v == V.CubicTo for v in verbs[1:-1]) and np.allclose(points[0], points[-1]):
        out += [(at - np.arange(n + 1)) % n for at in range(0, n, 3)]
    p, q = points - points.mean(0), others - others.mean(0)
    return min(out, key=lambda to: np.linalg.norm(p - q[to]))
