"""How one drawing of a part goes over into another, where a figure is halfway from the stance of the one to that of the other.

What is asked for is one thing (`going_over`): two drawings as they lie there, each bent by its own way, and back come two ways of bending, by which each goes to where the other has the
same places. How these are found is another matter (`meets.met` for now): whatever finds them better goes in here."""

from __future__ import annotations

from typing import Callable, NamedTuple, Sequence

import numpy as np

from palladion import expr as X
from palladion.core import ImagePaint
from palladion.ir.diagnostics import DiagnosticError
from palladion.paint.node import _through

from .bend import Bendable
from .light import covered
from .meets import Lies, Painted, Toward, _picture, _squares, met, toward
from .parts import all_along
from .reads import now
from .skin import Together


class Side(NamedTuple):
    """A drawing where it is to go over into another: `way` bends it, there by `moved`, and `shows` is what it is of, back to front, each path with its outline as it was drawn."""

    way: object
    moved: np.ndarray
    shows: Sequence[tuple[object, Bendable]]


def going_over(a: Side, b: Side, same: Sequence[tuple] = ()) -> tuple[Toward, Toward]:
    """The ways by which each of the two goes toward the other. `same`: places of both, as they lie there, that are known to be one."""
    laid = [[Laid(h, shape) for h, shape in s.shows] for s in (a, b)]
    known = _known_by((a, b), laid, same)
    if known not in _FOUND:
        _FOUND[known] = _find((a, b), laid, same)
        while len(_FOUND) > 200:
            del _FOUND[next(iter(_FOUND))]
    return _FOUND[known]


_FOUND: dict = {}  # what has been found in this run, so that a far leg, which is the near one in the shade, isn't laid again


def _known_by(sides: Sequence[Side], laid: Sequence, same: Sequence[tuple]) -> bytes:
    """What the way from one drawing to another follows from: how each lies there, its outlines, and where it is painted."""
    from hashlib import blake2b

    out = blake2b(np.asarray(same, float).tobytes())
    for side, them in zip(sides, laid):
        out.update(np.asarray(side.moved, float).tobytes())
        for p in them:
            few = p.shape.points[:: max(1, len(p.shape.points) // 64)]
            for a in (p.shape.verbs, p.shape.points, np.round(side.way.weights(few), 9)):
                out.update(np.ascontiguousarray(a).tobytes())
            if p.use is not None:
                out.update(np.asarray(p.use.place, float).tobytes() + p.use.node.pixels[::4, ::4, 3].tobytes())
    return out.digest()


def _find(sides: Sequence[Side], laid: Sequence, same: Sequence[tuple]) -> tuple[Toward, Toward]:
    a, b = sides
    lies = [Lies(s.way, np.asarray(s.moved, float), np.eye(2), np.zeros(2), _painted(s, them)) for s, them in zip((a, b), laid)]
    shown = [[(l, p) for p in them] for l, them in zip(lies, laid)]
    found = met(*shown, same)
    about = [np.concatenate([shape.points for _, shape in s.shows]) for s in (a, b)]
    return toward(lies[0], lies[1], found, 1, about[0]), toward(lies[1], lies[0], found, -1, about[1])


def _painted(side: Side, them: Sequence["Laid"]) -> Callable:
    """How much is painted at places of a drawing."""
    from scipy import ndimage

    as_drawn = Lies(side.way, np.zeros_like(side.moved, float), np.eye(2), np.zeros(2))
    low, cell, size = _squares(np.concatenate([p.shape.points for p in them]))
    much = _picture([(as_drawn, p) for p in them], low, cell, size)[..., 3]
    return lambda points: ndimage.map_coordinates(much, ((np.asarray(points, float) - low) / cell - .5).T[::-1], order=1, mode="constant")


class Laid(Painted):
    """A path as it is painted; what is an outline with a picture laid in has the picture's colours within that outline."""

    def __init__(self, h, shape):
        super().__init__(h, shape)
        self.inside = False
        use = h.node.fill_paint
        if self.use is None and use is not None and isinstance(use.node, ImagePaint) and use.unit in ("box", "user") and use.node.pixels is not None:
            place = use.placed(h.node)
            if use.unit == "box":
                x0, y0, x1, y1 = _box(h, shape)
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
        points = (self.shape.points + self.shape.weights @ lies.moved) @ lies.M.T + lies.t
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


def _box(h, shape) -> tuple:
    """The box of an outline as it was drawn, in the path's own coordinates, which is where a picture without a size of its own lies."""
    p = (all_along(shape.verbs, shape.points) - h._bent.t) @ np.linalg.inv(h._bent.M).T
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


__all__ = ["Joined", "Side", "going_over"]
