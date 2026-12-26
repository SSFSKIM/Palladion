"""The edge of a head as it is drawn, which holds where it is while the head turns: what lies beyond it comes round, and the edge stays (`form.Form.edged`).
Of a head that is drawn turned it is the edge on the far side, a cheek, a face from the side; on the near one its ear stands before the edge. Where such a
head comes back round to us, that cheek comes in with the face.

**An ear at the edge is beyond it.** The face goes on before it from the temple to the jaw, and as the head turns away to that side the ear goes in behind
the cheek, as wide as it is, and no part of it is left on that. Where a head is drawn in one, ear and all, the ear is what stands out between two
notches, one above it and one below. A painting folds there, face over ear (`Ear.behind`), in an outline that comes in to the face's own (`Ear.flat`); an ear
that is a drawing by itself behind the head goes whole (`Ear.out`); what is one shape with the head and no painting can but get narrower."""

from __future__ import annotations

import math
from typing import NamedTuple, Sequence

import numpy as np

from .form import Form
from .meets import SQUARES, Lies, Painted, Smooth, _squares

#: How high ears are, in halves of the head's height from its middle, and how deep a notch is at the least that one has above and below, in halves of its width.
EARS, NOTCH = (-.72, .5), .012


#: How far within its edge what is drawn has all the depth of its form, in halves of the head's width.
ROUNDS = .45
#: A view as near as this to straight on, from before or behind, has both ears at its edge.
STRAIGHT = .4
#: How far to either side a chin goes over into the jaw, in halves of the head's width, and how high it is, in halves of the head's height below its middle.
CHIN, LOW = .85, .9
#: Within how much of an ear's width it all goes behind the cheek: the fold.
STEP = .12


class Ear(NamedTuple):
    """An ear on the side of the head to -1 or 1. `up`: heights, and `far`: how far aside of the head's middle the face behind it ends there; `wide`: how far
    past that the ear goes."""

    side: int
    middle: float
    up: np.ndarray
    far: np.ndarray
    wide: float

    def past(self, points: np.ndarray) -> np.ndarray:
        """How far past the edge of the face places are that lie on the ear, and below 0 all others."""
        y = points[:, 1]
        out = self.side * (points[:, 0] - self.middle) - np.interp(y, self.up, self.far)
        return np.where((y > self.up[0]) & (y < self.up[-1]), out, -1.0)

    def behind(self, points: np.ndarray) -> np.ndarray:
        """Where they are when the ear is behind the cheek, whole; the drawing folds at the edge of the face."""
        out = points.copy()
        out[:, 0] -= self.side * 1.25 * self.wide * np.clip(self.past(points) / (STEP * self.wide), 0, 1)
        return out

    def flat(self, points: np.ndarray) -> np.ndarray:
        """Where they are when the ear has no width."""
        out = points.copy()
        out[:, 0] -= self.side * np.maximum(self.past(points), 0)
        return out

    def out(self, points: np.ndarray) -> np.ndarray:
        """Places well out on the ear, for each the nearest."""
        y = np.clip(points[:, 1], *np.interp((.1, .9), (0, 1), self.up[[0, -1]]))
        edge = np.interp(y, self.up, self.far) + 1.5 * STEP * self.wide
        return np.stack([self.middle + self.side * np.maximum(self.side * (points[:, 0] - self.middle), edge), y], 1)

    def holds(self, points: np.ndarray) -> bool:
        """Whether what has these places is an ear by itself, whose root is behind the head."""
        past = self.side * (points[:, 0] - self.middle) - np.interp(points[:, 1], self.up, self.far)
        return bool(past.max() > .3 * self.wide and past.min() > -2.5 * self.wide)


