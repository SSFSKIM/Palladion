"""`ImageMobject`: a picture file, or an array of pixels, as an object (C2; package.fbs ImagePaint).

A rectangle painted with an image: it is placed, turned, faded, clipped and masked as any shape is, and `Create` or a corner
radius have no part in it. The pixels are the file's, decoded by the engine's own importer, as an `<image>` of an SVG is, when
something asks for them: until then a picture is as large as its file says."""

from __future__ import annotations

import base64
import hashlib
import math
import os
import struct
import threading
import weakref
from dataclasses import dataclass, replace
from functools import cached_property
from pathlib import Path

import numpy as np

from palladion import claims
from palladion.core import ImagePaint, PaintUse
from palladion.core.pictures import File, Look, Unread, look, trimmed
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.paint import node as _gradients
from palladion.paint.images import crop_of
from palladion.paint.opaque import outline

from .svg import PaintedShape, _file_of
from .vmobject import VMobject

_KINDS = ((b"\x89PNG", "png"), (b"\xff\xd8\xff", "jpeg"), (b"GIF8", "gif"), (b"RIFF", "webp"))


@dataclass(frozen=True, eq=False)
class _File:
    """A picture's file, or a part of the picture (`crop`), its colours turned over where it is `inverted`."""

    name: str
    data: bytes
    kind: str
    site: tuple
    path: Path | None = None
    crop: tuple | None = None
    inverted: bool = False
    whole: _File | None = None  # what it is a part of, with the same `data`

    @cached_property
    def digest(self) -> str:
        return hashlib.sha256(self.data).hexdigest() if self.whole is None else self.whole.digest

    @property
    def file(self) -> File | None:
        return None if self.inverted else File(self.digest, self.data, *(self.crop or (0, 0))[:2], self.name, self.path)

    def showing(self, crop: tuple | None, inverted: bool) -> _File:
        return replace(self, crop=crop, inverted=inverted, whole=self.whole or self)

    def part(self, left: int, top: int, right: int, bottom: int) -> _File:
        x, y = (self.crop or (0, 0))[:2]
        return self.showing((x + left, y + top, right - left, bottom - top), self.inverted)

    @staticmethod
    def read(given) -> list[np.ndarray]:
        return _read(given)

    @staticmethod
    def look(given) -> list[Look]:
        return _looks(given)


_OPEN: weakref.WeakValueDictionary = weakref.WeakValueDictionary()  # each file that something shows, by how it is on the disk: read once for all


_OPENING = threading.Lock()


def _version(path: Path, f) -> tuple:
    st = os.fstat(f.fileno())
    return str(path), st.st_dev, st.st_ino, st.st_size, st.st_mtime_ns, st.st_ctime_ns


def _found(given) -> _File:
    name, path = _file_of(given)
    with _OPENING, path.open("rb") as f:
        while (whole := _OPEN.get(as_it_is := _version(path, f))) is None:
            f.seek(0)
            data = f.read()
            if _version(path, f) != as_it_is:
                continue  # somebody writes to it
            kind = next((k for start, k in _KINDS if data.startswith(start)), None)
            if kind is None:
                raise ValueError(f"{name}: a picture is a PNG, a JPEG, a GIF or a WebP file"
                                 + ("; for an SVG file there is `P.SVGMobject`" if data.lstrip()[:1] == b"<" else ""))
            whole = _OPEN[as_it_is] = _File(name, data, kind, call_site(), path)
            break
    return replace(whole, name=name, site=call_site(), whole=whole)


