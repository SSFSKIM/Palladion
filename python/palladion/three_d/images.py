"""`ImagePaint`: a picture as what a 3D surface is made of (C5; package.fbs SurfaceMap)."""

from __future__ import annotations

import os
import tempfile
from dataclasses import replace
from pathlib import Path

import numpy as np

from palladion import expr as X
from palladion.core import ImagePaint as ImageNode
from palladion.core import PaintUse
from palladion.core.nodes import SPREADS, SURFACE_MAPS, SurfaceMap
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import fold

from .placing import is_live


def _refuse(message: str, fix: str):
    file, line = call_site()
    raise DiagnosticError("SURFACE_MAP_INVALID", message, file, line, fix=fix)


class ImagePaint:
    """A picture that lies on a surface: `P.Sphere(color=P.ImagePaint("earth.jpg"))`. A file beside the script (PNG, JPEG, WebP
    and what else ffmpeg reads), or an array of pixels, height by width by 3 or 4 bytes.

    It fills the surface's own square of u and v once, upright: round a sphere from pole to pole, round a cylinder's or a
    cone's side, on each face of a box, over the domain of a `ParametricSurface`, and by the `uvs=` of a `Mesh`.
    `repeat=4`, or `repeat=(8, 2)`: so many times across and up. `angle` turns it about the square's middle and `offset=(x, y)` slides
    it along its own width and height, in whole pictures, so that `offset=(X.time() / 4, 0)` comes round every 4 seconds; each
    may follow a value. `spread` is what lies past its edges:
    "pad", its outermost pixels; "repeat", itself again; "reflect", itself mirrored; or two of them, across and up. Not given,
    it repeats where the surface closes and where `repeat` or a turn asks for more of it, and else pads.
    `pixelated=True`: its pixels are squares when seen from near.

    Where a picture is not opaque the surface lets light through. With `cut=.5` it has holes instead, wherever the picture is
    under half opaque, and is solid elsewhere: leaves, a fence, lace.

    `strength`: of a `normal=`, how far it leans the surface; of an `occlusion=`, how much of it counts, up to 1."""

    def __init__(self, image, *, repeat=1, offset=(0, 0), angle=0, spread=None, pixelated: bool = False, strength: float = 1.0, cut: float | None = None):
        self.pixels = _pixels(image, call_site()[0])
        self.name = str(image) if isinstance(image, (str, os.PathLike)) else "an array"
        self.repeat = tuple(map(fold, repeat if isinstance(repeat, (tuple, list)) else (repeat, repeat)))
        self.offset, self.angle = tuple(map(fold, offset)), fold(angle)
        if len(self.repeat) != 2 or len(self.offset) != 2:
            _refuse(f"ImagePaint(repeat={repeat!r}, offset={offset!r})", "Give one number or two, across and up.")
        for r in self.repeat:
            if not is_live(r) and not float(r) > 0:
                _refuse(f"ImagePaint(repeat={repeat!r}): an image lies on a surface more than no times",
                        "Give repeat= numbers above 0, and spread=\"reflect\" for a mirrored one.")
        self.spread = (spread, spread) if spread is None or isinstance(spread, str) else tuple(spread)
        if len(self.spread) != 2 or any(s is not None and s not in SPREADS for s in self.spread):
            _refuse(f"ImagePaint(spread={spread!r})", 'Give "pad", "repeat" or "reflect", or two of them, across and up.')
        self.pixelated, self.strength = bool(pixelated), float(strength)
        self.cut = None if cut is None else float(cut)
        if self.cut is not None and not 0 < self.cut <= 1:
            _refuse(f"ImagePaint(cut={cut!r})", "Give the opacity under which there is a hole, over 0 and at most 1: cut=.5.")

    _LIES_ON_SURFACES = True  # what `set_color` knows it by

    def __repr__(self) -> str:
        return f"ImagePaint({self.name!r})"

    def _placed(self) -> tuple:
        """What says where it lies, to compare two by."""
        return self.repeat, self.offset, self.angle, self.spread, self.pixelated

    def node(self, pixels: np.ndarray, closes: tuple[bool, bool]) -> ImageNode:
        turned = is_live(self.angle) or bool(self.angle)
        more = [turned or is_live(r) or float(r) != 1 or is_live(o) or bool(o) for r, o in zip(self.repeat, self.offset)]
        wrap = tuple(s or ("repeat" if m or c else "pad") for s, m, c in zip(self.spread, more, closes))
        out = ImageNode(pixels, pixelated=self.pixelated, wrap=wrap)
        x, y = (o / r for o, r in zip(self.offset, self.repeat))
        if turned:  # about the middle, and it slides along its own ways
            c, s = X.cos(self.angle), X.sin(self.angle)
            x, y = c * (x - 0.5) - s * (y - 0.5) + 0.5, s * (x - 0.5) + c * (y - 0.5) + 0.5
            out.angle = fold(self.angle)
        if is_live(x) or is_live(y) or x or y:
            out.translation = (fold(x), fold(y), 0.0)
        if any(is_live(r) or float(r) != 1 for r in self.repeat):
            out.scale = (fold(1 / self.repeat[0]), fold(1 / self.repeat[1]), 1.0)
        return out


