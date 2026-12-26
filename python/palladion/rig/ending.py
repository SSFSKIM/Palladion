"""What a view of a head shows beyond the edge of the face, on the way to a view from the side: it gets narrower and is gone where the two change places.

**Before open lips** (`Ending`): seen from the side an open mouth opens the edge of the face, and what lies before it is cut away (`face.OPENS`). A view that
shows the cheek beyond the mouth has skin there, which ends nearer and nearer to the lips. **The eye and the brow on the far side** (`narrowed`) get narrower as the
edge comes to where they are.
"""
from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion.ir import schema_fb as fb

from .face import LOWER, OPENING, OPENS

#: The outline that such a view's skin is seen in.
ENDS = "past the lips"
#: How much farther ahead than the edge of the face the opening is where a view is seen from its own side, in halves of the head's width: beyond all of it,
#: however that is turned.
OUT = 2.0


class Ending(NamedTuple):
    """The opening before the lips of the view `side`, as it comes to this one. Its points at `rest`, where it is not yet near; what they are multiplied by of
    the values of that one's mouth, `theirs`, of as much of them as it is near, `to`, and of this one's own, `own`; `ahead`: one step forward, by that one's;
    `apart`: how far this mouth's middle is from that one's front; `way`: a step forward at rest; `far`: how many steps the edge of the face is ahead of the
    middle of the mouth, and how many more the opening is at first."""

    side: int
    rest: np.ndarray
    theirs: np.ndarray
    to: np.ndarray
    own: np.ndarray
    ahead: np.ndarray
    apart: np.ndarray
    way: np.ndarray
    far: tuple[float, float]

    def steps(self, near):
        """How many steps ahead of its last place it is, `near` from none to a half: it comes in evenly from the edge of the face."""
        left = 1.0 - 2.0 * near
        return self.far[0] * left + self.far[1] * left ** 4


def ending(view, side: int) -> Ending:
    """The opening of the view beside this one at `side`, that is seen from the side."""
    b, form = view._next_views[side], view.form
    _, _, matrix, at, _ = b.view._piece_of("mouth", OPENS)
    (_, _, own, mine, _), (_, _, to, its, _) = (v._piece_of("mouth", "mouth inside") for v in (view, b.view))
    # Which place of the one mouth and of the other each of its points goes with: the middle of the upper or of the lower lip, and its front.
    lips = np.r_[np.ones(LOWER, int), np.zeros(len(at[OPENING]) - LOWER, int)]
    here, there = (v._along("mouth inside").at_the(.5)[lips] for v in (view, b.view))
    out, back = OPENING.stop - 1, OPENING.stop - 4
    size = np.linalg.norm(at[out] - at[back])
    way = b.M @ (at[out] - at[back]) / size
    apart = mine[here] - (its[there] @ b.M.T + b.t)
    (x, y), (rx, ry) = mine[here[-1]] - form.centre[:2], form.radii[:2]
    far = max(rx * math.sqrt(max(1 - (y / ry) ** 2, .1)) - math.copysign(1, way[0]) * x, .1 * rx), OUT * rx
    on = _closed(len(at[OPENING]), way[0] < 0)
    return Ending(side, on @ (at[OPENING] @ b.M.T + b.t + apart + sum(far) * way), on @ (matrix[OPENING] - to[there]), on @ to[there], on @ own[here],
                  (matrix[out] - matrix[back]) / size, on @ apart, way, far)


def ended(form, openings: list[Ending]) -> tuple[np.ndarray, np.ndarray]:
    """All of the picture but these openings, as an outline: its verbs and its points at rest, those of the openings last."""
    size, V = 6 * float(max(form.radii)), fb.PathVerb
    corners = form.centre[:2] + size * np.array([(-1, -1), (1, -1), (1, 1), (-1, 1), (-1, -1)])
    points = [corners[:1], *(np.linspace(a, b, 4)[1:] for a, b in zip(corners, corners[1:])), *(e.rest for e in openings)]
    verbs = [V.MoveTo, *[V.CubicTo] * 4, V.Close]
    for e in openings:
        verbs += [V.MoveTo, *[V.CubicTo] * (len(e.rest) // 3), V.Close]
    return np.array(verbs, np.uint8), np.concatenate(points)


def narrowed(points: np.ndarray, to: float) -> np.ndarray:
    """What makes of the points of an outline those of one with no width, upright at x = `to`: a matrix that does so too, wherever they have gone together."""
    ones = np.ones(len(points))
    return np.c_[np.full(len(points), to), points[:, 1], ones] @ np.linalg.pinv(np.c_[points, ones])


def _closed(n: int, turned: bool) -> np.ndarray:
    """From the points of an opening to those of an outline that a line closes, the other way round than the picture's own."""
    index = np.identity(n)[::-1 if turned else 1]
    a, b = index[-1], index[0]
    return np.concatenate([index, [(2 * a + b) / 3, (a + 2 * b) / 3, b]])