def _size(file: _File) -> tuple[int, int] | None:
    """How wide and high a picture's file says it is; None where it doesn't say so where it should."""
    d = file.data
    try:
        if file.kind == "png":
            wide, high = struct.unpack(">II", d[16:24]) if d[12:16] == b"IHDR" else (0, 0)
        elif file.kind == "gif":
            wide, high = struct.unpack("<HH", d[6:10])
        elif file.kind == "jpeg":
            at = 2
            while not (0xC0 <= (mark := d[at + 1]) <= 0xCF and mark not in (0xC4, 0xC8, 0xCC)):  # the frame's own header
                if d[at] != 0xFF or mark == 0xDA:
                    return None
                at += 1 if mark == 0xFF else 2 + struct.unpack(">H", d[at + 2:at + 4])[0]
            high, wide = struct.unpack(">HH", d[at + 5:at + 9])
        elif len(d) < 30:
            return None
        elif d[12:16] == b"VP8X":
            wide, high = (1 + int.from_bytes(d[k:k + 3], "little") for k in (24, 27))
        elif d[12:16] == b"VP8L":
            bits = int.from_bytes(d[21:25], "little")
            wide, high = 1 + (bits & 0x3FFF), 1 + (bits >> 14 & 0x3FFF)
        else:
            wide, high = (v & 0x3FFF for v in struct.unpack("<HH", d[26:30]))
    except (IndexError, struct.error):
        return None
    return (wide, high) if wide and high else None


def _read(files) -> list[np.ndarray]:
    """The pixels of each. A file that several show parts of is read once, those not kept from an earlier run
    (palladion/results) side by side, by the engine's own importer."""
    from palladion import results

    from .typeset import measure_provider

    who, provider = _by_content(files), measure_provider()
    each, places, out = [files[ks[0]] for ks in who.values()], list(who.values()), [None] * len(files)
    for at, pixels in results.each_by_content("images", [f"{provider.build_id}-{name}" for name in who], lambda some: _decoded(provider, [each[k] for k in some]),
                                              [_room(f) for f in each], keeps=bool(provider.build_id)):
        for k in places[at]:
            out[k] = _part(pixels, files[k])
        pixels = None  # the whole of a sheet isn't held while others are read
    return out


def _looks(files) -> list[Look]:
    """What is to be seen of each. That alone is kept of them: their pixels are read by who draws them."""
    from palladion import results

    from .typeset import measure_provider

    provider = measure_provider()

    def seen(places) -> list[np.ndarray]:
        some, out = [files[k] for k in places], [None] * len(places)
        who = _by_content(some)
        for ks, pixels in zip(who.values(), _decoded(provider, [some[ks[0]] for ks in who.values()]), strict=True):
            for k in ks:
                opaque, box = look(_part(pixels, some[k]))
                out[k] = np.array([opaque, *(box or (0,) * 4)], np.int32)
        return out

    keys: dict[str, list[int]] = {}
    for name, ks in _by_content(files).items():
        for k in ks:
            keys.setdefault(f"{provider.build_id}-{name}-{files[k].crop}", []).append(k)
    out, places = [None] * len(files), list(keys.values())
    first = [files[ks[0]] for ks in places]
    for at, said in results.each_by_content("looks at images", list(keys), lambda some: seen([places[k][0] for k in some]), [_room(f) for f in first],
                                            keeps=bool(provider.build_id), of=[f.digest for f in first]):
        opaque, *box = said.tolist()
        for k in places[at]:
            out[k] = Look(bool(opaque), tuple(box) if any(box) else None)
    return out


def _by_content(files) -> dict[str, list[int]]:
    """The places of those of one file, by what it holds."""
    who: dict[str, list[int]] = {}
    for k, f in enumerate(files):
        who.setdefault(f.digest, []).append(k)
    return who


def _room(f: _File) -> int:
    return 4 * math.prod(_size(f) or (0, 0))


def _decoded(provider, files) -> list[np.ndarray]:
    made = provider.import_svgs([
        b'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 1 1"><image width="1" height="1" preserveAspectRatio="none" '
        b'href="data:image/' + f.kind.encode() + b";base64," + base64.b64encode(f.data) + b'"/></svg>' for f in files])
    return [_whole(f, picture) for f, picture in zip(files, made, strict=True)]


def _whole(f: _File, picture) -> np.ndarray:
    image = None if isinstance(picture, Exception) or not picture.images else picture.images[0]
    if image is None or (image.width, image.height) != _size(f):
        raise DiagnosticError("PICTURE_UNREADABLE", f"{f.name} cannot be read as a picture", *f.site)
    return np.frombuffer(image.pixels, np.uint8).reshape(image.height, image.width, 4)


def _part(pixels: np.ndarray, f: _File) -> np.ndarray:
    if f.crop is not None:
        left, top, wide, high = f.crop
        pixels = pixels[top:top + high, left:left + wide]
        pixels = pixels if f.inverted else pixels.copy()  # and not a look into the whole sheet, which would stay
    return _turned_over(pixels) if f.inverted else pixels


