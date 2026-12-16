"""Style: Manim's setters and getters of paint, on a handle's node (C3 AD1, AD4; the `style` family).

Ported from `manim/mobject/mobject.py` and `manim/mobject/types/vectorized_mobject.py`
of Manim CE 0.20.1 (MIT: the licences of 3Blue1Brown and of the Manim Community
developers, MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file): which
members a setter reaches (`family=True` reaches the submobjects first), the defaults
(the current theme's paint: in the default theme Manim's white, no fill, strokes of
width 4), `get_color` (the stroke's colour while the fill is transparent), `fade`,
`fade_to` and the gradient across a family, with colour arithmetic in encoded sRGB.

A handle whose node is a 2D shape (a path, a typeset node) keeps its paint on the
node: `color`, `fill_color`, `fill_opacity`, `stroke_color`, `stroke_width` and
`stroke_opacity`, a value being a number or an `Expr`. Manim's `stroke_width` w is
`w · 0.01` units at the default frame (AD4). A handle whose node is a lit surface
keeps its fill on the node too: the colour as the material's linear `base_color`, the
opacity as the node's `opacity`; it draws no stroke, so a stroke width other than 0 is
refused, and a stroke colour or opacity, which then draws nothing, is kept on the
handle. A collection or an owner keeps the values it was given, as Manim's groups do,
and passes them on; paint on a wrapped node with no paint the package draws (a
camera, a light, a plain group node) is refused.

A colour that follows a value is its three sRGB channels in [0, 1] given where a colour goes,
each a number or an expression: `set_fill(color=(r, g, b))`, `set_stroke(color=(r, g, b))`,
`set_color((r, g, b))`, `color=(r, g, b)` / `fill_color=` / `stroke_color=` at construction.
The node holds the channels as they are (composited in encoded sRGB, as every colour); a read
of the paint gives them back. Manim's `ManimColor` holds numbers, so one built of expressions
is refused naming these forms.

Differences, named: `set_fill`, `set_stroke` and `set_opacity` on a `Group` reach its
members (Manim's `Group` has no such methods and sets an unused attribute). Paint
that the package cannot draw yet raises at the author's line: a gradient of colours
on one shape, a gradient across the glyphs of a typeset node (one node until V2's
glyph nodes), sheen, a background stroke, a cap style (with V1's stroke fields), and
a surface's mesh lines (Manim's `Surface` strokes its faces).
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme.colors import BLACK, Color, _computed, linear_to_srgb, srgb_to_linear
from palladion.theme.colors import color as _color

from . import manim_math as mm
from . import stepping as _stepping
from .stepping import CALL
from .values import fold, is_expr, pack

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


STROKE_WIDTH_UNIT = 0.01

STYLE_KEYWORDS = ("color", "fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity")


class SurfaceStrokeRefused(DiagnosticError, NotImplementedError):
    """MANIM_FORM_UNSUPPORTED for a stroke on a lit surface: Manim's `Surface` strokes the
    outline of each face, which the package does not draw (a NotImplementedError too, as
    the refusal was)."""


def draws_stroke(width) -> bool:
    """Whether a stroke of `width` draws: Manim draws `VMobject.get_stroke_width`'s
    `max(0, width)`, so a width of 0 or below draws nothing; an expression's value is not
    known when the scene is written, so it counts as one that draws."""
    w = fold(width)
    return is_expr(w) or max(0.0, float(w)) > 0


def refuse_surface_stroke(written: str, width, *, animated: bool = False) -> None:
    """Refuses, at the author's line, a stroke of `width` that draws on a lit surface, naming
    the setters' calls that leave it 0 (on the timeline, `.animate`'s)."""
    file, line = X.call_site()
    on = "s.animate." if animated else "s."
    raise SurfaceStrokeRefused(
        "MANIM_FORM_UNSUPPORTED",
        f"{written}: a stroke of width {width!r} on a surface is Manim's outline of each of its faces, which is not "
        f"drawn here (a surface is drawn without its mesh lines). Leave the width 0: `{on}set_stroke(width=0)`, or "
        f"`{on}set_style(stroke_width=0)` where the style is set whole; or draw lines over the surface", file, line)


def apply_style(node, *, color=None, fill_color=None, fill_opacity=None, stroke_color=None, stroke_width=None,
                stroke_opacity=None):
    """Sets the given style keywords on a core shape node; returns it."""
    if color is not None:
        node.fill_color = node.stroke_color = _paint_color(color)
    if fill_color is not None:
        node.fill_color = _paint_color(fill_color)
    if stroke_color is not None:
        node.stroke_color = _paint_color(stroke_color)
    if fill_opacity is not None:
        node.fill_opacity = fill_opacity
    if stroke_opacity is not None:
        node.stroke_opacity = stroke_opacity
    if stroke_width is not None:
        node.stroke_width = stroke_width * STROKE_WIDTH_UNIT
    return node


class _ExpressionColor(Color):
    """A colour whose sRGB channels follow values: what `set_fill(color=(r, g, b))` holds
    where r, g or b is an expression, written on the node as it is, never evaluated."""

    def __new__(cls, channels):
        return tuple.__new__(cls, tuple(channels))

    def __repr__(self) -> str:
        return f"Color(({', '.join(repr(c) for c in self)}))"


def _given_channels(c):
    """`c`'s three channels where it is a colour given as its three sRGB channels with an
    expression among them, each constant expression as its number and the rest as given (the
    numbers' reading, float or byte, is the colour's own); else None."""
    if isinstance(c, Color) or not isinstance(c, (list, tuple, np.ndarray)) or len(c) != 3:
        return None
    flat = list(np.asarray(c, dtype=object).reshape(-1)) if isinstance(c, np.ndarray) else list(c)
    if len(flat) != 3 or not any(is_expr(x) for x in flat):
        return None
    channels = [fold(x) if is_expr(x) else x for x in flat]
    if not all(is_expr(v) or (isinstance(v, (int, float, np.integer, np.floating)) and not isinstance(v, bool))
               for v in channels):
        return None
    return channels


def _expression_color(channels) -> Color:
    """The colour of three sRGB channels in [0, 1], some of them expressions that vary (a number
    outside [0, 1] is refused, as `Color` refuses it)."""
    for v in channels:
        if not is_expr(v) and not 0.0 <= float(v) <= 1.0:
            raise ValueError("a colour that follows a value is its three sRGB channels in [0, 1], each a number "
                             f"or an expression; got {float(v)!r} among them")
    return _ExpressionColor(v if is_expr(v) else float(v) for v in channels)


def _paint_color(c) -> Color:
    if isinstance(c, _ExpressionColor):  # already one (a setter hands its value to `apply_style`)
        return c
    channels = _given_channels(c)
    if channels is not None:
        if any(is_expr(v) for v in channels):  # a colour that follows a value: its sRGB channels, on the node
            return _expression_color(channels)
        return _color(tuple(channels))  # every expression constant: the numbers they are, a colour like any other
    if isinstance(c, (list, tuple)) and c and not isinstance(c, Color) and not isinstance(c[0], (int, float)):
        if len(c) == 1:  # Manim's list of one colour (`get_style()`, what `match_style` passes)
            return BLACK if c[0] is None else _paint_color(c[0])
        raise NotImplementedError("a gradient of colours across one shape is not drawn by the package yet: "
                                  "colour its parts, or use set_color_by_gradient on a group")
    return _color(c)


def _one_value(v, name: str):
    """A number or an expression, as a node's property takes it: Manim's arrays of one
    (`get_fill_opacities()`, what `match_style` passes) give their one value."""
    if isinstance(v, (np.ndarray, list, tuple)):
        a = np.asarray(v, dtype=object).reshape(-1)
        if a.size != 1:
            raise NotImplementedError(f"{name}: {a.size} values across one shape (a gradient) is not drawn by the "
                                      "package yet")
        v = a[0]
    return float(v) if isinstance(v, (int, float, np.integer, np.floating)) and not isinstance(v, bool) else v


def _or_none(color: Color, opacity):
    """Manim's `ManimColor(rgba[:3]) if rgba.any() else None`: black that is fully
    transparent reads as no colour."""
    if any(is_expr(c) for c in color):
        return color  # a colour that follows a value, or a view's recorded blend: its channels stay expressions
    if isinstance(opacity, (int, float)) and opacity == 0 and not any(tuple(color)):
        return None
    return _computed(color)  # a getter's colour is opaque RGB: its paint's opacity is apart, as in Manim


def _pending(what: str, who: str):
    raise NotImplementedError(f"{what} is not in the package yet ({who})")


class StyleMixin:
    def _style_init(self) -> None:
        from palladion.theme.default import current_theme

        t = current_theme()
        self._style = {"fill_color": t.color, "fill_opacity": t.fill_opacity, "stroke_color": t.color,
                       "stroke_width": 0.0 if self._material() else t.stroke_width,
                       "stroke_opacity": t.stroke_opacity}
        self._z_index = 0
        self.sheen_direction = np.array((-1.0, 1.0, 0.0))
        # Manim's background stroke: kept so styles match and round-trip; one of width
        # other than 0 is not drawn by the package yet.
        self._background = {"color": BLACK, "width": 0.0, "opacity": 1.0}
        self.background_image = None

    def _style_members(self) -> list:
        """The members a style setter reaches with `family=True` (and `match_style` pairs):
        the submobjects, as Manim's family walk takes them. An owner whose member is drawn
        through and never painted (a trail's stepped holder) leaves it out."""
        return self._submobjects

    def _paints(self) -> bool:
        node = self.node
        return node is not None and hasattr(type(node), "fill_color")

    def _material(self) -> bool:
        """Whether the node is lit (a surface): its fill is its material's."""
        node = self.node
        return node is not None and hasattr(type(node), "base_color")

    def _get_paint(self, name: str):
        if _IN_CALL and (call := CALL.get()) is not None:  # a baked call: its own paint first, else the source's
            return call.paint(self, name)
        if self._material():
            if name == "fill_color":
                base, authored = tuple(self.node.base("base_color")), self._style.get("material_color")
                # The colour set, while the node holds what it was set to; else the node's,
                # as the 8-bit colour it was made from when that decodes to it exactly.
                if authored is not None and srgb_to_linear(authored) == base:
                    return authored
                c = linear_to_srgb(base)
                if not all(0.0 <= x <= 1.0 for x in c):
                    return c  # a linear value above 1 has no 8-bit colour
                return _color(c.hex) if srgb_to_linear(Color(c.hex)) == base else c
            if name == "fill_opacity":
                return self.node.base("opacity")
            return self._style[name]
        if not self._paints():
            return self._style[name]
        v = self.node.base(name)  # the base, whatever clips the compile has written
        if name == "stroke_width":
            return v / STROKE_WIDTH_UNIT if isinstance(v, float) else v * (1 / STROKE_WIDTH_UNIT)
        if name.endswith("color"):
            if any(is_expr(fold(c)) for c in v):  # a colour that follows a value
                return _ExpressionColor(fold(c) for c in v)
            return _computed(tuple(v))  # what the node holds, unchecked: the SDK's own value
        return v

    def _set_paint(self, name: str, value) -> None:
        from .handle import _guard_edit

        call = CALL.get() if _IN_CALL else None
        if call is None:
            _guard_edit(self)
        if name.endswith("color"):
            value = _paint_color(value)
        else:
            value = _one_value(value, name)
        if call is not None:  # journalled in node units; a collection's own style kept apart
            call.set_paint(self, name, value)
        elif self._paints():
            apply_style(self.node, **{name: value})
        elif self._material():
            self._set_material(name, value)
        elif self.node is not None and not self._owns_members():
            raise NotImplementedError(f"{type(self).__name__}: a {self.node.type_name} node has no {name} the "
                                      "package draws: paint the shapes it holds instead")
        else:
            self._style[name] = value

    def _set_material(self, name: str, value) -> None:
        node = self.node
        value = fold(value)  # a closed expression is its number
        if name == "fill_color":
            node.base_color = srgb_to_linear(value)
            self._style["material_color"] = value
        elif name == "fill_opacity":
            node.opacity = value
        elif name == "stroke_width" and draws_stroke(value):
            refuse_surface_stroke(f"{type(self).__name__}.set_stroke(width={value!r})", value)
        else:
            self._style[name] = value  # a stroke of width 0: its colour and opacity draw nothing

    # -- setters ---------------------------------------------------------------------------
    def set_fill(self, color=None, opacity=None, family: bool = True):
        _guard_family(self, family)
        if color is not None:
            self.__dict__.pop("_manim_color", None)
        if family:
            for s in self._style_members():
                s.set_fill(color, opacity, family)
        if color is not None:
            self._set_paint("fill_color", color)
        if opacity is not None:
            self._set_paint("fill_opacity", opacity)
        return self

    def set_stroke(self, color=None, width=None, opacity=None, background: bool = False, family: bool = True):
        _guard_family(self, family)
        if color is not None and not background:
            self.__dict__.pop("_manim_color", None)
        if background and width is not None and (is_expr(fold(width)) or fold(width) != 0):
            _pending("a background stroke", "C2's stroke layers")
        if family:
            for s in self._style_members():
                s.set_stroke(color, width, opacity, background, family)
        if background:
            record = self._background_record()
            if color is not None:
                record["color"] = _paint_color(color)
            if width is not None:
                record["width"] = float(width)
            if opacity is not None:
                record["opacity"] = _one_value(opacity, "background stroke opacity")
            return self
        if color is not None:
            self._set_paint("stroke_color", color)
        if width is not None:
            self._set_paint("stroke_width", width)
        if opacity is not None:
            self._set_paint("stroke_opacity", opacity)
        return self

    def set_background_stroke(self, **kwargs):
        kwargs["background"] = True
        return self.set_stroke(**kwargs)

    def set_style(self, fill_color=None, fill_opacity=None, stroke_color=None, stroke_width=None, stroke_opacity=None,
                  background_stroke_color=None, background_stroke_width=None, background_stroke_opacity=None,
                  sheen_factor=None, sheen_direction=None, background_image=None, family: bool = True):
        _guard_family(self, family)
        self.set_fill(color=fill_color, opacity=fill_opacity, family=family)
        self.set_stroke(color=stroke_color, width=stroke_width, opacity=stroke_opacity, family=family)
        self.set_background_stroke(color=background_stroke_color, width=background_stroke_width,
                                   opacity=background_stroke_opacity, family=family)
        if sheen_factor:
            self.set_sheen(sheen_factor, sheen_direction, family=family)
        if background_image:
            _pending("a background image", "C2's image layers")
        return self

    def get_style(self, simple: bool = False) -> dict:
        ret = {"stroke_opacity": self.get_stroke_opacity(), "stroke_width": self.get_stroke_width()}
        if simple:
            ret["fill_color"] = self.get_fill_color()
            ret["fill_opacity"] = self.get_fill_opacity()
            ret["stroke_color"] = self.get_stroke_color()
        else:
            ret["fill_color"] = self.get_fill_colors()
            ret["fill_opacity"] = self.get_fill_opacities()
            ret["stroke_color"] = self.get_stroke_colors()
            ret["background_stroke_color"] = self.get_stroke_colors(background=True)
            ret["background_stroke_width"] = self.get_stroke_width(background=True)
            ret["background_stroke_opacity"] = self.get_stroke_opacity(background=True)
            ret["sheen_factor"] = self.get_sheen_factor()
            ret["sheen_direction"] = self.get_sheen_direction()
            ret["background_image"] = self.get_background_image()
        return ret

    def get_background_image(self):
        return self.background_image

    def match_style(self, vmobject, family: bool = True):
        self.set_style(**vmobject.get_style(), family=False)
        if family:
            submobs1, submobs2 = self._style_members(), vmobject._style_members()
            if len(submobs1) == 0:
                return self
            if len(submobs2) == 0:
                submobs2 = [vmobject]
            for sm1, sm2 in zip(*mm.make_even(submobs1, submobs2), strict=True):
                sm1.match_style(sm2)
        return self

    def set_color(self, color, family: bool = True):
        _guard_family(self, family)
        self.set_fill(color, family=family)
        self.set_stroke(color, family=family)
        return self

    def set_opacity(self, opacity, family: bool = True):
        _guard_family(self, family)
        self.set_fill(opacity=opacity, family=family)
        self.set_stroke(opacity=opacity, family=family)
        self.set_stroke(opacity=opacity, family=family, background=True)
        return self

    def fade(self, darkness: float = 0.5, family: bool = True):
        _guard_family(self, family)
        factor = 1.0 - darkness
        self.set_fill(opacity=factor * self.get_fill_opacity(), family=False)
        self.set_stroke(opacity=factor * self.get_stroke_opacity(), family=False)
        self.set_background_stroke(opacity=factor * self.get_stroke_opacity(background=True), family=False)
        if family:
            for s in self._style_members():
                s.fade(darkness, family)
        return self

    def fade_to(self, color, alpha: float, family: bool = True):
        _guard_family(self, family)
        if self._has_own_points():
            new_color = mm.interpolate_color(self.get_color(), _color(color), alpha)
            self.set_color(_computed(new_color), family=False)
        if family:
            for s in self._style_members():
                s.fade_to(color, alpha)
        return self

    def set_color_by_gradient(self, *colors):
        self.set_submobject_colors_by_gradient(*colors)
        return self

    def set_submobject_colors_by_gradient(self, *colors):
        _guard_family(self)
        if len(colors) == 0:
            raise ValueError("Need at least one color")
        if len(colors) == 1:
            return self.set_color(*colors)
        mobs = self.family_members_with_points()
        from .typeset import Typeset

        # A typeset whose glyphs are its members declares them when asked (V6), every one
        # of them (no short cut past the first): the walk read again then reaches their
        # glyphs, as Manim's family does. One whose ink is one node is still refused.
        if [m for m in mobs if isinstance(m, Typeset) and m._glyphs_are_members()]:
            mobs = self.family_members_with_points()
        glyphs = next((m for m in mobs if isinstance(m, Typeset)), None)
        if glyphs is not None:  # before any paint changes
            raise NotImplementedError(f"a gradient across {glyphs!r} colours each of its glyphs, which are its parts "
                                      "in Manim and one node here until V2's glyph nodes: colour it with one colour, "
                                      "or give the gradient to the other members and colour it apart")
        # Manim's Surface is a VGroup of its faces, each a member with points: the gradient is
        # spread over the family with each surface counted as its faces, and a surface whose
        # faces it gives one colour takes that colour; one whose faces it gives several is
        # refused, before any paint changes
        counts = [max(1, getattr(m, "_manim_faces", 1)) for m in mobs]
        spread = mm.color_gradient([_color(c) for c in colors], sum(counts))
        new_colors, at = [], 0
        for mob, n in zip(mobs, counts, strict=True):
            span = spread[at:at + n]
            at += n
            if any(not np.allclose(c, span[0], rtol=0.0, atol=1e-9) for c in span[1:]):
                one = _computed(span[0]).to_hex()
                file, line = X.call_site()
                raise DiagnosticError(
                    "MANIM_FORM_UNSUPPORTED",
                    f"a gradient of {len(colors)} colours over {mob!r}: Manim's Surface is a group of its {n} faces "
                    "and the gradient gives them different colours, and the surface here is one node drawn in one "
                    f"colour. Colour it with one colour, `s.set_color({one!r})` (or `s.animate.set_color({one!r})` on "
                    "the timeline; its first face's colour), and give the gradient to the other members apart",
                    file, line)
            new_colors.append(span[0])
        for mob, c in zip(mobs, new_colors, strict=True):
            mob.set_color(_computed(c), family=False)
        return self

    def set_z_index(self, z_index_value, family: bool = True):
        _guard_family(self, family)
        if family:
            for s in self._style_members():
                s.set_z_index(z_index_value, family=family)
        self.z_index = z_index_value
        return self

    @property
    def z_index(self):
        """The node's (what the package draws at); a collection's own, which has no node. In a
        baked call, the frame's."""
        if _IN_CALL and (call := CALL.get()) is not None:
            return call.z_index(self)
        return self._z_index if self.node is None else self.node.base("z_index")

    @z_index.setter
    def z_index(self, value) -> None:
        from .handle import _guard_edit

        if _IN_CALL and (call := CALL.get()) is not None:  # set at once in Manim, not a value a bake records
            call.refuse_edit(self, "z_index")
        _guard_edit(self)
        if self.node is None:
            self._z_index = value
        else:
            self.node.z_index = value

    def set_sheen(self, factor, direction=None, family: bool = True):
        if factor:
            _pending("sheen (a gradient of the paint)", "C2's paint")
        if direction is not None:
            self.set_sheen_direction(direction, family=family)
        return self

    def set_sheen_direction(self, direction, family: bool = True):
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_edit(self, "the sheen direction")
        mobs = self.get_family() if family else [self]
        for m in mobs:
            m.sheen_direction = np.array(direction, dtype=float)
        return self

    def get_sheen_direction(self) -> np.ndarray:
        return np.array(self.sheen_direction)

    def get_sheen_factor(self) -> float:
        return 0.0

    def set_cap_style(self, cap_style):
        _pending("a stroke cap style", "V1's stroke fields, C3 AD6")

    # -- getters ---------------------------------------------------------------------------
    def get_fill_color(self) -> Color:
        return self.get_fill_colors()[0]

    def get_fill_opacity(self):
        return self._get_paint("fill_opacity")

    def get_fill_colors(self) -> list:
        return [_or_none(self._get_paint("fill_color"), self.get_fill_opacity())]

    def get_fill_opacities(self) -> np.ndarray:
        return pack([self.get_fill_opacity()])

    def get_stroke_color(self, background: bool = False) -> Color:
        return self.get_stroke_colors(background)[0]

    def _background_record(self) -> dict:
        """The background stroke's record: the handle's, or in a baked call the call's own copy."""
        if _IN_CALL and (call := CALL.get()) is not None:
            return call.background_of(self)
        return self._background

    def get_stroke_width(self, background: bool = False):
        if background:
            return max(0.0, self._background_record()["width"])
        w = fold(self._get_paint("stroke_width"))
        if is_expr(w):
            return X.maximum(0.0, w)  # Manim's max(0, w), for a width that varies too
        return max(0.0, w) if isinstance(w, float) else w

    def get_stroke_opacity(self, background: bool = False):
        return self._background_record()["opacity"] if background else self._get_paint("stroke_opacity")

    def get_stroke_colors(self, background: bool = False) -> list:
        color = self._background_record()["color"] if background else self._get_paint("stroke_color")
        return [_or_none(color, self.get_stroke_opacity(background))]

    def get_stroke_opacities(self, background: bool = False) -> np.ndarray:
        return pack([self.get_stroke_opacity(background)])

    def get_opacity(self):
        """OpenGL VMobject's: the fill opacity where there is a fill, else the stroke's."""
        return self.get_fill_opacity() if self._has_fill() else self.get_stroke_opacity()

    def get_colors(self) -> list:
        """OpenGL VMobject's: the stroke colours where there is a stroke, else the fill's."""
        return self.get_stroke_colors() if self._has_stroke() else self.get_fill_colors()

    def _has_fill(self) -> bool:
        return any(self.get_fill_opacities())

    def _has_stroke(self) -> bool:
        return bool(self.get_stroke_width()) and any(self.get_stroke_opacities())

    def get_color(self) -> Color:
        own = self.__dict__.get("_manim_color")  # a bare carrier's colour as Manim parsed it (`_bare_carrier`)
        if own is not None:
            return own
        if np.all(np.array([float(self.get_fill_opacity())]) == 0):
            return self.get_stroke_color()
        return self.get_fill_color()

    def get_gradient_start_and_end_points(self):
        direction = self.get_sheen_direction()
        c = self.get_center()
        bases = np.array([self.get_edge_center(vect) - c for vect in [np.array((1.0, 0, 0)), np.array((0, 1.0, 0)),
                                                                      np.array((0, 0, 1.0))]]).transpose()
        offset = np.dot(bases, direction)
        return (c - offset, c + offset)

    # Manim's attribute forms.
    @property
    def color(self) -> Color:
        return self.get_color()

    @color.setter
    def color(self, value) -> None:
        self.set_color(value)

    @property
    def fill_color(self) -> Color:
        return self.get_fill_color()

    @fill_color.setter
    def fill_color(self, value) -> None:
        self.set_fill(value)

    @property
    def stroke_color(self) -> Color:
        return self.get_stroke_color()

    @stroke_color.setter
    def stroke_color(self, value) -> None:
        self.set_stroke(value)

    @property
    def fill_opacity(self):
        return self.get_fill_opacity()

    @fill_opacity.setter
    def fill_opacity(self, value) -> None:
        self.set_fill(opacity=value, family=False)

    @property
    def stroke_opacity(self):
        return self.get_stroke_opacity()

    @stroke_opacity.setter
    def stroke_opacity(self, value) -> None:
        self.set_stroke(opacity=value, family=False)

    @property
    def stroke_width(self):
        return self.get_stroke_width()

    @stroke_width.setter
    def stroke_width(self, value) -> None:
        self.set_stroke(width=value, family=False)

    def match_color(self, mobject):
        return self.set_color(mobject.get_color())


__all__ = ["STROKE_WIDTH_UNIT", "STYLE_KEYWORDS", "apply_style", "StyleMixin"]


def _guard_family(handle, family: bool = True) -> None:
    """Refuses an edit of a handle the timeline has taken before it changes anything: of
    its whole family when the edit reaches the family, else of the handle alone. In a baked
    call the primitive the edit reaches decides (`stepping.CALL`): it journals or refuses."""
    if _IN_CALL and CALL.get() is not None:
        return
    from .handle import _guard_edit, guard_family

    if family:
        guard_family(handle)
    else:
        _guard_edit(handle)
