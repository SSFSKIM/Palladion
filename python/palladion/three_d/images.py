"""An `ImagePaint` (`paint/images.py`) as what a 3D surface is made of (C5; package.fbs SurfaceMap)."""

from __future__ import annotations

from dataclasses import replace

import numpy as np

from palladion import expr as X
from palladion.core import ImagePaint as ImageNode
from palladion.core import PaintUse
from palladion.core.nodes import SPREADS, SURFACE_MAPS, SurfaceMap
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import is_live
from palladion.mobject.values import fold
from palladion.paint.images import ImagePaint
from palladion.paint.videos import VideoPaint
from palladion.theme.colors import color, srgb_to_linear


def _refuse(message: str, fix: str):
    file, line = call_site()
    raise DiagnosticError("SURFACE_MAP_INVALID", message, file, line, fix=fix)


def _place(image: ImagePaint) -> tuple:
    """How large it is on a surface's own square of u and v, and what else says where it lies there."""
    return image.scale if image.sized == "box" else (image.scale[0],) * 2, tuple(image.offset), image.angle, image.said_spread, image.pixelated


def _node(image: ImagePaint, what: str, pixels: np.ndarray, closes: tuple[bool, bool]) -> ImageNode:
    flat = {"width= or height=": image.sized == "units", "at=": image.at is not None, "across=": image.across is not None,
            "color=": image.color is not None}
    if any(flat.values()):
        _refuse(f"{what}: {image!r} has {' and '.join(k for k, v in flat.items() if v)}, which is for a flat shape: a surface wears a "
                "picture in its own colours, by its u and v", "Say how large it is by repeat=, and slide it by offset=.")
    scale, offset, angle, spread, _ = _place(image)
    turned = is_live(angle) or bool(angle)
    more = [turned or is_live(n) or n != 1 or is_live(o) or bool(o) for n, o in zip(scale, offset)]
    wrap = tuple(s or ("repeat" if m or c else "pad") for s, m, c in zip(spread, more, closes))
    out = image.node(pixels, pixelated=image.pixelated, wrap=wrap)
    x, y = (o * n for o, n in zip(offset, scale))
    if turned:  # about the middle, and it slides along its own ways
        c, s = X.cos(angle), X.sin(angle)
        x, y = c * (x - 0.5) - s * (y - 0.5) + 0.5, s * (x - 0.5) + c * (y - 0.5) + 0.5
        out.angle = fold(angle)
    if is_live(x) or is_live(y) or x or y:
        out.translation = (fold(x), fold(y), 0.0)
    if any(is_live(n) or n != 1 for n in scale):
        out.scale = (*map(fold, scale), 1.0)
    return out


def lay(node, what: str, image: ImagePaint, kind: str, *, closes=(False, False), pixels=None, uv_set: int = 0) -> None:
    """Puts `image` on the surface `node` as its `kind`."""
    if isinstance(image, VideoPaint) and (kind not in image.SHOWS or image.alpha_cutoff is not None and (image.pixels[..., 3] == 255).all()):
        _refuse(f"{what}: {image!r} is a video, which is a surface's {' or its '.join(image.SHOWS)} and nothing else of it yet", "Give it so, and a "
                "picture or a number here.")
    if node.mesh is not None and node.uvs is None:
        _refuse(f"{what}: {image!r} has no place on it, as it has no u and v of its own",
                "Give a Mesh uvs=, two numbers for each vertex; an image also lies on a Sphere, a Box without rounded edges, "
                "a Cylinder, a Cone, a Torus, a ParametricSurface and a Model.")
    pixels = image.pixels if pixels is None else pixels
    paint = next((c for c in node.children if isinstance(c, ImageNode) and c.pixels is pixels and c.__dict__.get("_from") is image), None)
    if paint is None:
        paint = _node(image, what, pixels, closes)
        paint._from, paint.claims = image, image.claims
        node.add(paint)
    alpha = kind == "color" and image.alpha_cutoff is None and bool((pixels[..., 3] != 255).any())
    if image.alpha_cutoff is not None and kind != "color":
        _refuse(f"{what}({kind}={image!r}): the holes are cut by the image of its colour", "Give alpha_cutoff= to the image in color=.")
    strength = image.strength if kind in ("normal", "coat_normal", "occlusion") else 1.0
    if not (0 <= strength < float("inf")) or kind == "occlusion" and strength > 1:
        _refuse(f"{what}({kind}={image!r}): a strength of {strength:g}", "A normal's is 0 or more, an occlusion's from 0 to 1.")
    node.maps = tuple(sorted([m for m in node.maps if m.kind != kind] + [SurfaceMap(kind, PaintUse(paint), uv_set, strength, alpha)],
                             key=lambda m: SURFACE_MAPS[m.kind]))
    if kind == "color":
        node.maps, node.cut = tuple(m for m in node.maps if m.kind != "cut"), 0.0
        if image.alpha_cutoff is not None:
            node.maps = tuple(sorted((*node.maps, SurfaceMap("cut", PaintUse(paint), uv_set)), key=lambda m: SURFACE_MAPS[m.kind]))
            node.cut = image.alpha_cutoff
    if (alpha or image.alpha_cutoff is not None) and not node.sides_stated:
        node.double_sided = True