def _pixels(image, site: str) -> np.ndarray:
    from palladion import files
    from palladion.shader import source

    if isinstance(image, (str, os.PathLike)):
        try:
            data = files.read(image, files.beside(site))
        except files.FileUnread as e:
            _refuse(f"ImagePaint({str(image)!r}): {e}", "Put the picture beside the script, or in a directory there.")
        try:
            with tempfile.TemporaryDirectory() as d:  # under its own ending, by which ffmpeg knows some kinds
                file = Path(d) / f"image{Path(image).suffix}"
                file.write_bytes(data)
                return source.decoded(file, f"ImagePaint({str(image)!r})")
        except ValueError as e:
            _refuse(str(e), "Save it as a PNG or a JPEG.")
    try:
        return source.checked(np.asarray(image), "ImagePaint(...)")
    except ValueError as e:
        _refuse(str(e), "Give height by width by 3 or 4 of numpy.uint8, 0 to 255.")


def lay(node, what: str, image: ImagePaint, kind: str, *, closes=(False, False), pixels=None, uv_set: int = 0) -> None:
    """Puts `image` on the surface `node` as its `kind`."""
    if node.mesh is not None and node.uvs is None:
        _refuse(f"{what}: {image!r} has no place on it, as it has no u and v of its own",
                "Give a Mesh uvs=, two numbers for each vertex; an image also lies on a Sphere, a Box without rounded edges, "
                "a Cylinder, a Cone, a Torus, a ParametricSurface and a Model.")
    pixels = image.pixels if pixels is None else pixels
    paint = next((c for c in node.children if isinstance(c, ImageNode) and c.pixels is pixels and c._from is image), None)
    if paint is None:
        paint = image.node(pixels, closes)
        paint._from = image
        node.add(paint)
    alpha = kind == "color" and image.cut is None and bool((pixels[..., 3] != 255).any())
    if image.cut is not None and kind != "color":
        _refuse(f"{what}({kind}={image!r}): the holes are cut by the image of its colour", "Give cut= to the image in color=.")
    strength = image.strength if kind in ("normal", "occlusion") else 1.0
    if not (0 <= strength < float("inf")) or kind == "occlusion" and strength > 1:
        _refuse(f"{what}({kind}={image!r}): a strength of {strength:g}", "A normal's is 0 or more, an occlusion's from 0 to 1.")
    node.maps = tuple(sorted([m for m in node.maps if m.kind != kind] + [SurfaceMap(kind, PaintUse(paint), uv_set, strength, alpha)],
                             key=lambda m: SURFACE_MAPS[m.kind]))
    if kind == "color":
        node.maps, node.cut = tuple(m for m in node.maps if m.kind != "cut"), 0.0
        if image.cut is not None:
            node.maps, node.cut = (*node.maps, SurfaceMap("cut", PaintUse(paint), uv_set)), image.cut
    if alpha or image.cut is not None:
        node.double_sided = True


def finish(node, what: str, *, metalness, roughness, normal=None, occlusion=None, closes=(False, False)) -> None:
    """How `node` shines, faces and is shut in, each a number or an image."""
    shine(node, what, closes, metalness=metalness, roughness=roughness)
    for kind, image in (("normal", normal), ("occlusion", occlusion)):
        if image is not None:
            lean(node, what, kind, image, closes)


def lean(node, what: str, kind: str, image, closes=(False, False)) -> None:
    """Gives `node` its `normal` or `occlusion`, or with None takes it."""
    if image is None:
        node.maps = tuple(m for m in node.maps if m.kind != kind)
        tidy(node)
        return
    if not isinstance(image, ImagePaint):
        _refuse(f"{what}({kind}={image!r})", f'Give {kind}= an image: P.ImagePaint("file.png").')
    lay(node, what, image, kind, closes=closes)
    tidy(node)


# Roughness is read from an image's green and metalness from its blue, as glTF has them; a grey image is alike in all. The two
# are one map, so one that is a number leaves its part at 255 and is the material's.
_PART = {"roughness": 1, "metalness": 2}


def _map(node, kind: str):
    return next((m for m in node.maps if m.kind == kind), None)


def worn(node, kind: str):
    """The `ImagePaint` that `node` was given as its `kind`; a model's own answers None."""
    on = _map(node, kind)
    return None if on is None else on.paint.node.__dict__.get("_from")


