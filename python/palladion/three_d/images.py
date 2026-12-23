"""`ImagePaint`: a picture as what a 3D surface is made of (C5; package.fbs SurfaceMap)."""

from __future__ import annotations

import os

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
    `repeat=4`, or `repeat=(8, 2)`: so many times across and up. `offset=(x, y)` slides it, in parts of that square, and
    `angle` turns it about the square's middle; each may follow a tracker or `P.time()`. `spread` is what lies past its edges:
    "pad", its outermost pixels; "repeat", itself again; "reflect", itself mirrored; or two of them, across and up. Not given,
    it repeats where the surface closes and where `repeat` or a turn asks for more of it, and else pads.
    `pixelated=True`: its pixels are squares when seen from near.

    `strength`: of a `normal=`, how far it leans the surface; of an `occlusion=`, how much of it counts, up to 1."""

    def __init__(self, image, *, repeat=1, offset=(0, 0), angle=0, spread=None, pixelated: bool = False, strength: float = 1.0):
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
        x, y = self.offset
        if turned:  # about the middle
            c, s = X.cos(self.angle), X.sin(self.angle)
            x, y = x + 0.5 - 0.5 * c + 0.5 * s, y + 0.5 - 0.5 * s - 0.5 * c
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
            _refuse(f"ImagePaint({str(image)!r}): {e}", "Name a picture beside the script, or by its whole path.")
        try:
            return source.decoded(data, f"ImagePaint({str(image)!r})")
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
    alpha = kind == "color" and bool((pixels[..., 3] != 255).any())
    strength = image.strength if kind in ("normal", "occlusion") else 1.0
    if not (0 <= strength < float("inf")) or kind == "occlusion" and strength > 1:
        _refuse(f"{what}({kind}={image!r}): a strength of {strength:g}", "A normal's is 0 or more, an occlusion's from 0 to 1.")
    node.maps = tuple(sorted([m for m in node.maps if m.kind != kind] + [SurfaceMap(kind, PaintUse(paint), uv_set, strength, alpha)],
                             key=lambda m: SURFACE_MAPS[m.kind]))
    if alpha:
        node.double_sided = True


def finish(node, what: str, *, metalness, roughness, normal=None, occlusion=None, closes=(False, False)) -> None:
    """How `node` shines, faces and is shut in, each a number or an image."""
    images = {k: v for k, v in (("roughness", roughness), ("metalness", metalness)) if isinstance(v, ImagePaint)}
    node.metalness = 1.0 if "metalness" in images else metalness
    node.roughness = 1.0 if "roughness" in images else roughness
    if images:
        first = next(iter(images.values()))
        both = len(images) == 2
        if both and (images["roughness"].pixels.shape != images["metalness"].pixels.shape
                     or images["roughness"]._placed() != images["metalness"]._placed()):
            _refuse(f"{what}(roughness={images['roughness']!r}, metalness={images['metalness']!r}): the two are read together, and "
                    "are not of one size and in one place", "Give both images one size, repeat=, offset= and angle=.")
        if both and images["roughness"].pixels is images["metalness"].pixels:
            pixels = first.pixels
        else:  # roughness is read from the green, metalness from the blue, as glTF has them; a grey image is alike in all
            pixels = np.full(first.pixels.shape, 255, np.uint8)
            if "roughness" in images:
                pixels[..., 1] = images["roughness"].pixels[..., 1]
            if "metalness" in images:
                pixels[..., 2] = images["metalness"].pixels[..., 2]
        lay(node, what, first, "metal_rough", closes=closes, pixels=pixels)
    for kind, image in (("normal", normal), ("occlusion", occlusion)):
        if image is None:
            continue
        if not isinstance(image, ImagePaint):
            _refuse(f"{what}({kind}={image!r})", f'Give {kind}= an image: P.ImagePaint("file.png").')
        lay(node, what, image, kind, closes=closes)