# What lies over a surface, how its gloss is drawn out and what light goes through it: the words that every surface takes beside its other ones.
OVER = ("coat", "coat_roughness", "coat_normal", "anisotropy", "anisotropy_turn", "sheen", "sheen_roughness", "translucent", "translucent_color", "translucent_spread")


def finish(node, what: str, *, metalness, roughness, specular=1.0, normal=None, occlusion=None, emission=None, emission_strength=1.0,
           unlit: bool = False, closes=(False, False), **over) -> None:
    """How `node` shines, faces and is shut in, each a number or an image, the light it gives of its own, and what lies over it (OVER)."""
    from .emission import give

    if wrong := [k for k in over if k not in OVER]:
        raise TypeError(f"{what}() got an unexpected keyword argument {wrong[0]!r}")
    shine(node, what, closes, metalness=metalness, roughness=roughness, specular=specular)
    said = {"unlit": True} if unlit else {}
    if emission is not None:
        said["emission"] = emission
    if is_live(emission_strength) or emission_strength != 1:
        said["emission_strength"] = emission_strength
    if said:
        give(node, what, closes, **said)
    for kind, image in (("normal", normal), ("occlusion", occlusion), ("coat_normal", over.pop("coat_normal", None))):
        if image is not None:
            lean(node, what, kind, image, closes)
    if "translucent" in over:
        over["translucency"] = over.pop("translucent")
    if (through := over.pop("translucent_color", None)) is not None:
        through_color(node, what, through if isinstance(through, ImagePaint) else srgb_to_linear(color(through)), closes)
    if (wide := over.pop("translucent_spread", None)) is not None:
        if "translucency" not in over:
            _refuse(f"{what}(translucent_spread={wide!r}) without translucent=, so that no light goes through it",
                    "Say how much does: `translucent=1` for stained glass, .5 for paper or cloth.")
        spread(node, what, wide)
    if over:
        shine(node, what, closes, **over)


def lean(node, what: str, kind: str, image, closes=(False, False)) -> None:
    """Gives `node` its `normal`, `coat_normal` or `occlusion`, or with None takes it."""
    if image is None:
        node.maps = tuple(m for m in node.maps if m.kind != kind)
        tidy(node)
        return
    if not isinstance(image, ImagePaint):
        _refuse(f"{what}({kind}={image!r})", f'Give {kind}= an image: P.ImagePaint("file.png").')
    lay(node, what, image, kind, closes=closes)
    tidy(node)


# Which image says a word, where in it, and where in the author's that is read: roughness from the green and metalness from
# the blue, as glTF has them; a grey image is alike in all. The two are one map, so one that is a number leaves its part at 255
# and is the material's. A coat and its roughness are such a pair, and so are the colour of a sheen and its roughness.
_PART = {"roughness": ("metal_rough", 1, 1), "metalness": ("metal_rough", 2, 2), "coat": ("coat", 0, 0), "coat_roughness": ("coat", 1, 1),
         "sheen": ("sheen", slice(3), slice(3)), "sheen_roughness": ("sheen", 3, 1)}


# What a thin sheet lets through is a map of its own, in its alpha, as glTF has it: the author's image is grey, white for 1.
SAID = {"translucency": "translucent"}


def _map(node, kind: str):
    return next((m for m in getattr(node, "maps", ()) if m.kind == kind), None)  # a line has none


