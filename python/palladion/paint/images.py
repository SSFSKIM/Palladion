"""`ImagePaint`: a picture as an author writes it for a colour (C2, C5): paper, cloth, a photograph, a brush's own texture, and
what a 3D surface is made of.

Like a gradient it is a value: a shape that takes one gets a node of its own for it (`paint/node.py`), and so does a surface
(`three_d/images.py`). On a shape it lies as the shape stands when it is given, and from there on it goes with it."""

from __future__ import annotations

import copy
import math
import os
from pathlib import Path

import numpy as np

from palladion import claims
from palladion import expr as X
from palladion.core import ImagePaint as Node
from palladion.core.pictures import Later
from palladion.expr import Expr, call_site
from palladion.theme.colors import color as _color
from palladion.theme.colors import interpolate_color

from .gradients import SPREADS, Paint, _number, _vector


def _positive(v, what: str):
    v = _number(v, what)
    if isinstance(v, float) and v <= 0:
        raise ValueError(f"{what} is more than 0, not {v:g}")
    return v


def crop_of(crop) -> tuple:
    """`crop=(x, y, width, height)` of a picture in whole pixels."""
    try:
        out = tuple(int(round(v)) for v in crop)
    except (TypeError, ValueError, OverflowError):
        out = ()
    if len(out) != 4 or min(out) < 0 or 0 in out[2:]:
        raise ValueError(f"crop={crop!r}: x, y, width and height in pixels, from the picture's upper left corner")
    return out


def _read(image) -> np.ndarray:
    """The pixels of a file, one beside the script or an import (`palladion-materializer import`)."""
    from palladion import files
    from palladion.shader import source

    name = os.fsdecode(image)
    site = call_site()[0]
    try:
        blob = files.found(name, site)
    except files.FileUnread as e:
        try:
            blob = files.kept(name, files.beside(site))
        except files.FileUnread:
            raise FileNotFoundError(f"ImagePaint({name!r}): {e}. Put the picture beside the script, or in a directory there") from None
    with open(blob, "rb") as f:
        begins = f.read(4096)
    if begins.lstrip()[:1] == b"<":
        raise ValueError(f"ImagePaint({name!r}): a picture is a PNG, a JPEG, a WebP and the like; for an SVG file there is `P.SVGMobject`")
    return source.decoded(blob, f"ImagePaint({name!r})", Path(name).suffix)


def _array(image) -> np.ndarray:
    from palladion.mobject.picture import _pixels
    from palladion.shader import source

    return source.checked(_pixels(image), "ImagePaint(...)")


def _as_ink(pixels: np.ndarray) -> np.ndarray:
    """The pixels of a picture that is to have one colour: as opaque as they are, or in one that has no transparency as
    dark."""
    alpha = pixels[:, :, 3]
    if (alpha == 255).all():
        alpha = 255 - np.rint(pixels[:, :, :3] @ np.array([.2126, .7152, .0722])).astype(np.uint8)
    return np.dstack([np.full((*alpha.shape, 3), 255, np.uint8), alpha])


