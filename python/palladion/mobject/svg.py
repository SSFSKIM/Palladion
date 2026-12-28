"""`SVGMobject`: an SVG file as a layer of layers, each part an object an author can address (C2).

The import (`palladion.client.vector`) gives a picture as nodes: the file's groups with their own transforms, its shapes
as paths, its gradients, clips, masks, blurs and images as the package has them. Here each becomes the object an author
would have drawn: a group a `Layer`, a shape a path (`SVGShape`), so what works on those works on them. What the import
had to add (the picture of a shadow, a blur) is drawn beside the part it belongs to and is no part of its own.

A part knows the element it comes from (`_element`): its id, the name a drawing program shows, its classes, its tag. By
those `Layer.__getitem__` and `Layer.select` find it, and `parts()` lists it.
"""

from __future__ import annotations

import hashlib
import os
import warnings
from dataclasses import replace
from pathlib import Path

import numpy as np

from palladion.core import Group, GradientStop, ImagePaint, LinearGradient, PaintUse, RadialGradient, SoftPicture, StopList, WholePicture
from palladion.core import Path as PathNode
from palladion.core.nodes import LinearPath, Prop
from palladion.core.pictures import File, Unread
from palladion.expr import call_site
from palladion.ir import schema_fb as fb
from palladion.paint import node as _gradients
from palladion.paint.gradients import Paint

from .handle import Mobject
from .layer import Layer
from .vmobject import VMobject

_PART = {"Content": fb.Part.Content, "Clip": fb.Part.Clip, "Mask": fb.Part.Mask, "Source": fb.Part.Source}
_NAMES: dict[type, dict] = {}  # by a node's class: the package's name of a property -> the node's


def _names(cls) -> dict:
    got = _NAMES.get(cls)
    if got is None:
        ids = {number: name for name, number in vars(fb.PropertyId).items() if isinstance(number, int)}
        got = _NAMES[cls] = {ids[p.pid]: k for c in reversed(cls.__mro__) for k, p in vars(c).items() if isinstance(p, Prop)}
    return got


class SvgWarning(UserWarning):
    """What of a file could not be carried."""


class PaintedShape(VMobject):
    """A shape whose paint lies in its own coordinates: what moves, turns or mirrors its points takes the paint along. One
    painted with an image keeps the image under any colour."""

    _drawn_points = None

    def _lower_to_node(self) -> None:
        old, new = self._drawn_points, self._pts
        self._drawn_points = new
        super()._lower_to_node()
        uses = [(p, u) for p in ("fill_paint", "stroke_paint") if (u := getattr(self.node, p)) is not None
                and u.unit == "user" and isinstance(u.place, tuple)]
        if uses and old is not None and len(old) == len(new) and len(new) and new.dtype != object:
            m = _gradients.affine(old[:, :2], new[:, :2])
            for p, u in uses:
                setattr(self.node, p, replace(u, place=_gradients._through(m, u.place)))

    def _set_paint(self, name: str, value) -> None:
        use = getattr(self.node, name.replace("_color", "_paint"), None) if name.endswith("_color") else None
        if use is None or not isinstance(use.node, ImagePaint) or hasattr(use.node, "said") or isinstance(value, Paint):
            super()._set_paint(name, value)


