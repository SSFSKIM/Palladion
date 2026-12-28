"""The edge of a head as it is drawn, which holds where it is while the head turns: what lies beyond it comes round, and the edge stays (`form.Form.edged`).
Of a head that is drawn turned it is the edge on the far side, a cheek, a face from the side; on the near one its ear stands before the edge. Where such a
head comes back round to us, that cheek comes in with the face.

**An ear at the edge is beyond it.** The face goes on before it from the temple to the jaw, and as the head turns away to that side the ear goes in
behind the cheek, as wide as it is, and no part of it is left on that. Where a head is drawn in one, ear and all, the ear is what stands out between
two notches, one above it and one below, and so where it is laid over the head by itself, however far out. A painting folds there, face over ear
(`Ear.behind`), in an outline that comes in to the face's own (`Ear.flat`); an ear that is a drawing by itself behind the head goes whole (`Ear.out`);
what is one shape with the head and no painting can but get narrower.

**Under its hair a head goes with that**, where no other view of it takes over (`Edge._under`): hair lies farther out than the edge it is drawn over."""

from __future__ import annotations

import math
from typing import NamedTuple, Sequence

import numpy as np

from .form import Form
from .light import covered
from .meets import SQUARES, Lies, Painted, Smooth, _colour, _squares, looks
from .skin import _step

#: How high ears are, in halves of the head's height from its middle, and how deep a notch is at the least that one has above and below, in halves of its width.
EARS, NOTCH = (-.72, .5), .012