class ImagePaint(Paint):
    """A picture as a colour: `P.Circle(fill_color=P.ImagePaint("face.jpg"), fill_opacity=1)`. A PNG, JPEG or WebP
    file beside the script and what else ffmpeg reads, an array of pixels, or what `scene.image(...)` gave.

    It covers the shape, in its own proportions, from the middle. `width=3` (or `height=`) makes one picture 3 units wide
    and repeats it: paper, cloth, a wall. Both of them stretch it, and `repeat=4` is a quarter of the size that covers.
    `offset=(.5, 0)` slides it by half a picture, along its own width, and `angle=` turns it about its middle; these four may follow a tracker
    or `X.time()`, and `.animate.set_fill(P.ImagePaint(same, offset=(1, 0)))` moves it.

    It is laid on the shape as that stands when it is given, and goes with it from there: wherever the shape, or the figure or the group
    that it is in, is put, turned, scaled or mirrored, the picture is on it as it was. For one that stands still while the shape moves over
    it, as behind a window, have the shape cut it: `P.Layer(picture, clip=shape)`.

    `across=` a group lays one picture over all of it, as that stands before the first play: give each shape the same paint. `at=`, a point
    of the scene, is where its middle lies. `spread` is what lies past its edges: "repeat" for one that has a size, "reflect" (a photograph of
    paper has no seam then) or "pad", its outermost pixels; or two of them, across and up.
    `color=` paints in one colour where the picture is opaque, or dark in one without transparency: a brush, a stamp.
    `pixelated=True` keeps its pixels square. `crop=(x, y, width, height)`, in the picture's own pixels from its upper left
    corner, takes that much of it as if it were the whole picture: one drawing of a sheet.

    **On a 3D surface,** `P.Sphere(color=P.ImagePaint("earth.jpg"))`, it fills the surface's own square of u and v once, upright:
    round a sphere from pole to pole, round a cylinder's or a cone's side, on each face of a box, over the domain of a
    `ParametricSurface`, and by the `uvs=` of a `Mesh`. `repeat=4`, or `repeat=(8, 2)`: so many times across and up. It
    repeats where the surface closes and where `repeat`, a slide or a turn asks for more of it, and else pads. It has no
    `width`, `at`, `across` or `color` there. `strength`: of a `normal=`, how far it leans the surface; of an `occlusion=`,
    how much of it counts, up to 1. As `emission=` it is the light of each place: the lamps of a night side. Where the
    picture is not opaque the surface lets light through; with `alpha_cutoff=.5` it has holes instead, wherever the picture is
    under half opaque, and is solid elsewhere: leaves, a fence, lace.

    `source="NASA Blue Marble, December 2004"`, or a `P.Source`, says where the picture is from, and `unit=` what its values
    are in, where it is a map of numbers: the storyboard lists them, and nothing drawn depends on them."""

    def __init__(self, image, *, width=None, height=None, repeat=None, offset=(0, 0), angle=0, at=None, across=None,
                 spread=None, color=None, pixelated: bool = False, strength: float = 1.0,
                 alpha_cutoff: float | None = None, crop=None, source=None, unit=None):
        self._take(image)
        self.claims = claims.whole(repr(self), source, unit)
        if crop is not None:
            x, y, w, h = crop_of(crop)
            high, wide = self.pixels.shape[:2]
            if x + w > wide or y + h > high:
                raise ValueError(f"crop={crop!r} reaches past the picture's edge: {self.name} is {wide} pixels wide and {high} high")
            self.pixels = np.array(self.pixels[y:y + h, x:x + w], order="C")
            self.pixels.flags.writeable = False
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
            if len(repeat) != 2:
                raise ValueError(f"repeat is one number or two, across and up, not {repeat!r}")
            a, b = (_positive(v, "repeat") for v in repeat)
            self.sized, self.scale = "box", (1 / a, 1 / b)
        else:
            n = _positive(1 if repeat is None else repeat, "repeat")
            self.sized, self.scale = "cover", (1 / n, 1 / self.ratio / n)
        self.offset, self.angle = _vector(offset, "offset"), _number(angle, "angle")
        self.at, self.across = None if at is None else tuple(float(v) for v in _vector(at, "at")), across
        self.said_spread = (spread, spread) if spread is None or isinstance(spread, str) else tuple(spread)
        if len(self.said_spread) != 2 or not set(self.said_spread) <= {*SPREADS, None}:
            raise ValueError(f"spread is one of {', '.join(map(repr, SPREADS))}, or two of them, not {spread!r}")
        # One that covers its shape has no other side to show at its edge.
        own = "reflect" if self.sized == "cover" and repeat is None else "repeat"
        self.spread = tuple(s or own for s in self.said_spread)
        self.pixelated, self.strength = bool(pixelated), float(strength)
        self.alpha_cutoff = None if alpha_cutoff is None else float(alpha_cutoff)
        if self.alpha_cutoff is not None and not 0 < self.alpha_cutoff <= 1:
            raise ValueError(f"alpha_cutoff is the opacity under which there is a hole, over 0 and at most 1, not {alpha_cutoff!r}")

    def faded(self, to, share: float) -> "ImagePaint":
        """The picture with every pixel `share` of the way to the colour `to`, in encoded sRGB, as opaque as it is and laid as it is."""
        out = copy.copy(self)
        if self.color is not None:
            out.color = _color(interpolate_color(self.color, to, share))
            return out
        if any(isinstance(c, Expr) for c in (*to, share)):
            raise NotImplementedError(f"fade_to: {self!r} fades to a colour and by a share that are numbers, for its pixels are made once")
        of = np.array([float(c) for c in to]) * 255

        def fade(pixels: np.ndarray) -> np.ndarray:
            return np.dstack([np.rint(pixels[:, :, :3] * (1 - share) + of * share).clip(0, 255).astype(np.uint8), pixels[:, :, 3]])

        if isinstance(self._shown, Later):
            out.pixels = self._shown.through(fade)
            return out
        out.pixels = fade(self.pixels)
        out.pixels.flags.writeable = False
        return out

    @property
    def pixels(self) -> np.ndarray:
        """Height by width by 4. Of one that shows `Later` pixels, as they are by what the script has said so far."""
        return self._shown.pixels if isinstance(self._shown, Later) else self._shown

    def known(self) -> np.ndarray:
        """Pixels of its colours that no later line of the script changes."""
        return self._shown.like if isinstance(self._shown, Later) else self._shown

    @pixels.setter
    def pixels(self, pixels) -> None:
        self._shown = pixels

    def _take(self, image) -> None:
        """What it shows: its `pixels`, height by width by 4, and its `name`."""
        if hasattr(image, "as_picture"):  # what `scene.image` gave
            self.pixels, self.name = image.as_picture(), image.asset_id
            return
        named = isinstance(image, (str, bytes, os.PathLike))
        self.pixels, self.name = (_read if named else _array)(image), os.fsdecode(image) if named else "an array"

    def node(self, pixels=None, **how):
        """A paint of the package that shows it, or `pixels` made of it."""
        return Node(self._shown if pixels is None else pixels, **how)

    def on_a_shape(self) -> None:
        """Refuses what only a surface can do with it."""
        if self.sized == "box" and (isinstance(self.angle, Expr) or self.angle):
            raise ValueError("repeat=(a, b) stretches a picture to its shape, which cannot turn it too: give width=, or one "
                             "number for repeat")
        if self.alpha_cutoff is not None:
            raise ValueError(f"{self!r} has an alpha_cutoff, which cuts holes in a 3D surface: a flat shape is see-through "
                             "where its picture is. For an outline cut by a picture there is `P.Layer(shape, mask=...)`")
        if self.strength != 1:
            raise ValueError(f"{self!r} has a strength, which is a surface's normal= or occlusion='s: on a shape, fill_opacity= "
                             "says how much of it is seen")

    def __repr__(self) -> str:
        return f"{type(self).__name__}({self.name!r})"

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
        if self._shown is not other._shown and not np.array_equal(self.pixels, other.pixels):
            return "are different pictures"
        if (self.color is None) != (other.color is None):
            return "are a picture in its own colours and one in a colour"
        if (self.spread, self.pixelated, self.alpha_cutoff) != (other.spread, other.pixelated, other.alpha_cutoff):
            return "differ in spread, pixelated or alpha_cutoff, which are fixed for the scene"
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
        out = object.__new__(type(self))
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
