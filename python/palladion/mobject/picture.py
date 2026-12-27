"""`ImageMobject`: a picture file, or an array of pixels, as an object (C2; package.fbs ImagePaint).

A rectangle painted with an image: it is placed, turned, faded, clipped and masked as any shape is, and `Create` or a corner
radius have no part in it. The pixels are the file's, decoded by the engine's own importer, as an `<image>` of an SVG is."""

from __future__ import annotations

import base64
import os

import numpy as np

from palladion import claims
from palladion.core import ImagePaint, PaintUse
from palladion.paint import node as _gradients
from palladion.paint.images import crop_of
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
    from palladion.shader.effects import refuse_as_colour

    refuse_as_colour(given, "picture")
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


class _Picture(PaintedShape):
    """A rectangle about the origin that is painted with a picture."""

    def _shows(self, paint: ImagePaint, width: float, height: float) -> None:
        """Paints it with `paint`, so large, its middle in the rectangle's."""
        self.node.add(paint)
        self.node.fill_paint = PaintUse(paint, (width, 0.0, 0.0, height, -width / 2, -height / 2), "user")
        self._drawn_points = self._pts


class FullFrame(_Picture):
    """What `scene.video`'s clip shows while it plays: it covers the scene's frame wherever the camera has it, what is wider or
    higher cut evenly at both sides. `ratio`: the picture's width over its height. A clip's, no object an author places."""

    def __init__(self, scene, ratio: float, *, key: str | None = None):
        super().__init__(fill_opacity=1, stroke_width=0, stroke_opacity=0, key=key)
        self._scene, (wide, high) = scene, map(float, scene.core.frame_size)
        x, y = wide / 2, high / 2
        self.set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])
        self._size = max(wide, high * ratio), max(high, wide / ratio)

    def _painted(self, paint: ImagePaint) -> None:
        self._shows(paint, *self._size)

    def _follow_camera(self) -> None:
        """Said during the compile: undoes what the 2D camera does to the picture."""
        from palladion.timeline.view import view_group

        view = view_group(self._scene)
        view.filled = True  # its place may be read (`timeline/view.py`)
        zoom = view.read("scale", 0)
        self.node.scale = (1 / zoom, 1 / zoom, 1.0)
        self.node.translation = (*(-view.read("translation", k) / zoom for k in (0, 1)), 0.0)


class ImageMobject(_Picture):
    """A picture: `P.ImageMobject("lake.png", height=4)`, a PNG, JPEG, GIF or WebP file beside the script, or an array of
    pixels. Without a size it has Manim's: a picture 1080 pixels high fills the frame's height. `pixelated=True` draws its
    pixels as squares. Cut it to a shape with `P.Layer(picture, clip=shape)`. `source=` says where it is from, as an
    `ImagePaint`'s does.

    What `scene.image(...)` gave is a picture too, its plate until it is bought.

    `crop=(x, y, width, height)`, in pixels from the upper left, takes that much of it as if it were the whole: one part of a
    sheet of them. `arm.at_pixel(x, y)` is where a pixel of the whole picture is."""

    _whole = _hugged = None

    def __init__(self, filename_or_array, scale_to_resolution: int = 1080, invert: bool = False, *, height: float | None = None,
                 width: float | None = None, crop=None, pixelated: bool = False, opacity: float = 1, source=None, unit=None, **kwargs):
        if height is not None and width is not None:
            raise ValueError("a picture keeps its proportions: give a height or a width, not both; `.stretch(...)` changes them")
        generated = filename_or_array if hasattr(filename_or_array, "as_picture") else None  # `scene.image`'s
        read = type(generated).as_picture if generated else _decoded if isinstance(filename_or_array, (str, bytes, os.PathLike)) else _pixels
        pixels = read(filename_or_array)
        left, top = 0, 0
        if crop is not None:
            left, top, w, h = box = crop_of(crop)
            if left + w > pixels.shape[1] or top + h > pixels.shape[0]:
                raise ValueError(f"crop={box}: the picture is {pixels.shape[1]} by {pixels.shape[0]} pixels")
            pixels = np.ascontiguousarray(pixels[top:top + h, left:left + w])
        if invert:
            pixels = np.dstack([255 - pixels[:, :, :3], pixels[:, :, 3]])
        super().__init__(fill_opacity=opacity, stroke_width=0, stroke_opacity=0, **kwargs)
        self._name = None if isinstance(filename_or_array, np.ndarray) else str(filename_or_array)
        high, wide = pixels.shape[:2]
        if height is None:
            # Of a generated one its final's pixels count, so that nothing moves when that takes the place of its draft or its plate.
            tall = high if generated is None or crop is not None else generated.size[1]
            height = 8 * tall / scale_to_resolution if width is None else width * high / wide
        x, y = height * wide / high / 2, height / 2
        self.set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])
        paint = ImagePaint(pixels, pixelated=pixelated)
        paint.pixels.flags.writeable = False
        paint.claims = claims.whole("ImageMobject(...)", source, unit)
        self._shows(paint, 2 * x, 2 * y)
        if (box := trimmed(pixels[:, :, 3])) is not None:
            self._keep(*box)
        self._whole = left, top, wide, high

    def _keep(self, left: int, top: int, right: int, bottom: int) -> None:
        """Of its pixels the package has those of this box, where they lie. It is as large as it was: past them the outermost ones go on, which show
        nothing where the rest is empty."""
        use = self.node.fill_paint
        pixels = use.node.pixels
        high, wide = pixels.shape[:2]
        if (right - left) * (bottom - top) >= wide * high:
            return
        use.node.whole = use.node.__dict__.get("whole", pixels)
        use.node.pixels = np.ascontiguousarray(pixels[top:bottom, left:right])
        use.node.pixels.flags.writeable = False
        self.node.fill_paint = PaintUse(use.node, _gradients._through(use.place, ((right - left) / wide, 0.0, 0.0, (bottom - top) / high, left / wide,
                                                                                  1 - bottom / high)), "user")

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
        """Its outline goes close round what is painted, as something bends it, and of its pixels it keeps those within that."""
        if self._hugged is not None:
            return
        use = self.node.fill_paint
        self._hugged = True
        if not isinstance(use.place, tuple) or (rings := outline(use.node.pixels[:, :, 3])) is None:
            return
        a, b, c, d, x, y = use.place
        high, wide = use.node.pixels.shape[:2]
        corners = np.concatenate(rings) * (wide, high)
        (left, low), (right, up) = np.floor(corners.min(0)).astype(int), np.ceil(corners.max(0)).astype(int)
        self._keep(left, high - up, right, high - low)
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
        paint = ImagePaint(use.node.pixels, pixelated=use.node.pixelated, tinted=True)
        self.node.add(paint)
        self.node.fill_paint = PaintUse(paint, use.place, "user")
        self._drawn_points = over._drawn_points

    def fade_to(self, color, alpha: float, family: bool = True):
        return self  # the picture gets another film, which lies over this one


__all__ = ["ImageMobject"]