class SVGShape(PaintedShape):
    """A shape of an SVG file: a path like any other. Its node keeps the file's own curves until an edit writes its points."""

    _widths = None  # its stroke's at each of its points, as shares of the stroke's width; None where that is even

    def _lower_to_node(self) -> None:
        super()._lower_to_node()
        if self._widths is None or type(self.node) is LinearPath:  # one that bends has them at its own points
            return
        if len(self._widths) != len(self._pts):
            self._made_even()
        spans = self._structure(self._pts) if self._widths is not None else ()
        # A move to each part's start and three points a curve, as the node has them.
        kept = [k for a, b in spans for k in (a, *(j for i in range(a, b, 4) for j in (i + 1, i + 2, i + 3)))]
        self.node.widths = self._widths[kept].astype(np.float32) if kept else None

    def _made_even(self) -> None:
        warnings.warn(f"{self!r}: its points are others now, and its stroke, which changed its width along them, is even",
                      SvgWarning, stacklevel=3)
        self._widths = self.node.widths = None

    def _become_partial(self, vmobject, a: float, b: float):
        if self._widths is not None and not (a <= 0 and b >= 1):
            self._made_even()
        return super()._become_partial(vmobject, a, b)

    def _reverse_points(self) -> None:
        if self._widths is not None:
            self._widths = self._widths[::-1]
        self._drawn_points = self._drawn_points[::-1]  # none of them moved, so its paints stay
        super()._reverse_points()

    def insert_n_curves(self, n: int):
        if self._widths is not None and len(self._widths) == len(self._points):
            beside = np.column_stack([self._widths, np.zeros((len(self._widths), 2))])
            self._widths = self.insert_n_curves_to_point_list(n, beside)[:, 0]
        return super().insert_n_curves(n)

    def __init__(self, node, points, breaks):
        Mobject.__init__(self, node)
        self.expression_points = False
        self._pts, self._breaks = points, breaks
        self._alias = self._alias_closed = frozenset()
        self._drawn_points = points


def _raised(verbs, points, widths) -> np.ndarray:
    """An outline's widths as `cubics` has its points."""
    return cubics(verbs, np.column_stack([points, widths]))[0][:, 2]


def cubics(verbs, points) -> tuple[np.ndarray, tuple]:
    """An outline's curves as Manim keeps them, four points each (a line and a quadratic raised to cubics), and where its
    parts begin."""
    return all_cubics([(verbs, points)])[0]


_TAKES = np.array([1, 1, 2, 3, 0])  # points of a move, a line, a quadratic, a cubic and a close


def all_cubics(outlines: list) -> list[tuple[np.ndarray, tuple]]:
    """`cubics` of each, all at once: a picture has thousands of small ones."""
    if not outlines:
        return []
    v = np.concatenate([verbs for verbs, _ in outlines])
    p = np.concatenate([points for _, points in outlines]).astype(float)
    ends = np.cumsum([len(verbs) for verbs, _ in outlines])
    takes = _TAKES[v]
    k = np.cumsum(takes) - takes  # each verb's first point
    moves = v == 0
    first = k[moves][np.cumsum(moves) - 1]  # that of the part it is in
    after_close = np.concatenate([[False], v[:-1] == 4])
    start = np.where(after_close, first, k - 1)
    closes = v == 4
    drawn = ~moves & ~(closes & (p[start][:, :2] == p[first][:, :2]).all(axis=1))
    out = np.empty((len(v), 4, p.shape[1]))
    out[:, 0], out[:, 3] = p[start], p[np.where(closes, first, k + takes - 1)]
    a, c = out[:, 0], out[:, 3]
    line, quadratic, cubic = v % 3 == 1, v == 2, v == 3
    out[line, 1], out[line, 2] = a[line] + (c[line] - a[line]) / 3, a[line] + 2 * (c[line] - a[line]) / 3
    q = p[k[quadratic]]
    out[quadratic, 1], out[quadratic, 2] = a[quadratic] + 2 * (q - a[quadratic]) / 3, c[quadratic] + 2 * (q - c[quadratic]) / 3
    out[cubic, 1], out[cubic, 2] = p[k[cubic]], p[k[cubic] + 1]
    flat = out[drawn].reshape(-1, p.shape[1])
    if flat.shape[1] == 2:
        flat = np.column_stack([flat, np.zeros(len(flat))])
    before = 4 * (np.cumsum(drawn) - drawn)  # points before each verb's
    made, begin, at = [], 0, 0
    for end in ends.tolist():
        to = int(before[end - 1] + 4 * drawn[end - 1]) if end > begin else at
        breaks = (before[begin:end][moves[begin:end]] - at).tolist()
        made.append((flat[at:to], tuple(dict.fromkeys(b for b in breaks if 0 < b < to - at))))
        begin, at = end, to
    return made