class Edge:
    """Of all that is drawn on a head itself: `deep(points)`, how much of the depth of its form a place has, 0 at its edge and beyond, and how
    much more as the head comes round to us; and its `ears`, by side."""

    def __init__(self, them: Sequence[tuple], form: Form):
        """`them`: each a path, its outline in the view's coordinates, and the map of its own into those."""
        from scipy import ndimage

        low, cell, size = _squares(np.concatenate([shape.points for _, shape, *_ in them]), 2 * SQUARES)
        y, x = np.mgrid[:size[1], :size[0]] + .5
        at = np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2)
        there = np.zeros((size[1], size[0]))
        for h, shape, M, t in them:
            there = np.maximum(there, Painted(h, shape, (M, t)).on(STILL, lambda: (at, np.ones(len(at), bool)), low, cell, size)[..., 3])
        inside = ndimage.binary_fill_holes(there > .5)
        self.ears: dict[int, Ear] = {}
        turned = math.sin(form.view[0])
        for side in (-1, 1) if abs(turned) < math.sin(STRAIGHT) else ():
            if (ear := _ear(inside, side, form, low, cell)) is not None:
                self.ears[side] = ear
                inside &= (ear.past(at) <= 0).reshape(inside.shape)
        a = float(form.radii[0])
        # Round it a cell of nothing, or what touches the picture's border would have no edge there.
        far = ndimage.distance_transform_edt(np.pad(inside, 1))[1:-1, 1:-1]
        share = 1 - (1 - np.clip((far - .5) * cell / (ROUNDS * a), 0, 1)) ** 2
        if abs(turned) > math.sin(STRAIGHT):  # the near side goes on round, and the one goes over smoothly into the other
            u = np.clip(math.copysign(1, turned) * (at[:, 0] - form.centre[0]).reshape(inside.shape) / a + .5, 0, 1)
            share = 1 - u * u * (3 - 2 * u) * (1 - share)
        # A chin stands out over the neck and is as deep as the form, but where it is seen from the side; along the jaw that goes over into the edge.
        chin = form.seen(np.array([(0, -LOW * form.radii[1])]))[0]
        u, down = np.clip(np.abs(at[:, 0] - chin[0]) / (CHIN * a), 0, 1), np.clip((form.centre[1] - at[:, 1]) / (form.centre[1] - chin[1]), 0, 1)
        out = max(math.cos(form.view[0]), 0) * ((1 - u * u) ** 2 * down * down * (3 - 2 * down)).reshape(inside.shape)
        share = 1 - (1 - share) * (1 - out)
        round_ = (1 - share) * max(math.sin(2 * abs(form.view[0])), 0)  # the cheek of a face from three quarters; from the side its edge is the profile
        self.deep = Smooth(low, cell, np.stack([ndimage.gaussian_filter(v, 1, mode="nearest") for v in (share, round_)], -1))

    def __deepcopy__(self, memo) -> "Edge":
        return self  # it never changes


#: What lies as it is drawn.
STILL = Lies(None, None, np.eye(2), np.zeros(2))


def _ear(inside: np.ndarray, side: int, form: Form, low: np.ndarray, cell: float) -> Ear | None:
    """What stands out of a head on one side between two notches of its edge."""
    (cx, cy), (a, b) = form.centre, form.radii[:2]
    up = low[1] + (np.arange(len(inside)) + .5) * cell
    aside = side * (low[0] + (np.arange(inside.shape[1]) + .5) * cell - cx)
    far = np.where(inside, aside, -np.inf).max(1)
    rows = np.flatnonzero((up > cy + EARS[0] * b) & (up < cy + EARS[1] * b) & (far > 0))
    if len(rows) < 8:
        return None
    deep = np.zeros(len(up))  # how far the edge lies behind what is a little above and below
    for h in (max(2, round(k * b / cell)) for k in (.05, .09, .14)):
        on = rows[(rows >= h) & (rows < len(up) - h)]
        deep[on] = np.maximum(deep[on], np.nan_to_num((far[on - h] + far[on + h]) / 2 - far[on], neginf=0, posinf=0))
    tip = rows[far[rows].argmax()]
    under, over = rows[rows < tip], rows[rows > tip]
    if not len(under) or not len(over):
        return None
    i, j = under[deep[under].argmax()], over[deep[over].argmax()]
    if min(deep[i], deep[j]) < NOTCH * a:
        return None
    between, rim = np.arange(i, j + 1), lambda y: a * np.clip(1 - np.abs((y - cy) / b) ** form.upright, 0, 1) ** .5
    line = lambda v: v[i] + (v[j] - v[i]) * (between - i) / (j - i)  # noqa: E731
    edge = line(far) + rim(up[between]) - line(rim(up))  # as round as the head's form is there
    wide = float((far[between] - edge).max())
    return Ear(side, float(cx), up[between], edge, wide) if wide > 0 else None