def shone(node, name: str):
    """The image that says `node`'s roughness or metalness, or None where a number does."""
    on = _map(node, "metal_rough")
    if on is None or (on.paint.node.pixels[..., _PART[name]] == 255).all():
        return None
    return on.paint.node.__dict__.get("_said", {}).get(name, on)


def shine(node, what: str, closes=(False, False), **given) -> None:
    """Gives `node` its roughness or its metalness or both, each a number or an image; the other stays as it is."""
    images = {k: v for k, v in given.items() if isinstance(v, ImagePaint)}
    kept = {k: shone(node, k) for k in _PART if k not in given}
    kept = {k: v for k, v in kept.items() if v is not None}
    on = _map(node, "metal_rough")
    for k, v in given.items():
        setattr(node, k, 1.0 if k in images else v)
    if on is None and not images:
        return
    said = {**kept, **images}
    if len(said) == 2:
        a, b = said["roughness"], said["metalness"]
        size = lambda i: (i if isinstance(i, ImagePaint) else i.paint.node).pixels.shape  # noqa: E731
        placed = lambda i: i._placed() if isinstance(i, ImagePaint) else id(i)  # noqa: E731
        if size(a) != size(b) or placed(a) != placed(b):
            named = lambda i: repr(i) if isinstance(i, ImagePaint) else "the model's own"  # noqa: E731
            _refuse(f"{what}(roughness={named(a)}, metalness={named(b)}): the two are read together, and are not of one size "
                    "and in one place", "Give both images one size, repeat=, offset= and angle=, or one of the two a number.")
    if not said:
        node.maps = tuple(m for m in node.maps if m.kind != "metal_rough")
        tidy(node)
        return
    source = lambda i: i.pixels if isinstance(i, ImagePaint) else i.paint.node.pixels  # noqa: E731
    first = next(iter(said.values()))
    if len(said) == 2 and source(said["roughness"]) is source(said["metalness"]):
        pixels = source(first)
    else:
        pixels = np.full(source(first).shape, 255, np.uint8)
        for k, i in said.items():
            pixels[..., _PART[k]] = source(i)[..., _PART[k]]
    if isinstance(first, ImagePaint):
        lay(node, what, first, "metal_rough", closes=closes, pixels=pixels)
        _map(node, "metal_rough").paint.node._said = said
    else:  # a model's, one of whose two is a number from now on
        paint = first.paint.node.copy()
        paint.pixels = pixels
        node.add(paint)
        node.maps = tuple(replace(m, paint=replace(m.paint, node=paint)) if m.kind == "metal_rough" else m for m in node.maps)
    tidy(node)


def tidy(node) -> None:
    """Takes away the images that lie on `node` no more."""
    used = {id(m.paint.node) for m in node.maps}
    for c in [c for c in node.children if isinstance(c, ImageNode) and id(c) not in used]:
        node.children.remove(c)


def uncover(node, who: str, start, end) -> None:
    """Keeps `node`'s images in place where its u runs only from share `start` of its range to `end`."""
    width = X.maximum(end - start, 1e-6)
    for paint in {id(m.paint.node): m.paint.node for m in node.maps}.values():
        if is_live(paint.angle) or paint.angle:
            _refuse(f"{who} is drawn on bit by bit, and wears an image that is turned", "Turn the picture itself, or bring the "
                    "surface in with FadeIn or GrowFromCenter.")
        (x, y, z), (across, up, deep) = paint.base("translation"), paint.base("scale")
        paint.translation, paint.scale = (fold((x - start) / width), y, z), (fold(across / width), up, deep)


def refuse_flat(who: str) -> None:
    _refuse(f"{who}: a P.ImagePaint lies on a 3D surface, which this is not",
            "Give it as the color= of a P.Sphere, a P.Box, a P.ParametricSurface or a part of a P.Model.")


def wear(handle, image: ImagePaint, family: bool) -> None:
    """`handle.set_color(image)`: on each surface it holds."""
    from palladion.mobject.handle import _guard_edit, is_view

    if is_view(handle):
        _refuse(f"{handle._real!r}.animate: its colour does not change into an image yet",
                "Give it the image before the scene plays, or show another surface in its place: `P.FadeTransform(it, other)`.")
    members = handle.get_family() if family else [handle]
    flat = next((m for m in members if m._paints()), None)
    surfaces = [m for m in members if m._material()]
    if flat is not None or not surfaces:
        refuse_flat(repr(handle if flat is None else flat))
    for m in surfaces:
        _guard_edit(m)
        m.node.base_color, m.node.color_by = (1.0, 1.0, 1.0), None
        m._style.pop("material_color", None)
        lay(m.node, type(m).__name__, image, "color", closes=getattr(m, "_closes", (False, False)))
        tidy(m.node)
