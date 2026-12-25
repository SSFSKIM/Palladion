"""`ImageMobject`: a picture file, or an array of pixels, as an object (C2; package.fbs ImagePaint).

A rectangle painted with an image: it is placed, turned, faded, clipped and masked as any shape is, and `Create` or a corner
radius have no part in it. The pixels are the file's, decoded by the engine's own importer, as an `<image>` of an SVG is."""

from __future__ import annotations

import base64
import os

import numpy as np

from palladion import claims
from palladion.core import ImagePaint, PaintUse

from .svg import PaintedShape, _file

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


class ImageMobject(PaintedShape):
    """A picture: `P.ImageMobject("lake.png", height=4)`, a PNG, JPEG, GIF or WebP file beside the script, or an array of
    pixels. Without a size it has Manim's: a picture 1080 pixels high fills the frame's height. `pixelated=True` draws its
    pixels as squares. Cut it to a shape with `P.Layer(picture, clip=shape)`. `source=` says where it is from, as an
    `ImagePaint`'s does."""

    def __init__(self, filename_or_array, scale_to_resolution: int = 1080, invert: bool = False, *, height: float | None = None,
                 width: float | None = None, pixelated: bool = False, opacity: float = 1, source=None, unit=None, **kwargs):
        if height is not None and width is not None:
            raise ValueError("a picture keeps its proportions: give a height or a width, not both; `.stretch(...)` changes them")
        read = _decoded if isinstance(filename_or_array, (str, bytes, os.PathLike)) else _pixels
        pixels = read(filename_or_array)
        if invert:
            pixels = np.dstack([255 - pixels[:, :, :3], pixels[:, :, 3]])
        super().__init__(fill_opacity=opacity, stroke_width=0, stroke_opacity=0, **kwargs)
        self._name = None if isinstance(filename_or_array, np.ndarray) else str(filename_or_array)
        high, wide = pixels.shape[:2]
        if height is None:
            height = 8 * high / scale_to_resolution if width is None else width * high / wide
        x, y = height * wide / high / 2, height / 2
        self.set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])
        paint = ImagePaint(pixels, pixelated=pixelated)
        paint.pixels.flags.writeable = False
        paint.claims = claims.whole("ImageMobject(...)", source, unit)
        self.node.add(paint)
        self.node.fill_paint = PaintUse(paint, (2 * x, 0.0, 0.0, 2 * y, -x, -y), "user")
        self._drawn_points = self._pts

    def get_pixel_array(self) -> np.ndarray:
        """Its pixels: height by width by 4, 0 to 255."""
        return self.node.fill_paint.node.pixels

    def __repr__(self) -> str:
        return f"<ImageMobject{'' if self._name is None else f' {self._name!r}'}>"


__all__ = ["ImageMobject"]