class _Inside:
    """A picture's file within a drawing. Its pixels came with it, so nobody asks for them here (`core.pictures.Given`)."""

    def __init__(self, file: File):
        self.file = file

    def part(self, left: int, top: int, right: int, bottom: int) -> _Inside:
        return _Inside(self.file._replace(left=self.file.left + left, top=self.file.top + top))


class _Build:
    """The objects of a picture (`client.vector.SvgPicture`), made from its nodes. `name`: the file's."""

    def __init__(self, picture, name: str):
        self.p, self.name = picture, name
        self.pictures: dict[int, Unread] = {}
        self.below: dict[int, list[int]] = {}
        for i, n in enumerate(picture.nodes):
            if n.parent >= 0:
                self.below.setdefault(n.parent, []).append(i)
        self.stops: dict[int, list[int]] = {}  # definitions' children lie under them too
        self.core: dict[int, object] = {}  # what is drawn, by the node's index
        self.curves = all_cubics([(o.verbs, o.points) for o in picture.outlines])
        self.soft: list = []  # pictures whose source is to be named once every node is there

    def members(self, i: int, layer: Layer) -> None:
        """Fills `layer`, whose node is node `i`'s, with what lies under it."""
        parts, clip, mask, beside = [], None, None, []
        for c in self.below.get(i, ()):
            n = self.p.nodes[c]
            if n.kind == "Path2D" and n.outline is None:  # a shadow, a blur: drawn, no part of its own
                beside.append(self.path(c, n))
                continue
            h = self.object(c)
            if n.part == "Clip":
                clip = h
            elif n.part == "Mask":
                mask = h
            else:
                if beside:
                    h.__dict__["_laid_under"], beside = beside, []
                parts.append(h)
        if beside:  # over the last
            (parts[-1] if parts else layer).__dict__["_laid_over"] = beside
        layer._fill(parts, clip, mask)

    def object(self, i: int) -> Mobject:
        n = self.p.nodes[i]
        if n.kind == "Path2D":
            outline = self.p.outlines[n.outline]
            h = SVGShape(self.path(i, n), self.curves[n.outline][0].copy(), self.curves[n.outline][1])
            if outline.widths is not None:
                h._widths = _raised(outline.verbs, outline.points, outline.widths)
        else:
            h = Layer._of(self.group(i, n))
            self.members(i, h)
        h._element = n.element
        if not n.visible:
            h.node.visible, h.node.waits, h._visible = 0.0, True, False  # until something brings it on by itself
        return h

    def group(self, i: int, n) -> Group:
        node = self.core[i] = Group(key=n.key, type_name=n.type_name or "g", label=n.label or "")
        node.isolate, node.mask_kind = n.isolate, fb.MaskKind.Luminance if n.luminance else fb.MaskKind.Alpha
        return self.stated(node, n)

    def path(self, i: int, n):
        style = {"join": (n.join or "Miter").lower(), "cap": (n.cap or "Butt").lower(), "type_name": n.type_name or "path"}
        if n.miter_limit is not None:
            style["miter_limit"] = n.miter_limit
        if n.outline is None:
            node = WholePicture(self.paint(n.fill_paint.node), **style)
            node.fill_paint = PaintUse(node.fill_paint.node, n.fill_paint.place, "user")
        else:
            o = self.p.outlines[n.outline]
            node = PathNode(o.verbs, o.points, widths=o.widths, key=n.key, fill_rule="evenodd" if n.even_odd else "nonzero", label=n.label or "", **style)
            if n.fill_paint is not None:
                node.fill_paint = PaintUse(self.paint(n.fill_paint.node), n.fill_paint.place, "user")
        if n.stroke_paint is not None:
            node.stroke_paint = PaintUse(self.paint(n.stroke_paint.node), n.stroke_paint.place, "user")
        for use in (node.fill_paint, node.stroke_paint):
            if use is not None and use.node.parent is None:
                node.add(use.node)
        self.core[i] = node
        return self.stated(node, n)

    @staticmethod
    def stated(node, n):
        node.blend, node.group_part = getattr(fb.BlendMode, n.blend), _PART[n.part]
        for name, v in n.properties.items():
            if name != "Visible" and not (name == "StrokeScale" and node.KIND == fb.NodeKind.Group):  # `Layer._scale_strokes`
                setattr(node, _names(type(node))[name], tuple(v) if len(v) > 1 else v[0])
        return node

    def paint(self, i: int):
        """A paint of its own for the path that asks: what repaints one part leaves the others."""
        n = self.p.nodes[i]
        mix = "linear" if n.linear else "srgb"
        if n.kind == "ImagePaint":
            node = ImagePaint(self.picture(n.image), pixelated=n.pixelated, tinted=n.tinted)
        elif n.kind == "SoftPicture":
            node = SoftPicture(self.core.get(n.source) or Group(), tinted=n.tinted, inverse=n.inverse, mix=mix)
            self.soft.append((node, n.source))
        else:
            stops = [self.stated(GradientStop(), self.p.nodes[k]) for k in self.below.get(n.stops, ())]
            node = (RadialGradient if n.kind == "RadialGradient" else LinearGradient)(
                StopList(*stops), spread=(n.spread or "Pad").lower(), mix=mix, premultiplied=False)
        return self.stated(node, n)

    def picture(self, i: int) -> Unread:
        if i not in self.pictures:
            image = self.p.images[i]
            shape = image.height, image.width, 4
            file = File(hashlib.sha256(image.file).hexdigest(), image.file, 0, 0, f"a picture in {self.name}", None)
            self.pictures[i] = Unread(shape, _Inside(file), np.frombuffer(image.pixels, np.uint8).reshape(shape))
        return self.pictures[i]


