"""What was drawn under a part stays under it.

A drawing that lies along a chain mostly goes on out of sight: a neck ends somewhere behind the head. That end bends with the neck and the head goes by itself, so it would come out
behind the head as soon as the neck is bent otherwise than it was drawn, and nobody drew it to be seen. So what of a drawing is out of sight under the part on its chain's last joint goes
with that part, and from the border of the part on more and more with the bone again: what is seen of the neck takes up what is between the two, as a neck does.

It is known from how both are painted in the drawing's own stance, so nobody has to say it; where the end was drawn to be seen, a hand past a cuff, nothing is done."""

from __future__ import annotations

from typing import Callable, Sequence

import numpy as np

from .meets import Smooth
from .skin import OnJoint, Together

#: Over how much of the covering part's size what is seen beside it takes up the difference.
FADES = .3
#: How much of the end has to be out of sight for it to be one that nobody is to see.
HIDDEN = .85
#: How many squares the part is told in, and how much has to be painted of one for it to cover.
SQUARES, COVERS = 128, .5


class End:
    """What of a drawing is under the part on the joint `at`, with that: for as `much` of each place as does, the frame of the joint in the place of `way`, by which the drawing bends. Its
    values are the frame's and then those of `way` which reach that far, `kept`."""

    def __init__(self, much: Smooth, at: Sequence[float], way, places: np.ndarray):
        self.much, self.way, self.frame = much, way, OnJoint(at)
        near = places[self.much(places)[:, 0] > 1e-3]
        by = np.abs(way.weights(near)).max(0) if len(near) else np.zeros(len(way))
        self.kept = np.flatnonzero(by > 1e-9 * max(float(by.max(initial=0)), 1e-9))

    def __len__(self) -> int:
        return 3 + len(self.kept)

    def moves(self, placed: tuple, values: Sequence[tuple], share=1.0) -> list[tuple]:
        """Its values where the joint is `placed`, by a place and how far it is turned from there, and `way` has these."""
        return [(share * x, share * y) for x, y in (*self.frame.moves(placed), *(values[k] for k in self.kept))]

    def weights(self, points) -> np.ndarray:
        p = np.asarray(points, float).reshape(-1, 2)
        return np.clip(self.much(p), 0, 1) * np.c_[self.frame.weights(p), -self.way.weights(p)[:, self.kept]]

    def slopes(self, points) -> np.ndarray:
        p, h = np.asarray(points, float).reshape(-1, 2), .05 * self.much.cell
        return np.stack([(self.weights(p + e) - self.weights(p - e)) / (2 * h) for e in (np.array([h, 0]), np.array([0, h]))], axis=1)


class Under(Together):
    """The way `own` of a drawing whose end is under the part on the chain's last joint."""

    def __init__(self, own, end: End):
        super().__init__((own, end))
        self.own, self.end = own, end

    @property
    def crossing(self):
        return getattr(self.own, "crossing", None)

    def poses(self) -> list[np.ndarray]:
        from .figure import _poses

        out = []
        for i, p in enumerate(_poses(self.own)):
            turned = self.end.frame.moved((*self.end.frame.rest_at, (-.7, 0.0, .7)[i % 3]))
            out.append(np.concatenate([p, turned, p[self.end.kept]]))
        return out


def hidden_end(place: Callable, start: Sequence[float], seen: np.ndarray, covers: np.ndarray, low: np.ndarray, cell: float) -> Smooth | None:
    """How much of each place of a drawing goes with the part that covers its end, None where that isn't out of sight. `place`: where places are along the chain; `start`: where its joints are
    on it; `seen`, `covers`: how much of the drawing and of the part is painted on squares from `low` on."""
    from scipy import ndimage

    y, x = np.mgrid[:covers.shape[0], :covers.shape[1]] + .5
    along = place(np.stack([low[0] + x * cell, low[1] + y * cell], -1).reshape(-1, 2))[0].reshape(covers.shape)
    past, over = along - start[-1], covers > COVERS
    end = (past >= 0) & (seen > COVERS)
    if not end.any() or not over.any() or over[end].mean() < HIDDEN:
        return None
    rows, columns = np.nonzero(over)
    size = max(np.ptp(rows), np.ptp(columns), 1)
    ease = lambda u: np.clip(u, 0, 1) ** 2 * (3 - 2 * np.clip(u, 0, 1))  # noqa: E731
    # What it covers farther down, a chest that the head hangs over, stays where it is.
    much = ease(1 - ndimage.distance_transform_edt(~over) / (FADES * size)) * ease(2 + 4 * past / (size * cell))
    return Smooth(low, cell, ndimage.gaussian_filter(much, 1.5)[..., None])


def squares_of(places: np.ndarray) -> tuple[np.ndarray, float, np.ndarray]:
    """Squares over a covering part that lies at `places`, and as far beside it as it has anything to say: from where on, how large each is, how many aside and up."""
    low, high = places.min(0), places.max(0)
    more = 1.15 * FADES * float((high - low).max())
    cell = (float((high - low).max()) + 2 * more) / SQUARES
    return low - more, cell, np.ceil((high - low + 2 * more) / cell).astype(int)


__all__ = ["End", "Under", "hidden_end", "squares_of"]