def worn(node, kind: str):
    """The `ImagePaint` that `node` was given as its `kind`; a model's own answers None."""
    on = _map(node, kind)
    return None if on is None else on.paint.node.__dict__.get("_from")


def shines_by_image(node) -> bool:
    """Whether an image says where it sends out light itself."""
    return _map(node, "emission") is not None


def shone(node, name: str):
    """The image that says `node`'s roughness, metalness, specular, translucency or a word of OVER, or None where a number does."""
    if name in SAID:
        on = _map(node, name)
        return None if on is None else on.paint.node.__dict__.get("_said", on)
    if name not in _PART:
        return worn(node, name) or _map(node, name)
    kind, part, _ = _PART[name]
    on = _map(node, kind)
    if on is None or (on.paint.node.pixels[..., part] == 255).all():
        return None
    return on.paint.node.__dict__.get("_said", {}).get(name, on)


def shine(node, what: str, closes=(False, False), **given) -> None:
    """Gives `node` its roughness, its metalness, its specular, its translucency and what lies over it, each a number (a sheen a colour) or an
    image; what isn't given stays as it is."""
    if "specular" in given:
        _gloss(node, what, given.pop("specular"), closes)
    if "translucency" in given:
        _let_through(node, what, closes, given.pop("translucency"))
    if "anisotropy_turn" in given:
        node.anisotropy_turn = given.pop("anisotropy_turn")
    if "anisotropy" in given:
        _drawn(node, what, given.pop("anisotropy"), closes)
    for pair in (("roughness", "metalness"), ("coat", "coat_roughness"), ("sheen", "sheen_roughness")):
        if some := {k: given[k] for k in pair if k in given}:
            _pair(node, what, pair, some, closes)


def _pair(node, what: str, pair: tuple[str, str], given: dict, closes) -> None:
    """Two words that one image says."""
    kind = _PART[pair[0]][0]
    images = {k: v for k, v in given.items() if isinstance(v, ImagePaint)}
    for k, v in images.items():
        if isinstance(v, VideoPaint):
            _refuse(f"{what}({k}={v!r}): a video is a surface's {' or its '.join(v.SHOWS)} and nothing else of it yet", f"Give {k}= a picture or a number.")
    kept = {k: shone(node, k) for k in pair if k not in given}
    kept = {k: v for k, v in kept.items() if v is not None}
    on = _map(node, kind)
    for k, v in given.items():
        if k == "sheen":
            v = (1.0, 1.0, 1.0) if k in images else sheen_of(v)
        setattr(node, k, 1.0 if k in images and k != "sheen" else v)
    if on is None and not images:
        return
    said = {**kept, **images}
    if len(said) == 2:
        a, b = said[pair[0]], said[pair[1]]
        size = lambda i: (i if isinstance(i, ImagePaint) else i.paint.node).pixels.shape  # noqa: E731
        placed = lambda i: _place(i) if isinstance(i, ImagePaint) else id(i)  # noqa: E731
        if size(a) != size(b) or placed(a) != placed(b):
            named = lambda i: repr(i) if isinstance(i, ImagePaint) else "the model's own"  # noqa: E731
            _refuse(f"{what}({pair[0]}={named(a)}, {pair[1]}={named(b)}): the two are read together, and are not of one size "
                    "and in one place", "Give both images one size, repeat=, offset= and angle=, or one of the two a number.")
    if not said:
        node.maps = tuple(m for m in node.maps if m.kind != kind)
        tidy(node)
        return
    source = lambda i: i.pixels if isinstance(i, ImagePaint) else i.paint.node.pixels  # noqa: E731
    first = next(iter(said.values()))
    if kind == "metal_rough" and len(said) == 2 and source(said["roughness"]) is source(said["metalness"]):
        pixels = source(first)
    else:
        pixels = np.full(source(first).shape, 255, np.uint8)
        for k, i in said.items():
            _, to, of = _PART[k]
            pixels[..., to] = source(i)[..., of if isinstance(i, ImagePaint) else to]
    if isinstance(first, ImagePaint):
        lay(node, what, first, kind, closes=closes, pixels=pixels)
        _map(node, kind).paint.node._said = said
    else:  # a model's, one of whose two is a number from now on
        paint = first.paint.node.copy()
        paint.pixels = pixels
        node.add(paint)
        node.maps = tuple(replace(m, paint=replace(m.paint, node=paint)) if m.kind == kind else m for m in node.maps)
    tidy(node)