class SVGMobject(Layer):
    """The picture of an SVG file: `fox = P.SVGMobject("art/fox.svg", height=3)`. Its parts are objects like any other, in
    the file's own tree. `fox["arm"]` is the element with that id, or the layer or group of that name; `fox.select(".fur")`
    a group of all that fit; `fox[0]` Manim's, its first shape. `print(fox.parts())` shows the tree. What the file hides
    is there, not shown: `scene.play(P.FadeIn(fox["smile"]))`.

    `height` or `width` sizes it; its middle is at the origin. `fill_color=` and the other colours paint the whole file, as in
    Manim; without them the colours are the file's. What could not be carried is said once; `strict=True` stops there.

    `page=True` sizes and places it by its page and not by what is drawn on it, so that drawings on pages of one size stay in
    register when one takes another's place."""

    def __init__(self, file_name, *, height: float | None = None, width: float | None = None, color=None, fill_color=None,
                 fill_opacity=None, stroke_color=None, stroke_width=None, stroke_opacity=None, strict: bool = False,
                 page: bool = False, clip=None, mask=None, opacity=None, blend: str | None = None, key: str | None = None, **layer):
        self._read(*_file(file_name), height=height, width=width, color=color, fill_color=fill_color, fill_opacity=fill_opacity,
                   stroke_color=stroke_color, stroke_width=stroke_width, stroke_opacity=stroke_opacity, strict=strict, page=page,
                   clip=clip, mask=mask, opacity=opacity, blend=blend, key=key, **layer)

    def _read(self, name: str, data: bytes, **how) -> None:
        from palladion.client.vector import uncollected

        with uncollected():
            self._make(name, data, **how)

    def _make(self, name: str, data: bytes, *, height=None, width=None, color=None, fill_color=None, fill_opacity=None,
              stroke_color=None, stroke_width=None, stroke_opacity=None, strict=False, page=False, clip=None, mask=None,
              opacity=None, blend=None, key=None, **layer) -> None:
        from palladion.mobject.typeset import measure_provider

        if width is None and height is None:
            height = 2.0  # Manim's
        if page:
            by = measure_provider().import_svg(data, name=name, height=2.0)
            left, bottom, right, top = by.page
            height, width = 2.0 * (height / (top - bottom) if width is None else width / (right - left)), None
        picture = measure_provider().import_svg(data, name=name, height=None if width is not None else height, width=width)
        self._said(name, picture, strict)
        self._picture_of = name
        Layer.__init__(self, key=key, **layer)
        build = _Build(picture, name)
        build.core[0] = self.node
        build.stated(self.node, picture.nodes[0])
        self._scale_strokes()
        build.members(0, self)
        for node, source in build.soft:
            node.source = build.core[source]
        if page:
            left, bottom, right, top = picture.page
            self.shift((-(left + right) / 2, -(bottom + top) / 2, 0))
        for what, given, has in (("clip", clip, self.clip), ("mask", mask, self.mask)):
            if given is not None and has is not None:
                raise ValueError(f"{name}: the picture has a {what} of its own: give yours to a layer round it, "
                                 f"`P.Layer(picture, {what}=...)`")
        if clip is not None:
            self.set_clip(clip)
        if mask is not None:
            self.set_mask(mask)
        if opacity is not None:
            self.set_opacity(opacity)
        if blend is not None:
            self.set_blend(blend)
        if color is not None:
            fill_color = color if fill_color is None else fill_color
            stroke_color = color if stroke_color is None else stroke_color
        if fill_color is not None or fill_opacity is not None:
            self.set_fill(fill_color, fill_opacity)
        if stroke_color is not None or stroke_width is not None or stroke_opacity is not None:
            self.set_stroke(stroke_color, stroke_width, stroke_opacity)

    @staticmethod
    def _said(name: str, picture, strict: bool) -> None:
        seen = [r for r in picture.remarks if not r.hidden]
        if not seen:
            return
        lines = "\n".join(f"  {r}" for r in seen[:12]) + (f"\n  and {len(seen) - 12} more" if len(seen) > 12 else "")
        text = f"{name}: not all of the file is as it is in a browser:\n{lines}"
        if any(r.code == "SVG_FONT_SUBSTITUTED" for r in seen):
            text += "\n  (for a text in its own typeface, turn it into outlines in the drawing program and export the file again)"
        if strict:
            raise ValueError(text)
        warnings.warn_explicit(SvgWarning(text), SvgWarning, *call_site())

    _pixels = None

    def at_pixel(self, x: float, y: float) -> np.ndarray:
        """Where a pixel of the picture that `P.trace` was given is in the scene now: `x` to the right and `y` down from the
        upper left corner of the whole picture, whatever was cropped of it."""
        from .layer import _down
        from .values import as_point

        if self._pixels is None:
            raise ValueError(f"{self!r} was not traced from a picture: `at_pixel` is for what `P.trace` gives")
        into, at = _down(self, self)
        p = into @ (np.array((x, y, 1.0)) @ self._pixels)
        return as_point([a + b for a, b in zip(p, at)])

    def split(self) -> list:
        """Its shapes in the order they are drawn, as Manim's are its submobjects."""
        return shapes(self)

    def __repr__(self) -> str:
        return f"<SVGMobject {self.__dict__.get('_picture_of', '')!r}>"


def shapes(part) -> list:
    out = []
    for m in part.submobjects:
        if m.visible is False:
            continue
        out += [m] if isinstance(m, VMobject) else shapes(m)
    return out


def _file(given) -> tuple[str, bytes]:
    name, path = _file_of(given)
    return name, path.read_bytes()


def _file_of(given) -> tuple[str, Path]:
    from palladion import files

    try:
        return str(given), files.found(given, call_site()[0])
    except files.FileUnread as e:
        raise FileNotFoundError(f"{str(given)!r}: {e}. Put it beside the script, or in a directory there") from None


__all__ = ["SVGMobject", "SvgWarning"]
