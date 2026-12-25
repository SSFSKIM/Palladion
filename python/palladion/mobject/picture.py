"""`ImageMobject`: a picture file, or an array of pixels, as an object (C2; package.fbs ImagePaint).

A rectangle painted with an image: it is placed, turned, faded, clipped and masked as any shape is, and `Create` or a corner
radius have no part in it. The pixels are the file's, decoded by the engine's own importer, as an `<image>` of an SVG is."""

from __future__ import annotations

import base64
import os

import numpy as np

from palladion.core import ImagePaint, PaintUse
from palladion.paint import node as _gradients
from palladion.paint.opaque import outline, trimmed

from .svg import PaintedShape, _file
from .vmobject import VMobject

_KINDS = ((b"\x89PNG", "png"), (b"\xff\xd8\xff", "jpeg"), (b"GIF8", "gif"), (b"RIFF", "webp"))


def _decoded(given) -> np.ndarray:
    from .typeset import measure_provider

    name, data = _file(given)
    kind = next((k for start, k in _KINDS if data.startswith(start)), None)
    if kind is None:
        raise ValueError(f"{name}: a picture is a PNG, a JPEG, a GIF or a WebP file"
                         + ("; for an SVG file there is `P.SVGMobject`" if data.lstrip()[:1] == b"<" else ""))
    svg = (b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><image width="1" height="1" preserveAspectRatio="none" '
           b'href="data:image/' + kind.encode() + b";base64," + base64.b64encode(data) + b'"/></svg>')
    images = measure_provider().import_svg(svg, name=name, height=1).images
    if not images:
        raise ValueError(f"{name} cannot be read as a picture")
    return np.frombuffer(images[0].pixels, np.uint8).reshape(images[0].height, images[0].width, 4)


def _pixels(given) -> np.ndarray:
    """An array of pixels as RGBA bytes: grey, RGB or RGBA; numbers of a float array run from 0 to 1."""
    a = np.asarray(given)
    if a.ndim == 2:
        a = a[:, :, None]
    if a.ndim != 3 or a.shape[2] not in (1, 3, 4) or not a.size:
        raise ValueError(f"a picture is height by width, by 3 or 4 colours, not an array of shape {np.shape(given)}")
    if a.dtype.kind == "f":
        a = np.rint(np.clip(a, 0, 1) * 255)
    elif a.dtype.kind not in "iub" or a.min() < 0 or a.max() > 255:
        raise ValueError(f"the pixels of a picture are 0 to 255, or 0.0 to 1.0, not {a.dtype}")
    a = (a * 255 if a.dtype.kind == "b" else a).astype(np.uint8)
    if a.shape[2] == 1:
        a = np.repeat(a, 3, axis=2)
    return a if a.shape[2] == 4 else np.dstack([a, np.full(a.shape[:2], 255, np.uint8)])


def _box(crop) -> tuple:
    box = tuple(int(round(v)) for v in crop)
    if len(box) != 4 or min(box) < 0 or 0 in box[2:]:
        raise ValueError(f"crop={box!r}: x, y, width and height in pixels, from the picture's upper left corner")
    return box