def sheen_of(value):
    """A sheen as it is stored, linear: a colour, or a number for a white one so strong."""
    if is_live(value) or isinstance(value, (int, float)):
        return (value,) * 3
    return srgb_to_linear(color(value))


def _drawn(node, what: str, value, closes) -> None:
    """Its `anisotropy`: a number, or an image as glTF has it: how much in its blue, and which way in its red and green."""
    if node.mesh is not None and node.uvs is None and node.tangents is None:
        _refuse(f"{what}(anisotropy={value!r}): it has no u and v of its own, along which its gloss could be drawn out",
                "Give a Mesh uvs=, two numbers for each vertex; a Sphere, a Box without rounded edges, a Cylinder, a Cone, a Torus, a "
                "ParametricSurface and a Model have them.")
    if isinstance(value, ImagePaint):
        lay(node, what, value, "anisotropy", closes=closes)
        value = 1.0
    else:
        node.maps = tuple(m for m in node.maps if m.kind != "anisotropy")
    node.anisotropy = value
    tidy(node)


def _gloss(node, what: str, value, closes) -> None:
    """Its `specular`: a number, or an image whose alpha says it, as glTF has it, and one without an alpha by its grey."""
    if isinstance(value, ImagePaint):
        pixels = value.pixels
        if (pixels[..., 3] == 255).all():
            pixels = np.dstack([np.full_like(pixels[..., :3], 255), pixels[..., 1]])
        lay(node, what, value, "specular", closes=closes, pixels=pixels)
        value = 1.0
    else:
        node.maps = tuple(m for m in node.maps if m.kind != "specular")
    if is_live(value) or value != 1.0 or "specular" in node.stated_properties():
        node.specular = value
    tidy(node)


def _let_through(node, what: str, closes, value) -> None:
    said = SAID["translucency"]
    if not isinstance(value, ImagePaint):
        if isinstance(value, (int, float)) and not 0 <= value <= 1:
            _refuse(f"{what}({said}={value!r}): how much of the light goes on through it", "Write a number from 0, none, to 1, all of it.")
        node.translucency, node.maps = value, tuple(m for m in node.maps if m.kind != "translucency")
        return tidy(node)
    node.translucency = 1.0
    pixels = np.full(value.pixels.shape, 255, np.uint8)
    pixels[..., 3] = value.pixels[..., 1]
    lay(node, what, value, "translucency", closes=closes, pixels=pixels)
    _map(node, "translucency").paint.node._said = value
    tidy(node)


def through_color(node, what: str, value, closes=(False, False)) -> None:
    """Gives `node` the colour of the light that goes through it: a linear one, an image, or None, the surface's own."""
    node.maps, node.own_through = tuple(m for m in node.maps if m.kind != "translucent_color"), value is None
    node.translucent_color = value if value is not None and not isinstance(value, ImagePaint) else (1.0, 1.0, 1.0)
    if isinstance(value, ImagePaint):
        lay(node, what, value, "translucent_color", closes=closes)
    tidy(node)


# What some sheets do with the light that goes through them: the share of it that keeps its way, and how wide the lobe is that spreads that,
# as the roughness of a gloss. The rest of it is scattered evenly.
SPREADS = {"stained glass": (1.0, 0.0), "frosted glass": (1.0, 0.4), "voile": (0.45, 0.05), "silk": (0.35, 0.3), "linen": (0.1, 0.15), "tracing paper": (0.7, 0.45),
           "tissue": (0.4, 0.45), "parchment": (0.2, 0.55), "leaf": (0.12, 0.5)}


def spread_of(what: str, value) -> tuple:
    """A `translucent_spread` as those two: a name's, or a number's along one line from straight on, 0, to evenly, 1."""
    if isinstance(value, str):
        if value not in SPREADS:
            _refuse(f"{what}(translucent_spread={value!r})", f"One of {', '.join(map(repr, SPREADS))}, or a number from 0, straight on, to 1, evenly to all sides.")
        return SPREADS[value]
    if isinstance(value, ImagePaint):
        _refuse(f"{what}(translucent_spread=...) is an image, and one number holds for all of a sheet yet", "Write a number from 0, straight on, to 1, or a name.")
    if isinstance(value, (int, float)) and not 0 <= value <= 1:
        _refuse(f"{what}(translucent_spread={value!r}): how widely it scatters what goes through it", "Write a number from 0, straight on, to 1, evenly to all sides.")
    return 1 - value * value, 0.8 * value