#: How far within its edge what is drawn has all the depth of its form, in halves of the head's width.
ROUNDS = .45
#: So many squares within the edge it has none, so that the line along the edge stays as smooth as it is drawn.
STILL_AT = 2
#: What lies no farther over a head than this is on its skin, and all else is hair.
NEAR = 1.1
#: A view as near as this to straight on, from before or behind, has both ears at its edge.
STRAIGHT = .4
#: How far to either side a chin goes over into the jaw, in halves of the head's width, and how high it is, in halves of the head's height below its middle.
CHIN, LOW = .85, .9
#: How far within the hair before it a head goes along with that, and how wide a lock is at the most to either side of its middle, in halves of the head's width.
UNDER, LOCK = .15, .12
#: The same outside of the hair, of a face from the side; how high over the middle a head is skull, and no cheek, in halves of its height; and how far
#: round it still stays under the hair, in radians.
FORE, SKULL, GOES = .4, .3, .42
#: How large an ear is at the most, in halves of the head's width and height, and how far from the skin's its colour, of what lies as far out as hair.
LARGE, FAIR = (.8, 1.0), .1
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
    much more as the head comes round to us, and how far it is from the edge; and its `ears`, by side."""

    def __init__(self, them: Sequence[tuple], form: Form, over: Sequence[tuple] = (), beside: Sequence[tuple] = ()):
        """`them`: each a path, its outline in the view's coordinates, and the map of its own into those. `over`: of the hair before the head,
        how far over it that is drawn, and the same. `beside`: of what else is laid over it, the same again, where it may be an ear."""
        from scipy import ndimage

        low, cell, size, at, on = _on_squares(them)
        there = seen = hair = np.zeros((size[1], size[0]))
        for _, h, shape, M, t in over:
            hair = np.maximum(hair, on(Painted(h, shape, (M, t))))
        for h, shape, M, t in them:
            it = Painted(h, shape, (M, t))
            all_ = much = on(it)
            if it.use is None and (filled := _colour(h, "fill")[3]) > .5:  # its edge is its outline, and the line along that stands over it
                much = filled * covered([(shape.verbs, shape.points)], (*low, *(low + size * cell)), (int(size[1]), int(size[0])))[::-1]
            there, seen = np.maximum(there, much), np.maximum(seen, all_)
        inside, seen = (ndimage.binary_fill_holes(v > .5) for v in (there, seen))
        self.ears: dict[int, Ear] = {}
        turned = math.sin(form.view[0])
        by_itself = None
        for side in (-1, 1) if abs(turned) < math.sin(STRAIGHT) else ():
            if (ear := _ear(seen, side, form, low, cell)) is not None:
                self.ears[side] = ear
                past = ear.past(at).reshape(inside.shape)
                inside, seen, there = inside & (past <= 0), seen & (past <= 0), np.minimum(there, np.clip(.5 - past / cell, 0, 1))
            elif beside:  # the edge of the head goes on under one that is laid over it
                if by_itself is None:
                    low_, cell_, _, _, on_ = _on_squares(whole := [*them, *beside])
                    by_itself = ndimage.binary_fill_holes(np.max([on_(Painted(h, shape, (M, t))) for h, shape, M, t in whole], axis=0) > .5), low_, cell_
                if (ear := _ear(by_itself[0], side, form, *by_itself[1:])) is not None:
                    self.ears[side] = ear
        a = float(form.radii[0])
        # Round it a cell of nothing, or what touches the picture's border would have no edge there. How far a place is from the edge is told by how much of the nearest
        # square outside is covered: in whole squares it goes up and down along the edge, and an outline that bends by that is cut into hundreds of pieces.
        far, (r, c) = ndimage.distance_transform_edt(np.pad(inside, 1), return_indices=True)
        far = ((far + np.pad(there, 1)[r, c]) * np.pad(inside, 1))[1:-1, 1:-1]
        off = far * cell
        share = 1 - (1 - np.clip((far - .5 - STILL_AT) * cell / (ROUNDS * a - STILL_AT * cell), 0, 1)) ** 2
        if abs(turned) > math.sin(STRAIGHT):  # the near side goes on round, and the one goes over smoothly into the other
            u = np.clip(math.copysign(1, turned) * (at[:, 0] - form.centre[0]).reshape(inside.shape) / a + .5, 0, 1)
            share, off = 1 - u * u * (3 - 2 * u) * (1 - share), off + (1 - u) * a
        # A chin stands out over the neck and is as deep as the form, but where it is seen from the side; along the jaw that goes over into the edge.
        chin = form.seen(np.array([(0, -LOW * form.radii[1])]))[0]
        u, down = np.clip(np.abs(at[:, 0] - chin[0]) / (CHIN * a), 0, 1), np.clip((form.centre[1] - at[:, 1]) / (form.centre[1] - chin[1]), 0, 1)
        out = max(math.cos(form.view[0]), 0) * ((1 - u * u) ** 2 * down * down * (3 - 2 * down)).reshape(inside.shape)
        share = 1 - (1 - share) * (1 - out)
        round_ = (1 - share) * max(math.sin(2 * abs(form.view[0])), 0)  # the cheek of a face from three quarters; from the side its edge is the profile
        columns = [share, round_, off]
        if (hair > .5).any():
            columns += self._under(hair > .5, inside, share, round_, form, max(o for o, *_ in over), at, cell / a)
        self.deep = Smooth(low, cell, np.stack([ndimage.gaussian_filter(v, 1, mode="nearest") for v in columns], -1))

    @staticmethod
    def _under(hair: np.ndarray, inside: np.ndarray, share: np.ndarray, round_: np.ndarray, form: Form, over: float, at: np.ndarray, cell: float) -> list[np.ndarray]:
        """How much deeper the head is where its hair lies before it, which is drawn `over` it, and that again as it comes round to us: there it goes with the hair. On the
        side from which the hair goes it would come out from under it, all of it where that is thick and the skull anywhere; but a lock hangs before a cheek, and the edge
        goes on behind it. On the side to which the hair goes one would see between the two: it goes along as far as it takes to be under the hair still, turned by `GOES`.
        `cell`: a square, in halves of the head's width."""
        from scipy import ndimage

        deep = lambda on: ndimage.distance_transform_edt(np.pad(on, 1, "edge"))[1:-1, 1:-1] * cell  # noqa: E731
        p, shape = at - form.centre, hair.shape
        x, y = (p[:, k].reshape(shape) / form.radii[k] for k in (0, 1))
        whole, its = (f._depth(p)[0].reshape(shape) for f in (form, form.larger(over)))
        turned, from_, to = math.sin(form.view[0]), np.zeros(shape), np.zeros(shape)
        if (form.side or abs(turned) < math.sin(STRAIGHT)) and (thick := deep(hair) > LOCK).any():
            off = deep(~thick)
            # Of a face from the side as far outside of the hair too, or its forehead would stand out in a step where the hair ends.
            from_ = _step(1 - deep(off >= LOCK) / FORE if form.side else deep(off < LOCK) / UNDER)
        if form.side:
            return [np.zeros(shape), from_ * (its - (share + round_) * whole)]
        for way in (-1, 1) if form.straight else (int(math.copysign(1, turned)),):
            skin, before, n = inside[:, ::way], ndimage.binary_dilation(hair[:, ::way], iterations=2), np.arange(shape[1])
            edge = np.where(skin.any(1), shape[1] - 1 - skin[:, ::-1].argmax(1), 0)
            under = before[np.arange(len(skin)), edge] & (way * x[0, ::way][edge] > 0)
            begins = np.where(before | (n > edge[:, None]), -1, n).max(1)
            under, wide = (under & (begins >= 0))[:, None], ((edge - begins) * cell)[:, None]
            by = _step(((n - begins[:, None]) * cell + np.maximum(UNDER - wide, 0)) / UNDER)
            soft = lambda v: ndimage.gaussian_filter1d(v * under, UNDER / cell / 2, axis=0, mode="nearest")[:, ::way]  # noqa: E731
            if form.straight:
                of = lambda v, k: v[:, ::way][np.arange(len(v)), np.minimum(k, shape[1] - 1)] / form.radii[0]  # noqa: E731
                goes = lambda deep, k: way * of(p[:, 0].reshape(shape), k) * math.cos(GOES) + of(deep, k) * math.sin(GOES)  # noqa: E731
                short = (goes(its, begins + 1) - goes(share * whole, edge)) / math.sin(GOES)
                to = np.maximum(to, soft(by * np.clip(short / np.maximum(of(its - share * whole, edge), 1e-6), 0, 1)[:, None]))
                from_ = np.maximum(from_, soft(by) * _step(y / SKULL))
            else:
                to = soft(by)
        if form.straight:  # half of either whichever way the head turns, and the other half to or from that by how far it does
            more = its - share * whole
            return [(from_ + to) / 2 * more, (to - from_) * np.clip(x, -.3, .3) / .6 * more]
        goes = np.maximum(from_, to)  # as deep as its own form is there, and no more: it has the edge that comes round to us besides
        return [goes * (1 - share) * whole, -goes * round_ * whole]

    def __deepcopy__(self, memo) -> "Edge":
        return self  # it never changes


def may_be_ears(them: Sequence[tuple], skin, form: Form) -> list[tuple]:
    """Which of the drawings that are laid over a head may be its ears: `them`, how far over it, the path, its outline and the map of that. What lies on the skin is no
    larger than one, what lies as far out as hair has the colour of the skin besides, the path `skin`."""
    small = [a for a in them if (np.ptp(a[2].points, axis=0) < np.multiply(LARGE, form.radii[:2])).all()]
    return [a[1:] for a in small if a[0] <= NEAR or fair(a[1], skin)]


def fair(h, skin) -> bool:
    """Whether a path has the colour of the skin."""
    return bool(np.abs(np.subtract(looks(h), looks(skin))).max() < FAIR)


def _on_squares(them: Sequence[tuple]) -> tuple:
    """The squares that paths lie on, from where on, how large, how many aside and up, and their middles, and by which one finds how much of each something `Painted` covers."""
    low, cell, size = _squares(np.concatenate([shape.points for _, shape, *_ in them]), 2 * SQUARES)
    y, x = np.mgrid[:size[1], :size[0]] + .5
    at = np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2)
    return low, cell, size, at, lambda it: it.on(STILL, lambda: (at, np.ones(len(at), bool)), low, cell, size)[..., 3]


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
