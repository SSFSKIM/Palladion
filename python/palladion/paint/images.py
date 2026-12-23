"""`ImagePaint`: a picture as an author writes it for a colour (C2): paper, cloth, a photograph, a brush's own texture.

Like a gradient it is a value: a shape that takes one gets a node of its own for it (`paint/node.py`). It lies as the shape
stands before the timeline, and from there on it goes with its shape."""

from __future__ import annotations

import math
import os

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.theme.colors import color as _color

from .gradients import SPREADS, Paint, _number, _vector


def _positive(v, what: str):
    v = _number(v, what)
    if isinstance(v, float) and v <= 0:
        raise ValueError(f"{what} is more than 0, not {v:g}")
    return v


def _as_ink(pixels: np.ndarray) -> np.ndarray:
    """The pixels of a picture that is to have one colour: as opaque as they are, or in one that has no transparency as
    dark."""
    alpha = pixels[:, :, 3]
    if (alpha == 255).all():
        alpha = 255 - np.rint(pixels[:, :, :3] @ np.array([.2126, .7152, .0722])).astype(np.uint8)
    return np.dstack([np.full((*alpha.shape, 3), 255, np.uint8), alpha])


class ImagePaint(Paint):
    """A picture as a colour: `P.Circle(fill_color=P.ImagePaint("face.jpg"), fill_opacity=1)`. A PNG, JPEG, GIF or WebP
    file beside the script, or an array of pixels.

    It covers the shape, in its own proportions, from the middle. `width=3` (or `height=`) makes one picture 3 units wide
    and repeats it: paper, cloth, a wall. Both of them stretch it, and `repeat=4` is a quarter of the size that covers.
    `offset=(.5, 0)` slides it by half a picture, along its own width, and `angle=` turns it about its middle; these four may follow a tracker
    or `X.time()`, and `.animate.set_fill(P.ImagePaint(same, offset=(1, 0)))` moves it.

    `across=` a group lays one picture over all of it: give each shape the same paint. `at=`, a point of the scene, is where
    its middle lies. `spread` is what lies past its edges: "repeat" for one that has a size, "reflect" (a photograph of
    paper has no seam then) or "pad", its outermost pixels; or two of them, across and up.
    `color=` paints in one colour where the picture is opaque, or dark in one without transparency: a brush, a stamp.
    `pixelated=True` keeps its pixels square."""

    def __init__(self, image, *, width=None, height=None, repeat=None, offset=(0, 0), angle=0, at=None, across=None,
                 spread=None, color=None, pixelated: bool = False):
        from palladion.mobject.picture import _decoded, _pixels

        named = isinstance(image, (str, bytes, os.PathLike))
        self.pixels, self.name = (_decoded if named else _pixels)(image), str(image) if named else "an array"
        self.color = None if color is None else _color(color)
        if self.color is not None:
            self.pixels = _as_ink(self.pixels)
        self.pixels.flags.writeable = False
        if repeat is not None and (width is not None or height is not None):
            raise ValueError("width and height, or repeat, say how large a picture is: give one of them")
        high, wide = self.pixels.shape[:2]
        self.ratio = wide / high
        if width is not None or height is not None:
            w, h = (None if v is None else _positive(v, f"a picture's {n}") for n, v in (("width", width), ("height", height)))
            self.sized, self.scale = "units", (h * self.ratio if w is None else w, w / self.ratio if h is None else h)
        elif isinstance(repeat, (tuple, list)):
            a, b = (_positive(v, "repeat") for v in repeat)
            self.sized, self.scale = "box", (1 / a, 1 / b)
        else:
            n = _positive(1 if repeat is None else repeat, "repeat")
            self.sized, self.scale = "cover", (1 / n, 1 / self.ratio / n)
        self.offset, self.angle = _vector(offset, "offset"), _number(angle, "angle")
        if self.sized == "box" and (isinstance(self.angle, Expr) or self.angle):
            raise ValueError("repeat=(a, b) stretches a picture to its shape, which cannot turn it too: give width=, or one "
                             "number for repeat")
        self.at, self.across = None if at is None else tuple(float(v) for v in _vector(at, "at")), across
        if spread is None:  # one that covers its shape has no other side to show at its edge
            spread = "reflect" if self.sized == "cover" and repeat is None else "repeat"
        self.spread = (spread, spread) if isinstance(spread, str) else tuple(spread)
        if len(self.spread) != 2 or not set(self.spread) <= set(SPREADS):
            raise ValueError(f"spread is one of {', '.join(map(repr, SPREADS))}, or two of them, not {spread!r}")
        self.pixelated = bool(pixelated)

    def __repr__(self) -> str:
        return f"ImagePaint({self.name!r})"

    def _numbers(self) -> list:
        return [*self.scale, *self.offset, self.angle, *(self.color or ())]

    def __eq__(self, other) -> bool:
        if not isinstance(other, ImagePaint):
            return NotImplemented
        return self is other or not any(isinstance(x, Expr) for p in (self, other) for x in p._numbers()) and \
            self._numbers() == other._numbers() and self.differs(other) is None

    __hash__ = object.__hash__

    def differs(self, other: ImagePaint) -> str | None:
        """What keeps a paint from turning into another: all but its numbers is fixed for a scene."""
        if self.pixels is not other.pixels and not np.array_equal(self.pixels, other.pixels):
            return "are different pictures"
        if (self.color is None) != (other.color is None):
            return "are a picture in its own colours and one in a colour"
        if self.spread != other.spread or self.pixelated != other.pixelated:
            return "differ in spread or pixelated, which are fixed for the scene"
        if (self.sized, self.at, self.across) != (other.sized, other.at, other.across):
            return ("lie in different places: size both alike, by width and height or by repeat, with one at= and one across=, "
                    "and move them by offset=")
        return None

    # A picture is (0, 0) to (1, 1) in its node's space. The node's scale, angle and translation take it to a space whose
    # origin is the middle of where it lies.
    def moves(self) -> tuple[tuple, tuple, tuple]:
        """The translation, angle and scale of its node."""
        return corner(self.offset, self.angle, self.scale), (self.angle,), (*self.scale, 1.0)

    def moved(self, translation, angle, scale, color) -> ImagePaint:
        """The same picture, where a node with these numbers has it."""
        out = object.__new__(ImagePaint)
        out.__dict__.update(self.__dict__)
        out.offset = slid(translation, angle, scale)
        out.angle, out.scale = angle, tuple(scale[:2])
        out.color = None if self.color is None else color
        return out


def _turn(angle) -> tuple:
    return (X.cos(angle), X.sin(angle)) if isinstance(angle, Expr) else (math.cos(angle), math.sin(angle))


def corner(offset, angle, scale) -> tuple:
    """Where the lower left corner of a picture is that is turned by `angle` and as large as `scale`, its middle `offset`
    pictures from the origin along its own sides."""
    c, s = _turn(angle)
    x, y = ((o - .5) * n for o, n in zip(offset, scale))
    return c * x - s * y, s * x + c * y, 0.0


def slid(at, angle, scale) -> tuple:
    """The offset of a picture whose lower left corner is `at`."""
    c, s = _turn(angle)
    out = (c * at[0] + s * at[1]) / scale[0] + .5, (c * at[1] - s * at[0]) / scale[1] + .5
    return out if any(isinstance(v, Expr) for v in out) else tuple(round(v, 12) + 0.0 for v in out)


__all__ = ["ImagePaint"]