def spread(node, what: str, value) -> None:
    """Gives `node` how widely it scatters what goes through it: a name of SPREADS, a number, or None, evenly."""
    if value is None:
        node.replace_stated_properties({k: v for k, v in node.stated_properties().items() if k not in ("translucent_straight", "translucent_roughness")})
    else:
        node.translucent_straight, node.translucent_roughness = spread_of(what, value)
    node._spread_said = value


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


def wear(handle, image: ImagePaint) -> None:
    """`handle.set_color(image)`, where `handle` is one surface."""
    handle.node.base_color, handle.node.color_by, handle.node.color_scale = (1.0, 1.0, 1.0), None, None
    handle._style.pop("material_color", None)
    lay(handle.node, type(handle).__name__, image, "color", closes=getattr(handle, "_closes", (False, False)))
    tidy(handle.node)


def seen_at(use: PaintUse, uv: np.ndarray) -> np.ndarray | None:
    """The picture of a map at places of a surface's own square of u and v, n x 2, as the film starts: red, green and blue in
    linear light and how opaque it is, n x 4. None of a video, or where it lies follows what only the film knows."""
    from palladion.core.lighting import _Start, _Unknown

    if use.node.pixels is None:
        return None
    try:
        M = _Start().placed(use.node)
    except _Unknown:
        return None
    a, b, c, d, e, f = (1, 0, 0, 1, 0, 0) if use.place is None else use.place
    lies = np.array([(a, c, e), (b, d, f), (0, 0, 1)]) @ M[np.ix_((0, 1, 3), (0, 1, 3))]
    if not abs(np.linalg.det(lies)) > 1e-300:
        return None
    pixels = use.node.pixels
    size = np.array(pixels.shape[1::-1])
    at = np.column_stack([uv, np.ones(len(uv))]) @ np.linalg.inv(lies)[:2].T
    at = np.column_stack([at[:, 0], 1 - at[:, 1]]) * size
    at = np.floor(at) if use.node.pixelated else at - .5
    low, out = np.floor(at), np.zeros((len(uv), 4))
    part = at - low
    for dx, dy in ((0, 0),) if use.node.pixelated else np.ndindex(2, 2):
        cell = [_past(low[:, k].astype(np.int64) + by, int(size[k]), use.node.wrap[k]) for k, by in enumerate((dx, dy))]
        seen = pixels[cell[1], cell[0]] / 255.0
        rgb = np.where(seen[:, :3] <= .04045, seen[:, :3] / 12.92, ((seen[:, :3] + .055) / 1.055) ** 2.4)
        share = 1 if use.node.pixelated else (np.where(dx, part[:, 0], 1 - part[:, 0]) * np.where(dy, part[:, 1], 1 - part[:, 1]))[:, None]
        out += share * np.column_stack([rgb, seen[:, 3]])
    return out


def _past(i: np.ndarray, n: int, spread: int) -> np.ndarray:
    """Whole numbers brought to 0 ... n - 1 as `spread` has what lies past an edge."""
    if spread == SPREADS["repeat"]:
        return i % n
    if spread == SPREADS["reflect"]:
        i = i % (2 * n)
        return np.where(i < n, i, 2 * n - 1 - i)
    return np.clip(i, 0, n - 1)


def picture_at(image, uv: np.ndarray, who: str, closes: tuple = (False, False)) -> np.ndarray:
    """`image`, a picture or an `ImagePaint` of one, at places of the square of u and v of a thing that `closes` so: n x 4, linear."""
    image = image if isinstance(image, ImagePaint) else ImagePaint(image)
    got = None if isinstance(image, VideoPaint) else seen_at(PaintUse(_node(image, who, image.pixels, closes)), uv)
    if got is None:
        _refuse(f"{who}({image!r}): a picture that stands still is read, and this one moves, or is a video", "Give a still picture.")
    return got


def encoded(linear: np.ndarray) -> np.ndarray:
    c = np.maximum(linear, 0)
    return np.where(c <= 0.0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - 0.055)
