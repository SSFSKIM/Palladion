"""What colour a drawing has all in all, and whether another may be of the same thing: so a neck is known for skin, however it is painted."""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.core import ImagePaint
from palladion.mobject.picture import ImageMobject

from .bend import cubics
from .lining import _area, _colour, _lies, _painted
from .reads import as_it_begins

#: Colours no farther apart look the same, in any of their three numbers. One is a shade of another if it is no farther off made as light as that,
#: and has so much of its light, at the least and at the most.
SAME, SHADE, LIGHT = .03, .2, (.4, 1.3)


def paints(h, places) -> np.ndarray:
    """At which places of the scene a path is painted, as it was drawn."""
    if isinstance(h, ImageMobject):
        return _painted(h, np.asarray(places, float)[None], slice(3, None))[0, :, 0] > .6
    rings = [np.concatenate([_even(c).reshape(-1, 2), c[-1:, 3]]) for c, _ in cubics(*_lies(h))]
    a, b = (np.concatenate([r[k] for r in rings]) for k in (slice(None, -1), slice(1, None)))
    p = np.asarray(places, float)[:, None]
    side = (b - a)[:, 0] * (p[..., 1] - a[:, 1]) - (b - a)[:, 1] * (p[..., 0] - a[:, 0])
    up, down = (a[:, 1] <= p[..., 1]) & (b[:, 1] > p[..., 1]), (a[:, 1] > p[..., 1]) & (b[:, 1] <= p[..., 1])
    return (up & (side > 0)).sum(1) != (down & (side < 0)).sum(1)


def _even(c: np.ndarray, steps: int = 4) -> np.ndarray:
    """Places along curves, some to each."""
    t = np.linspace(0, 1, steps, endpoint=False)[:, None]
    return np.einsum("tk,nkd->ntd", np.hstack([(1 - t) ** 3, 3 * t * (1 - t) ** 2, 3 * t ** 2 * (1 - t), t ** 3]), c)


def _grid(h) -> np.ndarray:
    points = _lies(h)[1]
    return np.stack(np.meshgrid(*np.linspace(points.min(0), points.max(0), 34)[1:-1].T), -1)


def painted_at(h) -> np.ndarray:
    """Places all over what a path paints."""
    at = _grid(h).reshape(-1, 2)
    return at[paints(h, at)]


def tone(h) -> np.ndarray | None:
    """The colour of a path as the film begins, of a gradient or a picture the mean. None where it isn't known."""
    if isinstance(h, ImageMobject):
        c = _painted(h, _grid(h), slice(None)).reshape(-1, 4)
        much = c[:, 3].sum()
        return (c[:, :3] * c[:, 3:]).sum(0) / much if much > 0 else None
    if h.node.fill_paint is not None and isinstance(h.node.fill_paint.node, ImagePaint):
        return None
    try:
        return np.array([as_it_begins(v) if isinstance(v, X.Expr) else float(v) for v in _colour(h, lambda n: n.base("fill_color")[:3])])
    except (NotImplementedError, ValueError):
        return None


def alike(a, b) -> bool:
    """Whether two paths have one plain colour: that of one value, or two that look the same."""
    if a.node.fill_paint is not None or b.node.fill_paint is not None:
        return False
    a, b = (h.node.base("fill_color")[:3] for h in (a, b))
    return all(v is w or not isinstance(v, X.Expr) and not isinstance(w, X.Expr) and abs(v - w) < SAME for v, w in zip(a, b))


def shades(a: np.ndarray | None, b: np.ndarray | None) -> bool:
    """Whether a colour is a shade of another."""
    if a is None or b is None:
        return False
    x, y = (float(v.max()) + .02 for v in (a, b))
    return LIGHT[0] < x / y < LIGHT[1] and float(np.abs((a + .02) / x - (b + .02) / y).max()) < SHADE


def largest(paths: list):
    return max(paths, key=lambda h: _area(_lies(h)[1]))


__all__ = ["alike", "largest", "painted_at", "paints", "shades", "tone"]