def _turned_over(pixels: np.ndarray) -> np.ndarray:
    return np.dstack([255 - pixels[:, :, :3], pixels[:, :, 3]])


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
    sheet of them. `arm.at_pixel(x, y)` is where a pixel is, counted in the whole sheet as those of `crop` are."""

    _whole = _hugged = None

    def __init__(self, filename_or_array, scale_to_resolution: int = 1080, invert: bool = False, *, height: float | None = None,
                 width: float | None = None, crop=None, pixelated: bool = False, opacity: float = 1, source=None, unit=None, **kwargs):
        if height is not None and width is not None:
            raise ValueError("a picture keeps its proportions: give a height or a width, not both; `.stretch(...)` changes them")
        generated = filename_or_array if hasattr(filename_or_array, "as_picture") else None  # `scene.image`'s
        if generated is None and isinstance(filename_or_array, (str, bytes, os.PathLike)):
            pixels, file = None, _found(filename_or_array)
            if (size := _size(file)) is None:
                raise DiagnosticError("PICTURE_UNREADABLE", f"{file.name} cannot be read as a picture", *file.site)
            wide, high = size
        else:
            pixels = type(generated).as_picture(generated) if generated else _pixels(filename_or_array)
            high, wide = pixels.shape[:2]
        left, top = 0, 0
        if crop is not None:
            left, top, w, h = box = crop_of(crop)
            if left + w > wide or top + h > high:
                raise ValueError(f"crop={box}: the picture is {wide} by {high} pixels")
            wide, high, crop = w, h, box
        if pixels is None:
            pixels = Unread((high, wide, 4), file.showing(crop, bool(invert)))
        else:
            if crop is not None:
                pixels = pixels[top:top + high, left:left + wide].copy()
            if invert:
                pixels = _turned_over(pixels)
        super().__init__(fill_opacity=opacity, stroke_width=0, stroke_opacity=0, **kwargs)
        self._name = None if isinstance(filename_or_array, np.ndarray) else str(filename_or_array)
        if height is None:
            # Of a generated one its final's pixels count, so that nothing moves when that takes the place of its draft or its plate.
            tall = high if generated is None or crop is not None else generated.size[1]
            height = 8 * tall / scale_to_resolution if width is None else width * high / wide
        x, y = height * wide / high / 2, height / 2
        self.set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])
        paint = ImagePaint(pixels, pixelated=pixelated, trims=True)
        if paint.unread is None:
            paint.pixels.flags.writeable = False
        paint.claims = claims.whole("ImageMobject(...)", source, unit)
        self._shows(paint, 2 * x, 2 * y)
        self._whole = left, top, wide, high

    def _keep(self, left: int, top: int, right: int, bottom: int) -> None:
        """Of its pixels it has only those of this box from here on, where they lie. It is as large as it was: past them the outermost ones go on, which show
        nothing where the rest is empty."""
        use = self.node.fill_paint
        pixels = use.node.pixels
        high, wide = pixels.shape[:2]
        if (right - left) * (bottom - top) >= wide * high:
            return
        use.node.whole = use.node.__dict__.get("whole", pixels)
        if use.node.unread is not None:
            use.node.pixels = use.node.unread.part(left, top, right, bottom)
        else:
            use.node.pixels = np.ascontiguousarray(pixels[top:bottom, left:right])
            use.node.pixels.flags.writeable = False
        use.node.trims = False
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
        self._hugged = True
        if isinstance(self.node.fill_paint.place, tuple) and (box := trimmed(self.node.fill_paint.node.pixels[:, :, 3])) is not None:
            self._keep(*box)
        use = self.node.fill_paint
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
        paint = ImagePaint(use.node.unread or use.node.pixels, pixelated=use.node.pixelated, tinted=True, trims=use.node.trims)
        self.node.add(paint)
        self.node.fill_paint = PaintUse(paint, use.place, "user")
        self._drawn_points = over._drawn_points

    def fade_to(self, color, alpha: float, family: bool = True):
        return self  # the picture gets another film, which lies over this one


__all__ = ["ImageMobject"]