class ImageMobject(PaintedShape):
    """A picture: `P.ImageMobject("lake.png", height=4)`, a PNG, JPEG, GIF or WebP file beside the script, or an array of
    pixels. Without a size it has Manim's: a picture 1080 pixels high fills the frame's height. `pixelated=True` draws its
    pixels as squares. Cut it to a shape with `P.Layer(picture, clip=shape)`.

    `crop=(x, y, width, height)`, in pixels from the upper left, takes that much of it as if it were the whole: one part of a
    sheet of them. `arm.at_pixel(x, y)` is where a pixel of the whole picture is."""

    _whole = _hugged = None

    def __init__(self, filename_or_array, scale_to_resolution: int = 1080, invert: bool = False, *, height: float | None = None,
                 width: float | None = None, crop=None, pixelated: bool = False, opacity: float = 1, **kwargs):
        if height is not None and width is not None:
            raise ValueError("a picture keeps its proportions: give a height or a width, not both; `.stretch(...)` changes them")
        read = _decoded if isinstance(filename_or_array, (str, bytes, os.PathLike)) else _pixels
        pixels = read(filename_or_array)
        left, top = 0, 0
        if crop is not None:
            left, top, w, h = box = _box(crop)
            if left + w > pixels.shape[1] or top + h > pixels.shape[0]:
                raise ValueError(f"crop={box}: the picture is {pixels.shape[1]} by {pixels.shape[0]} pixels")
            pixels = np.ascontiguousarray(pixels[top:top + h, left:left + w])
        if invert:
            pixels = np.dstack([255 - pixels[:, :, :3], pixels[:, :, 3]])
        super().__init__(fill_opacity=opacity, stroke_width=0, stroke_opacity=0, **kwargs)
        self._name = None if isinstance(filename_or_array, np.ndarray) else str(filename_or_array)
        high, wide = pixels.shape[:2]
        if height is None:
            height = 8 * high / scale_to_resolution if width is None else width * high / wide
        x, y = height * wide / high / 2, height / 2
        self.set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])
        self._show(ImagePaint(pixels, pixelated=pixelated), (2 * x, 0.0, 0.0, 2 * y, -x, -y))
        self._trim(64)
        self._drawn_points = self._pts
        self._whole = left, top, wide, high

    def _show(self, paint: ImagePaint, place: tuple) -> None:
        paint.pixels.flags.writeable = False
        self.node.add(paint)
        self.node.fill_paint = PaintUse(paint, place, "user")

    def _trim(self, rim: int) -> None:
        """Keeps no pixels in the package of what is empty about the painting."""
        use = self.node.fill_paint
        pixels = use.node.pixels
        if not isinstance(use.place, tuple) or (box := trimmed(pixels[:, :, 3], rim)) is None:
            return
        (x, y, w, h), (high, wide) = box, pixels.shape[:2]
        use.node.whole = use.node.__dict__.get("whole", pixels)
        use.node.pixels = np.ascontiguousarray(pixels[y:y + h, x:x + w])
        use.node.pixels.flags.writeable = False
        self.node.fill_paint = PaintUse(use.node, _gradients._through(use.place, (w / wide, 0.0, 0.0, h / high, x / wide, 1 - (y + h) / high)), "user")

    def get_pixel_array(self) -> np.ndarray:
        """Its pixels: height by width by 4, 0 to 255."""
        paint = self.node.fill_paint.node
        return paint.__dict__.get("whole", paint.pixels)

    def fade_to(self, color, alpha: float, family: bool = True):
        """Goes `alpha` of the way to a colour, what is empty staying so: `arm.copy().fade_to("#3b2145", .4)` is the arm on the far side. A film
        of the colour lies over it, by the picture's own pixels, so it costs none of its own."""
        if self._bent is not None:
            raise NotImplementedError(f"fade_to on {self!r}, which bends with a figure: lay the colour on it before it joins the figure")
        members = list(self._submobjects) if family else []
        self.add(_Film(self, color, alpha))
        for m in members:
            m.fade_to(color, alpha)
        return self

    def at_pixel(self, x: float, y: float) -> np.ndarray:
        """Where a pixel of the picture is in the scene now: `x` to the right and `y` down from the upper left corner of the whole
        picture, whatever was cropped of it."""
        if self._hugged is not None or self._bent is not None:
            raise ValueError(f"{self!r} is on a figure, which bends it: ask where a pixel is before you put it there, and mark the place")
        left, top, wide, high = self._whole
        low, right, _, up = self.points[::4][:4]  # its corners, from the lower left
        return low + (right - low) * ((x - left) / wide) + (up - low) * (1 - (y - top) / high)

    def _hug(self) -> None:
        """Its outline goes close round what is painted, as something bends it."""
        if self._hugged is not None:
            return
        use = self.node.fill_paint
        self._hugged = True
        self._trim(8)
        use = self.node.fill_paint
        if not isinstance(use.place, tuple) or (rings := outline(use.node.pixels[:, :, 3])) is None:
            return
        a, b, c, d, x, y = use.place
        points, breaks = [], []
        for ring in rings:
            at = np.column_stack([ring @ (a, c) + x, ring @ (b, d) + y, np.zeros(len(ring))])
            to = np.roll(at, -1, 0)
            breaks.append(4 * len(ring))
            points.append(np.stack([at, at + (to - at) / 3, at + (to - at) * 2 / 3, to], 1).reshape(-1, 3))
        self._drawn_points = None  # the picture stays where it is
        self._set_points(np.concatenate(points), breaks=tuple(np.cumsum(breaks)[:-1].tolist()))

    def __repr__(self) -> str:
        return f"<ImageMobject{'' if self._name is None else f' {self._name!r}'}>"


class _Film(ImageMobject):
    """One colour as opaque as a picture is, that lies over it (`ImageMobject.fade_to`). How much of it there is, is its node's own opacity, so
    that `set_opacity` on the picture fades both alike; its colour stays, as the picture's do."""

    def __init__(self, over: ImageMobject, color, alpha: float):
        over._fold()
        VMobject.__init__(self, fill_color=color, fill_opacity=1, stroke_width=0, stroke_opacity=0)
        self._name, self._whole, self._hugged = over._name, over._whole, over._hugged
        self._set_points(np.array(over._pts), breaks=over._breaks)
        self.set_fill(opacity=over.get_fill_opacity())
        self.node.opacity = alpha
        use = over.node.fill_paint
        self._show(ImagePaint(use.node.pixels, pixelated=use.node.pixelated, tinted=True), use.place)
        self._drawn_points = over._drawn_points

    def fade_to(self, color, alpha: float, family: bool = True):
        return self  # the picture gets another film, which lies over this one


__all__ = ["ImageMobject"]
