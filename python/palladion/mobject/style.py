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

Differences, named: `set_opacity` leaves a plain shape or curve that has no fill without
one, where Manim's fills it in: one made without a fill, or whose fill `set_fill(opacity=0)`
took, until `set_fill` gives it one (`StyleMixin._unfilled`). `set_opacity(0)` takes no fill
away: it hides, and `set_opacity(1)` shows. Everything else (text, an equation, a glyph, a
dot) is as in Manim. `set_fill`, `set_stroke` and `set_opacity` on a `Group` reach its
members (Manim's `Group` has no such methods and sets an unused attribute). Paint
that the package cannot draw yet raises at the author's line: a gradient across the
glyphs of a typeset node (one node until V2's glyph nodes), sheen, a background stroke,
and a surface's mesh lines (Manim's `Surface` strokes its faces).

A gradient or a picture (`palladion.paint`) goes where a colour goes, and a getter gives it back. Manim's
list of colours is one along the sheen's direction, mixed in OKLab. A path alone draws one
(`paint.node`): what else has paint refuses it by name.

**The ends and corners of a stroke** (`cap_style`, `joint_type`: Manim's names, taking its
enums or the plain words) are the path node's `cap` and `join`, one for the whole film: the
package holds them as constants, so `.animate` and an edit after a play refuse them. They
go with the outline to what is made of it (a copy, dashes, a path from a plot, a morph,
which wears its target's). `set_cap_style` and `set_joint_type` reach the members, where
Manim's `set_cap_style` leaves a group's as they are; `match_style` passes on what the
other was given.
"""

from __future__ import annotations

from types import MappingProxyType

import numpy as np

from palladion import expr as X
from palladion.core import Lines
from palladion.core.nodes import CAPS, JOINS, Cutter, CutterPlace, SurfaceMark, _Path2D
from palladion.ir import schema_fb as fb
from palladion.theme.colors import (BLACK, Color, LiveColor, ManimColor, _computed, _live, exact_srgb, is_color,
                                    srgb_to_linear)
from palladion.theme.colors import color as _color
from palladion.paint import node as _gradients
from palladion.paint.gradients import Gradient, Paint, _mixing, faded, from_list, with_stops

from . import manim_math as mm
from . import at_line, plain_reads
from . import stepping as _stepping
from .making_order import SEQ
from .named_order import HELD, Beside
from .frame import authored
from .stepping import CALL
from .values import fold, is_expr, pack
from palladion.theme.constants import CapStyleType, LineJointType
from palladion.theme.default import current_theme
from . import handle as _handle

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())
_SHOWING = False  # inside `set_opacity`: the fill's opacity is for what has a fill
_COLORING = False  # inside `set_color` and `match_style`: the fill's colour is for what has an inside
_FADING = False  # inside `fade`: it says nothing of its fill, which it may take to 0


STROKE_WIDTH_UNIT = 0.01
_SHEEN = np.array((-1.0, 1.0, 0.0))

_BLENDS = {"normal": fb.BlendMode.Normal, "plus": fb.BlendMode.Plus, "screen": fb.BlendMode.Screen,
           "multiply": fb.BlendMode.Multiply, "darken": fb.BlendMode.Darken, "lighten": fb.BlendMode.Lighten,
           "overlay": fb.BlendMode.Overlay, "soft-light": fb.BlendMode.SoftLight, "hard-light": fb.BlendMode.HardLight,
           "color-dodge": fb.BlendMode.ColorDodge, "color-burn": fb.BlendMode.ColorBurn,
           "difference": fb.BlendMode.Difference, "exclusion": fb.BlendMode.Exclusion, "hue": fb.BlendMode.Hue,
           "saturation": fb.BlendMode.Saturation, "color": fb.BlendMode.Color, "luminosity": fb.BlendMode.Luminosity,
           "plus-lighter": fb.BlendMode.PlusLighter}

# What stands in space keeps its paint in properties of its own: the paint's name -> the node's. The rest of the names draw
# nothing there and stay on the handle. A surface's fill is its material's; of a line (`core.Lines`) there is a stroke alone.
SURFACE_PAINT = {"fill_color": "base_color", "fill_opacity": "opacity"}
LINE_PAINT = {"stroke_color": "stroke_color", "stroke_opacity": "opacity", "stroke_width": "stroke_width"}
# A solid that ends a drawn line, its tip (`Surface.ends_a_line`), goes by what is said of a stroke, but for the width.
_OF_A_TIP = {"stroke_color": "fill_color", "stroke_opacity": "fill_opacity", "stroke_width": None}

STYLE_KEYWORDS = ("color", "fill_color", "fill_opacity", "stroke_color", "stroke_width", "stroke_opacity")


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


# How a stroke is drawn, one for the whole film: the constructor's keyword, the path node's field, Manim's
# names of its choices and the package's, and what a message calls it.
_FORMS = {"cap_style": ("cap", CapStyleType, CAPS, "the ends of its stroke"),
          "joint_type": ("join", LineJointType, JOINS, "the corners of its stroke")}
STROKE_FORMS = tuple(_FORMS)


def _form(name: str, value) -> str:
    """The package's word for a cap or a joint an author gave: Manim's enum or the plain word."""
    _, enum, words, _ = _FORMS[name]
    word = value.name.lower() if isinstance(value, enum) else value.lower() if isinstance(value, str) else None
    if word == "auto":
        theme = current_theme()
        return theme.line_cap if name == "cap_style" else theme.line_join
    if word not in words:
        raise ValueError(f"{name} is one of {', '.join(map(repr, words))} (or Manim's {enum.__name__}), not {value!r}")
    return word


def _paint_color(c, handle=None, along=None):
    """What an author gives for a colour of `handle`: a colour, a picture, or a gradient, which a list of colours is,
    `along` its sheen's direction unless said."""
    if isinstance(c, Paint):
        return _drawn_gradient(c, handle)
    if type(c) is ManimColor:
        return c
    if isinstance(c, str) and not is_color(c):  # a token of the theme, which may be more than a colour
        c = _of_theme(c, handle)
        return _drawn_gradient(c, handle) if isinstance(c, Paint) else c
    if _live(c):
        return _color(c)
    if isinstance(c, (list, tuple)) and c and not isinstance(c, Color) and not isinstance(c[0], (int, float)):
        if len(c) == 1:
            return BLACK if c[0] is None else _paint_color(c[0], handle)
        if along is None:
            along = (-1.0, 1.0) if handle is None else handle.sheen_direction
        return _drawn_gradient(from_list(c, along), handle)
    if (shows := getattr(c, "_as_paint", None)) is not None:  # a texture that a shader makes
        return _drawn_gradient(shows(), handle)
    return _color(c)


def _of_theme(name: str, handle):
    """What a token of the theme gives where a colour goes: a colour, a picture, or the gradient its several colours are."""
    from palladion.paint.gradients import LinearGradient
    from palladion.theme import tokens

    got = tokens.token(name) if tokens.has(name) else _color(name)
    if isinstance(got, tuple) and not isinstance(got, (Color, LiveColor)):
        got = LinearGradient(*got)
    if not isinstance(got, (Color, LiveColor, Paint)):
        raise TypeError(f"the token {name!r} is no colour, and one is needed here" + ("" if handle is None else f" (for {handle!r})"))
    return got


def _drawn_gradient(gradient, handle):
    """`gradient`, where `handle` can be painted with one: a path, and a collection, which passes it on."""
    node = None if handle is None else handle.node
    if handle is not None and (_gradients.takes_gradients(node) or node is None or
                               handle._owns_members() and not handle._paints()):
        return gradient
    who = "this" if handle is None else repr(handle)
    if handle is not None and handle._material() and not isinstance(gradient, Gradient):  # a surface wears a picture
        if _gradients.shaded(gradient):
            raise TypeError(f"{gradient!r} given to {who}: a ShaderPaint is for a flat shape. A surface wears a ShaderMaterial, `material=`")
        if _IN_CALL and CALL.get() is not None:
            raise NotImplementedError(f"{who}: an updater does not give a surface {gradient!r}: give it before the timeline")
        return gradient
    raise NotImplementedError(
        f"{gradient!r} given to {who}, which is painted with one colour: shapes made of paths take a gradient, a picture or a ShaderPaint. " + (
            "Lay it on a rectangle and see that through the letters, `P.Layer(panel, mask=words)`" + (
                "; to colour them one by one, `set_color_by_gradient(a, b)`" if isinstance(gradient, Gradient) else "")
            if hasattr(handle, "_glyphs") else
            "Give this one colour, or lay a shape with it over it"))


def _one_value(v, name: str):
    """A number or an expression, as a node's property takes it: Manim's arrays of one
    (`get_fill_opacities()`, what `match_style` passes) give their one value, a token of the theme its number."""
    if isinstance(v, str):
        from palladion.theme.tokens import named

        return named(v, name, "number")
    if isinstance(v, (np.ndarray, list, tuple)):
        a = np.asarray(v, dtype=object).reshape(-1)
        if a.size != 1:
            raise NotImplementedError(f"{name}: {a.size} values across one shape (a gradient) is not drawn by the "
                                      "package yet")
        v = a[0]
    return float(v) if isinstance(v, (int, float, np.integer, np.floating)) and not isinstance(v, bool) else v


def _stepping_now() -> bool:
    """Whether an updater's step is being made, which paints a frame and says nothing of the object."""
    return _IN_CALL and CALL.get() is not None


def _is_zero(v) -> bool:
    """Whether a value of paint is the number 0: one that varies is not."""
    v = fold(v)
    return not is_expr(v) and v == 0


def _or_none(color: Color, opacity):
    """Manim's `ManimColor(rgba[:3]) if rgba.any() else None`: black that is fully
    transparent reads as no colour."""
    if isinstance(color, Paint):
        return color
    opacity = plain_reads.for_decision(opacity)
    if any(is_expr(c) for c in color):
        return color  # a token of the theme, or an animation view's recorded blend: its channels stay expressions
    if isinstance(opacity, (int, float)) and opacity == 0 and not any(tuple(color)):
        return None
    return _computed(color)  # a getter's colour is opaque RGB: its paint's opacity is apart, as in Manim


def _pending(what: str, who: str):
    raise NotImplementedError(f"{what} is not in the package yet ({who})")


_SETTERS = "set_color", "set_fill", "set_stroke", "_set_paint", "_paints", "_say_fill", "_fills"
_OWN_SETTERS: dict = {}  # by class: `_own_setters`
_ONE_COLOR = frozenset((ManimColor, str, type(None)))  # the types of what is no gradient, nor a list of colours
_MARKS = frozenset(("_taken_by", "_named"))  # an edit of a handle that has one is refused, or told of


def _own_setters(cls) -> bool:
    """Whether a path's class sets its paint its own way (`_first_paint`)."""
    known = _OWN_SETTERS.get(cls)
    if known is None:
        from .vmobject import VMobject

        known = _OWN_SETTERS[cls] = any(getattr(cls, n) is not getattr(VMobject, n) for n in _SETTERS)
    return known


def undrawn_field(handle, prop):
    """Storage for a script-visible paint which has no clip."""
    if prop.startswith("background_stroke_"):
        return handle._background, prop.removeprefix("background_stroke_")
    return handle._style, prop


def drawn(handle) -> list:
    """The objects `handle` stands for in the order things are drawn in: itself, or a group's members."""
    from palladion.mobject.membership import members_now

    out = [] if handle.node is None else [handle]
    if not handle._owns_members():
        out += [x for m in members_now(handle) for x in drawn(m)]
    return out


def is_solid(handle) -> bool:
    """Whether what `handle` draws is things of space alone, surfaces and lines, which hide one another by depth."""
    def solid(n) -> bool:
        drawn = [c for c in n.children if not isinstance(c, (Cutter, CutterPlace))]
        return hasattr(type(n), "base_color") or isinstance(n, Lines) or bool(drawn) and all(map(solid, drawn))

    return handle.node is not None and solid(handle.node)


def refuse_solids(handle, method: str) -> None:
    for m in drawn(handle):
        if is_solid(m) and not (method == "set_z_index" and isinstance(m.node, SurfaceMark)):  # which lie on one another by that
            raise NotImplementedError(
                f"{method}: {m!r} stands in space, and there what is nearer the camera hides what is behind it. "
                "Move it nearer the camera or away from it")


def _holds_picture(h) -> bool:
    return any(getattr(s, "_FADES_WHOLE", False) or _holds_picture(s) for s in h._submobjects)


class StyleMixin:
    def _style_init(self) -> None:
        t = current_theme()
        color, width = (t["color"], t["stroke_width"]) if self._VALUE else (t.color, t.stroke_width)
        self._style = {"fill_color": color, "fill_opacity": 0.0 if self._is_line() else t.fill_opacity, "stroke_color": color,
                       "stroke_width": 0.0 if self._material() else width,
                       "stroke_opacity": t.stroke_opacity}
        self._z_index = 0
        self.sheen_direction = _SHEEN.copy()
        # Manim's background stroke: kept so styles match and round-trip; one of width
        # other than 0 is not drawn by the package yet.
        self._background = {"color": BLACK, "width": 0.0, "opacity": 1.0}
        self.background_image = None

    def _paints(self) -> bool:
        node = self.node
        return node is not None and hasattr(type(node), "fill_color")

    def _material(self) -> bool:
        """Whether the node is lit (a surface): its fill is its material's."""
        node = self.node
        return node is not None and hasattr(type(node), "base_color")

    def _said_of(self, name: str) -> str | None:
        """What of this object's paint is meant by `name`; None, nothing."""
        return _OF_A_TIP.get(name, name) if getattr(self.node, "ends_a_line", False) else name

    def _is_line(self) -> bool:
        """Whether the node is a line in space: its paint is a stroke's, and it has no inside."""
        return isinstance(self.node, Lines)

    def _kept_in(self) -> dict:
        """The properties that the paint of a thing of space is kept in, by the paint's name; none of anything else."""
        return SURFACE_PAINT if self._material() else LINE_PAINT if self._is_line() else {}

    def _get_paint(self, name: str):
        name = self._said_of(name) or name
        if _IN_CALL and (call := CALL.get()) is not None:  # a baked call: its own paint first, else the source's
            return call.paint(self, name)
        if self._material():
            if name == "fill_color":
                base, authored = tuple(self.node.base("base_color")), self._style.get("material_color")
                # The colour set, while the node holds what it was set to; else the node's,
                # as the 8-bit colour it was made from when that decodes to it exactly.
                if authored is not None and srgb_to_linear(authored) == base:
                    return authored
                return exact_srgb(base)
            if name == "fill_opacity":
                return self.node.base("opacity")
            return self._style[name]
        kept = LINE_PAINT if self._is_line() else {}
        if not self._paints() and name not in kept:
            return self._style[name]
        v = self.node.base(kept.get(name, name))  # the base, whatever clips the compile has written
        if name == "stroke_width":
            return v / STROKE_WIDTH_UNIT if isinstance(v, float) else v * (1 / STROKE_WIDTH_UNIT)
        if name.endswith("color"):
            if (gradient := _gradients.given(self.node, _gradients.part_of(name))) is not None:
                return gradient
            return _computed(tuple(v))  # what the node holds, unchecked: the SDK's own value
        return v

    # -- what stands in the light ----------------------------------------------------------
    @property
    def emission(self):
        """The colour of the light a thing of the 3D scene gives of its own, or an `ImagePaint` that says it at each place, or
        None: `globe.emission = P.YELLOW`. It is added to what the lamps make of it."""
        from palladion.three_d import emission

        return emission.emission(self)

    @emission.setter
    def emission(self, value) -> None:
        self._shines(emission=value)

    @property
    def emission_strength(self):
        """How much of that light there is, from 0: at 1 a white one is as bright as white paper in full light, and what is
        above it blooms, where the frame has a bloom."""
        from palladion.three_d import emission

        return emission.emission_strength(self)

    @emission_strength.setter
    def emission_strength(self, value) -> None:
        self._shines(emission_strength=value)

    @property
    def unlit(self) -> bool:
        """Whether it is seen in its colour as that is written, as a flat drawing is: no lamp on it, no shadow of it or on it, and
        neither haze nor the film's look over it."""
        from palladion.three_d import emission

        return emission.unlit(self)

    @unlit.setter
    def unlit(self, value) -> None:
        self._shines(unlit=value)

    def _shines(self, **said) -> None:
        from palladion.three_d import emission

        emission.say(self, said)

    def _get_light(self) -> tuple:
        from palladion.three_d import emission

        return emission.light(self.node)

    @property
    def roughness(self):
        """How rough what it holds is (a `P.Sphere`'s and the like), from 0, polished, to 1, where that is all alike."""
        return self._finish("roughness")

    @roughness.setter
    def roughness(self, value) -> None:
        self._finish("roughness", value)

    @property
    def metalness(self):
        """How much of what it holds is metal, from 0 to 1, where that is all alike."""
        return self._finish("metalness")

    @metalness.setter
    def metalness(self, value) -> None:
        self._finish("metalness", value)

    def _finish(self, name: str, *value):
        from palladion.three_d import emission

        return emission.finish(self, name, *value)

    def _set_paint(self, name: str, value) -> None:
        call = CALL.get() if _IN_CALL else None
        if call is None:
            _handle._guard_edit(self)
        if (name := self._said_of(name)) is None:
            return
        if name.endswith("color"):
            value = _paint_color(value, self)
        else:
            value = _one_value(value, name)
        if self._is_line():
            self._refuse_of_a_line(name, value)
        if call is not None:  # journalled in node units; a collection's own style kept apart
            call.set_paint(self, name, value)
        elif self._paints():
            if name.endswith("color") and isinstance(self.node, _Path2D):
                _gradients.put(self.node, _gradients.part_of(name), value)
                value = _gradients.middle(value) if isinstance(value, Paint) else value
            apply_style(self.node, **{name: value})
            self._paint_written([name])
        elif self._material():
            self._set_material(name, value)
            self._paint_written(["opacity"] if name == "fill_opacity" else [])
        elif self._is_line():
            if name in LINE_PAINT:
                setattr(self.node, LINE_PAINT[name], value * STROKE_WIDTH_UNIT if name == "stroke_width" else value)
                self._paint_written([LINE_PAINT[name]])
            else:
                self._style[name] = value  # a fill of none: its colour draws nothing
        elif isinstance(self.node, CutterPlace):  # it is not drawn, whatever its colours
            self._style[name] = value
        elif self.node is not None and not self._owns_members() and not self._PAINTED_ELSEWHERE:
            raise NotImplementedError(f"{type(self).__name__}: a {self.node.type_name} node has no {name} the "
                                      "package draws: paint the shapes it holds instead")
        else:
            self._style[name] = value

    def _paint_written(self, props) -> None:
        """Tells `edits` that this setter wrote `props` of the node's paint, where an item names
        this handle (its edit is named at its own line, so the node's change is not named again)."""
        if props and self.__dict__.get("_named") and "_real" not in self.__dict__:
            from .edits import paint_written

            paint_written(self.node, props)

    def _set_material(self, name: str, value) -> None:
        node = self.node
        if name == "fill_color" and node.clear is not None:
            from palladion.three_d.clear import refuse_beside

            refuse_beside(type(self).__name__, "color", node._clear_said)
        if name == "fill_color" and node.shader is not None:
            from palladion.three_d.materials import refuse_color

            if isinstance(value, Paint):
                raise TypeError(f"{type(self).__name__}: the colour that its material reads is one colour, not {type(value).__name__}")
            refuse_color(type(self).__name__, node)
        if isinstance(value, Paint):
            if name == "fill_color":
                from palladion.three_d.images import wear

                wear(self, value)
            return  # its stroke, which draws nothing
        value = fold(value)  # a closed expression is its number
        if name == "fill_color":
            if _live(value):
                raise NotImplementedError(f"{type(self).__name__}: the colour of a lit surface does not follow a value "
                                          "yet: give it one colour, or animate it with `.animate.set_color(...)`")
            node.base_color = srgb_to_linear(value)
            node.color_by = node.color_scale = None  # one colour now, whatever it was coloured by
            if node.maps:
                from palladion.three_d.images import tidy

                node.maps = tuple(m for m in node.maps if m.kind != "color")
                tidy(node)
            self._style["material_color"] = value
        elif name == "fill_opacity":
            node.opacity = value
        elif name == "stroke_width" and (is_expr(value) or value != 0):
            raise NotImplementedError(f"{type(self).__name__}: a surface's mesh lines (a stroke of width {value!r}) "
                                      "are not drawn by the package: draw lines over it, or leave the width 0")
        else:
            self._style[name] = value  # a stroke of width 0: its colour and opacity draw nothing

    def _refuse_of_a_line(self, name: str, value) -> None:
        """What a line in space can't have: an inside, and a colour beside the light that it is."""
        real = getattr(self, "_real", self)
        if name == "fill_opacity" and not _is_zero(value) or name == "fill_color" and not _COLORING:
            raise NotImplementedError(f"{real!r} is a line in space, which has no inside to fill: its colour is its stroke's, "
                                      "`set_color(...)` or `set_stroke(...)`")
        if name == "stroke_color" and not self.unlit and any(is_expr(c) or c != 0 for c in tuple(value)[:3]):
            from palladion.three_d.emission import refuse_colour_beside

            refuse_colour_beside(real)

    # -- a shape without a fill ------------------------------------------------------------
    # The mark of a plain shape or curve that was made without a fill (`Mobject.__init__`) or whose fill
    # `set_fill(opacity=0)` took, which `set_opacity` leaves without one. It is known, never inferred:
    # what nothing says it of has a fill. What the timeline's statements say of it is apart, each at its
    # line (`_fill_said`, read by `animate.fills`; for an updater, which runs over a span of the film, by
    # `animation.fill_spans`).
    _unfilled = False

    def _fills(self) -> bool:
        """Whether `set_opacity` writes its fill too."""
        return CALL.get().fills(self) if _stepping_now() else self._made_filled()

    def _made_filled(self) -> bool:
        """Whether it has a fill before the timeline. A marked shape has one where its node was given one, and
        where it has no stroke: nothing else would show it."""
        return not self._is_line() and (not self._unfilled or not self._stroked() or not _is_zero(authored(self.node, "fill_opacity")[0]))

    def _say_fill(self, filled: bool) -> None:
        """A statement gives it a fill or takes it; `set_opacity` (`_SHOWING`) writes the one it has."""
        if _stepping_now():
            if not _SHOWING:
                CALL.get().says_fill(self, filled)
        elif self._unfilled == filled:
            self._unfilled = not filled

    def _stroked(self) -> bool:
        return not _is_zero(authored(self.node, "stroke_width")[0])

    def _first_paint(self, color, fill_color, fill_opacity, stroke_color, stroke_width, stroke_opacity) -> None:
        """`set_color(color)`, `set_fill(fill_color, fill_opacity)` and `set_stroke(stroke_color, stroke_width,
        stroke_opacity)` of a shape in the making: alone, on a node nobody has seen, so that nothing is to be
        refused or told. Where its class sets its paint its own way, or the handle was made before and an item has
        it since (`m.__init__(...)` a second time), or a colour may be a gradient, those three."""
        if (_IN_CALL or _SHOWING or _FADING or fill_opacity is None or stroke_width is None or stroke_opacity is None
                or _own_setters(type(self)) or not _MARKS.isdisjoint(self.__dict__)
                or not (_ONE_COLOR >= {type(color), type(fill_color), type(stroke_color)})):
            self.set_color(color, family=False)
            self.set_fill(fill_color, fill_opacity, family=False)
            self.set_stroke(stroke_color, stroke_width, stroke_opacity, family=False)
            return
        node = self.node
        node.fill_color = node.stroke_color = _paint_color(color)
        if fill_color is not None:
            node.fill_color = _paint_color(fill_color)
        node.fill_opacity = fill_opacity = _one_value(fill_opacity, "fill_opacity")
        self._say_fill(not _is_zero(fill_opacity))
        if stroke_color is not None:
            node.stroke_color = _paint_color(stroke_color)
        node.stroke_width = _one_value(stroke_width, "stroke_width") * STROKE_WIDTH_UNIT
        node.stroke_opacity = _one_value(stroke_opacity, "stroke_opacity")

    # -- setters ---------------------------------------------------------------------------
    def set_fill(self, color=None, opacity=None, family: bool = True):
        """The colour and the opacity of the fill. An opacity above 0 gives a fill to what has none, and 0
        takes the fill of a shape that has a stroke."""
        _guard_family(self, family)
        if family:
            for s in self._submobjects:
                s.set_fill(color, opacity, family)
        if color is not None:
            self._set_paint("fill_color", color)
        if opacity is not None and (not _SHOWING or self._fills()):
            self._set_paint("fill_opacity", opacity)
            filled = _SHOWING or not _is_zero(_one_value(opacity, "fill_opacity"))
            if not _FADING and (filled or isinstance(self.node, _Path2D)):
                self._say_fill(filled)
        return self

    def set_stroke(self, color=None, width=None, opacity=None, background: bool = False, family: bool = True):
        _guard_family(self, family)
        if background and width is not None and (is_expr(fold(width)) or fold(width) != 0):
            _pending("a background stroke", "C2's stroke layers")
        if family:
            for s in self._submobjects:
                s.set_stroke(color, width, opacity, background, family)
        if background:
            if color is not None:
                self._set_background("color", _paint_color(color))
            if width is not None:
                self._set_background("width", float(width))
            if opacity is not None:
                self._set_background("opacity", _one_value(opacity, "background stroke opacity"))
            return self
        if color is not None:
            self._set_paint("stroke_color", color)
        if width is not None:
            self._set_paint("stroke_width", width)
        if opacity is not None:
            self._set_paint("stroke_opacity", opacity)
        return self

    # -- the ends and the corners of the stroke -----------------------------------------------
    _stroke_forms = MappingProxyType({})  # what the author gave this handle, by keyword

    def _set_stroke_form(self, name: str, value, family: bool = True, member: bool = False):
        value = _form(name, value)
        if not member:
            if _stepping_now():
                CALL.get().refuse_edit(self, _FORMS[name][3])
            _guard_family(self, family)
        if self._is_line() and name == "cap_style":
            self.node.cap = CAPS[value]
        elif self._paints() and not isinstance(self.node, _Path2D) or self._kept_in():
            self._refuse_stroke_form(name, member)
            return self
        if isinstance(self.node, _Path2D):
            setattr(self.node, _FORMS[name][0], _FORMS[name][2][value])
        self._stroke_forms = {**self._stroke_forms, name: value}
        for s in self._submobjects if family else ():
            s._set_stroke_form(name, value, member=True)
        return self

    def _refuse_stroke_form(self, name: str, member: bool) -> None:
        """Letters and lit surfaces, whose nodes have no such field. In a group they are passed by, unless a
        joint is asked of an outline that is drawn, which would come out with another."""
        letters, ends = self._paints(), name == "cap_style"
        if member and (ends or not letters or _is_zero(authored(self.node, "stroke_width")[0])):
            return
        why = ("a line in space turns its corners in one way" if self._is_line() else
               "it is drawn without a stroke" if not letters else
               "the outline of a letter is closed, so it has no ends" if ends else
               "the outline of a letter has mitred corners in the package")
        raise NotImplementedError(f"set_{name}(...) on {self!r}: {why}. Set {name} on the lines and shapes")

    def _take_stroke_form(self, other) -> None:
        """The ends and corners of `other`, whose outline this handle's own is made of."""
        a, b = self.node, other.node
        if isinstance(a, _Path2D) and isinstance(b, _Path2D):
            a.cap, a.join = b.cap, b.join
        if other._stroke_forms:
            self._stroke_forms = dict(other._stroke_forms)

    def _init_stroke_form(self, cap_style, joint_type) -> None:
        """A constructor's keywords."""
        if cap_style is not None:
            self.set_cap_style(cap_style)
        if joint_type is not None:
            self.set_joint_type(joint_type)

    def set_cap_style(self, cap_style, family: bool = True):
        """How the open ends of its stroke are drawn: `"butt"` (cut off at the end, the default), `"round"`
        (a half disc past it) or `"square"`; Manim's `CapStyleType` too. For the whole film."""
        return self._set_stroke_form("cap_style", cap_style, family)

    def set_joint_type(self, joint_type, family: bool = True):
        """How its stroke turns a corner: `"miter"` (a point, the default), `"round"` or `"bevel"`; Manim's
        `LineJointType` too. For the whole film."""
        return self._set_stroke_form("joint_type", joint_type, family)

    def _read_stroke_form(self, name: str):
        field, enum, words, _ = _FORMS[name]
        if isinstance(self.node, _Path2D) or self._is_line() and name == "cap_style":
            word = next(w for w, v in words.items() if v == getattr(self.node, field))
        else:
            word = self._stroke_forms.get(name) or _form(name, "auto")
        return enum[word.upper()]

    @property
    def cap_style(self) -> CapStyleType:
        return self._read_stroke_form("cap_style")

    @cap_style.setter
    def cap_style(self, value) -> None:
        self.set_cap_style(value)

    @property
    def joint_type(self) -> LineJointType:
        return self._read_stroke_form("joint_type")

    @joint_type.setter
    def joint_type(self, value) -> None:
        self.set_joint_type(value)

    def _set_background(self, key, value):
        self._background_record()[key] = value

    def set_background_stroke(self, **kwargs):
        kwargs["background"] = True
        return self.set_stroke(**kwargs)

    def set_style(self, fill_color=None, fill_opacity=None, stroke_color=None, stroke_width=None, stroke_opacity=None,
                  background_stroke_color=None, background_stroke_width=None, background_stroke_opacity=None,
                  sheen_factor=None, sheen_direction=None, background_image=None, family: bool = True, *,
                  cap_style=None, joint_type=None):
        _guard_family(self, family)
        self.set_fill(color=fill_color, opacity=fill_opacity, family=family)
        self.set_stroke(color=stroke_color, width=stroke_width, opacity=stroke_opacity, family=family)
        self.set_background_stroke(color=background_stroke_color, width=background_stroke_width,
                                   opacity=background_stroke_opacity, family=family)
        if sheen_factor:
            self.set_sheen(sheen_factor, sheen_direction, family=family)
        if background_image:
            _pending("a background image", "C2's image layers")
        if cap_style is not None:
            self.set_cap_style(cap_style, family)
        if joint_type is not None:
            self.set_joint_type(joint_type, family)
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

    def _prepare_family_paint(self) -> None:
        """Settle deferred member colours before a read, not a whole-family replacement."""

    def _paint_each(self, members, looks):
        """Gives each of `members`, of its family, a paint of its own: `looks` has the keywords of `set_fill` and
        those of `set_stroke` for each (`at_line`, by `.animate`)."""
        for m, (fill, stroke) in zip(members, looks, strict=True):
            if fill:
                m.set_fill(**fill)
            if stroke:
                m.set_stroke(**stroke)

    def match_style(self, vmobject, family: bool = True):
        global _COLORING

        if family and self._submobjects and isinstance(vmobject, StyleMixin):
            vmobject._prepare_family_paint()
        outer, _COLORING = _COLORING, True
        try:
            self.set_style(**vmobject.get_style(), family=False)
        finally:
            _COLORING = outer
        if isinstance(vmobject, StyleMixin) and vmobject._paints() and isinstance(self.node, _Path2D):
            self._say_fill(vmobject._fills())  # what the other hides, this one hides
        if isinstance(vmobject, StyleMixin) and not (_handle.is_view(self) or _stepping_now()):  # one for the whole film
            for name, value in vmobject._stroke_forms.items():
                self._set_stroke_form(name, value, family=False, member=True)
        if family:
            submobs1, submobs2 = self._submobjects, vmobject._submobjects
            if len(submobs1) == 0:
                return self
            if len(submobs2) == 0:
                submobs2 = [vmobject]
            for sm1, sm2 in zip(*mm.make_even(submobs1, submobs2), strict=True):
                sm1.match_style(sm2)
        return self

    def set_color(self, color, family: bool = True):
        global _COLORING

        _guard_family(self, family)
        outer, _COLORING = _COLORING, True
        try:
            self.set_fill(color, family=family)
        finally:
            _COLORING = outer
        self.set_stroke(color, family=family)
        return self

    def set_opacity(self, opacity, family: bool = True):
        """The opacity of its fill and its stroke. A plain shape or curve without a fill stays without one
        (`set_fill(opacity=...)` fills it). `set_opacity(0)` hides, and `set_opacity(1)` shows again."""
        global _SHOWING

        _guard_family(self, family)
        if family and _holds_picture(self):  # a layer in it fades as one picture
            self.set_opacity(opacity, family=False)
            for s in self._submobjects:
                s.set_opacity(opacity)
            return self
        outer, _SHOWING = _SHOWING, True
        try:
            self.set_fill(opacity=opacity, family=family)
        finally:
            _SHOWING = outer
        self.set_stroke(opacity=opacity, family=family)
        self.set_stroke(opacity=opacity, family=family, background=True)
        return self

    def fade(self, darkness: float = 0.5, family: bool = True):
        global _FADING

        _guard_family(self, family)
        factor = 1.0 - darkness
        if self._unfilled and self._fills() and not _stepping_now():
            self._unfilled = False  # known by its opacity, which this may take to 0
        fill, stroke = factor * self.get_fill_opacity(), factor * self.get_stroke_opacity()  # which may be one thing, a tip's
        outer, _FADING = _FADING, True
        try:
            self.set_fill(opacity=fill, family=False)
        finally:
            _FADING = outer
        self.set_stroke(opacity=stroke, family=False)
        self.set_background_stroke(opacity=factor * self.get_stroke_opacity(background=True), family=False)
        if family:
            for s in self._submobjects:
                s.fade(darkness, family)
        return self

    def fade_to(self, color, alpha: float, family: bool = True):
        from palladion.paint.images import ImagePaint

        _guard_family(self, family)
        if self._has_own_points():
            now = self.get_color()
            if isinstance(now, Paint) and not isinstance(now, Gradient) and type(now) is not ImagePaint:
                raise NotImplementedError(f"fade_to on {self!r}, which is painted with {now!r}: lay a shape of the colour over "
                                          "it, as transparent as the picture is to stay")
            before = _gradients.lies(self.node) if isinstance(now, Gradient) else {}
            self.set_color(faded(now, _color(color), alpha) if isinstance(now, Gradient) else now.faded(_color(color), alpha) if isinstance(now, Paint) else
                           _computed(mm.interpolate_color(now, _color(color), alpha)), family=False)
            _gradients.lie(self.node, before)
        if family:
            for s in self._submobjects:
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
        new_colors = mm.color_gradient([_color(c) for c in colors], len(mobs))
        for mob, c in zip(mobs, new_colors, strict=True):
            mob.set_color(_computed(c), family=False)
        return self

    def set_z_index(self, z_index_value, family: bool = True):
        """What has the higher number lies in front, whenever it came on; the default is 0. Where the
        numbers are equal, what came on later lies in front. A group's goes to its members; an object
        drawn as one (axes, an equation, a table) has one place among what is beside it, and its parts
        keep theirs in it."""
        if _IN_CALL and (call := CALL.get()) is not None:  # set at once in Manim, not a value a bake records
            call.refuse_edit(self, "z_index")
        refuse_solids(self, "set_z_index")
        family = family and not self._owns_members()
        _guard_family(self, family)
        if family:
            for s in self._submobjects:
                s.set_z_index(z_index_value)
        self._put_z_index(z_index_value)
        if self.node is not None and _handle._authored_method() in ("set_z_index", "z_index", "set"):
            self.node._z_site = X.call_site()
            for m in self.get_family()[1:] if family else ():  # said of this one, and of them through it
                if m.node is not None:
                    m.node.__dict__.pop("_z_site", None)
        return self

    def _put_z_index(self, value) -> None:
        if self.node is None:
            self._z_index = value
        else:
            self.node.z_index, self.node._z_said = value, True

    @property
    def z_index(self):
        """The node's (what the package draws at); a collection's own, which has no node. In a
        baked call, the frame's."""
        if _IN_CALL and (call := CALL.get()) is not None:
            return call.z_index(self)
        now = at_line.now(self, "z_index")
        return now._z_index if now.node is None else now.node.base("z_index")

    @z_index.setter
    def z_index(self, value) -> None:
        self.set_z_index(value)

    def set_order(self, order=None, *, in_front_of=None, behind=None):
        """`cup.set_order(in_front_of=hand)` draws it directly over `hand`, and `arm.set_order(behind=friend)` directly under
        `friend`, wherever that lies, in a group of its own or not and whatever the `z_index` of either. It is then in the
        picture the other is in, and fades and is cut with that. It holds until `cup.set_order()` gives it its own place
        again, or another word says where it lies.

        `set_order("front")` puts it in front of what it is drawn among and `set_order("back")` behind that: the scene's
        objects of its `z_index`, or, for a part of an object drawn as one, the other parts. Said of one that is not on
        screen yet, it says where it comes on."""
        if (order is not None) + (in_front_of is not None) + (behind is not None) > 1:
            raise TypeError("set_order says one place: `set_order(in_front_of=y)`, `set_order(behind=y)`, "
                            '`set_order("front")`, `set_order("back")`, or `set_order()` for its own place again')
        if order not in (None, "front", "back"):
            raise ValueError(f'set_order takes "front" or "back", or an object, `in_front_of=y` or `behind=y`, not {order!r}')
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_edit(self, "the order")
        refuse_solids(self, "set_order")
        named = None if order is not None or in_front_of is behind is None else Beside.of(
            behind if in_front_of is None else in_front_of, in_front_of is None)
        _guard_family(self, not self._owns_members())
        self._put_beside(named)
        if order is not None:
            self._put_order(order)
        return self

    def _put_order(self, order: str) -> None:
        when = next(SEQ)
        for k, m in enumerate(drawn(self)):
            m.node._order_said = when, order, k

    def _put_beside(self, named: Beside | None) -> None:
        for m in drawn(self):
            vars(m.node).pop(HELD, None)
            if named is not None:
                setattr(m.node, HELD, named)

    def set_blend(self, mode: str):
        """How what it draws meets what lies below it: "normal", "plus" (light added), "screen", "multiply", "darken",
        "lighten", "overlay", "soft-light", "hard-light", "color-dodge", "color-burn", "difference", "exclusion", "hue",
        "saturation", "color", "luminosity" or "plus-lighter", as design tools name them. A line in space (`P.Curve3D`) hides what is
        behind it, "normal", or adds to it: light as light, and a drawing as "screen" does, for "plus" too. One that holds its members as a drawing of its own (axes, an equation, a
        `Layer`) blends as one picture; any other group blends each of its members. It holds for the whole scene."""
        if mode not in _BLENDS:
            raise ValueError(f"blend is one of {', '.join(map(repr, _BLENDS))}, not {mode!r}")
        if _handle.is_view(self) or _IN_CALL and CALL.get() is not None:
            raise NotImplementedError(f"a blend mode does not change during the scene: give {self!r} its own when it is "
                                      "made, or lay a copy with the other mode over it and fade from one to the other")
        _guard_family(self)
        if self._is_line():
            if mode not in ("normal", "plus", "screen"):
                raise NotImplementedError(f"{self!r}, a line in space, hides what is behind it, blend \"normal\", or adds to it, \"plus\" "
                                          f"or \"screen\": {mode!r} is of drawings that lie on one another")
            self.node.covers = mode == "normal"
        elif self.node is not None:
            self.node.blend = _BLENDS[mode]
        else:
            for s in self._submobjects:
                s.set_blend(mode)
        return self

    def set_brightness(self, brightness):
        """How strong the light of what it draws is: 1 its colours as they are, .5 dimmed by half, and above 1 light that shines:
        a flame, a spark, a line that glows where it crosses another (`blend="plus"`). It multiplies light as lamps and cameras
        do, so 2 is twice the light and not twice the number of a colour. Above 1 is for what stands in the world (`at_distance`),
        and for what lies flat on the frame where the camera has a finish (`scene.camera.set(bloom=1)`); without one a flat
        drawing has no light over white, and the build refuses the number. It ends at 19,000, where a star or an arc is a `PointSource`. In a plain group each member is given it, and an
        arrow's tip with its shaft; what is a drawing of its own (a layer, axes, an equation) has it over what its parts have."""
        from .effects import _number

        brightness = _number("a brightness", brightness)
        _guard_family(self)
        if self.node is not None:
            self._set_number("brightness", brightness)
        if self.node is None or not self._owns_members():  # the parts of an owner lie under its node
            for s in self._submobjects:
                s.set_brightness(brightness)
        return self

    def get_brightness(self):
        """Its own (`set_brightness`), not what a group that holds it adds; a plain group's is its first member's."""
        if self.node is None and self._submobjects:
            return self._submobjects[0].get_brightness()
        return 1.0 if self.node is None else self._get_number("brightness")

    def set_sheen(self, factor, direction=None, family: bool = True):
        if factor:
            raise NotImplementedError("set_sheen is not in the package: write the light it adds as a gradient, "
                                      "`shape.set_fill(P.LinearGradient(dark, light, direction=UL))`")
        if direction is not None:
            self.set_sheen_direction(direction, family=family)
        return self

    def set_sheen_direction(self, direction, family: bool = True):
        if _IN_CALL and (call := CALL.get()) is not None:
            call.refuse_edit(self, "the sheen direction")
        mobs = self.get_family() if family else [self]
        for m in mobs:
            m.sheen_direction = np.array(direction, dtype=float)
            for name in ("fill_color", "stroke_color"):  # a list of colours given before lies along it
                if m._paints() and (listed := _gradients.listed(m.node, _gradients.part_of(name))) is not None:
                    m._set_paint(name, [s.color for s in listed.stops])
        return self

    def get_sheen_direction(self) -> np.ndarray:
        return np.array(self.sheen_direction)

    def get_sheen_factor(self) -> float:
        return 0.0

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
        return any(plain_reads.for_decision(self.get_fill_opacities()))

    def _has_stroke(self) -> bool:
        return (bool(plain_reads.for_decision(self.get_stroke_width())) and
                any(plain_reads.for_decision(self.get_stroke_opacities())))

    def get_color(self) -> Color:
        if float(plain_reads.for_decision(self.get_fill_opacity())) == 0:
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

    def recolor(self, colors, near: float = 0.0):
        """Other colours for those its members have: `boy.recolor({"#d8573c": "coat", "#2b1d2f": "ink"})` lets a drawing that came with
        plain ones follow the theme (`P.Theme`). Fills, lines and the colours of gradients change; what has none of these stays.

        `near` takes the shades of each colour with it, those up to so far from it (.1 is a shade, in OKLab): each stays as much lighter,
        darker or warmer than the new colour as it was than the old one, and goes with the nearest of `colors`."""
        keys = [(_color(k), _paint_color(v)) for k, v in dict(colors).items()]
        for _, to in keys:
            if isinstance(to, Paint):
                raise TypeError(f"recolor gives one colour for another, not {to!r}: `set_fill` paints a part with it")
        places = np.array([_mixing(k, "oklab") for k, _ in keys])

        def other(c):
            if isinstance(c, LiveColor) or any(map(is_expr, c)):
                return None
            for k, to in keys:
                if max(abs(a - b) for a, b in zip(c, k)) < .5 / 255:
                    return to
            away = np.linalg.norm(places - _mixing(c, "oklab"), axis=1)
            if not len(away) or away[at := int(np.argmin(away))] > near:
                return None
            k, to = keys[at]
            of = [(a + .1) / (b + .1) for a, b in zip(c, k)]  # a shade is so much more or less light
            return _computed(X.minimum(X.maximum((t + .1) * r - .1, 0.0), 1.0) if is_expr(t) else min(max((t + .1) * r - .1, 0.0), 1.0) for t, r in zip(to, of))

        for m in self.get_family():
            if not m._paints():
                continue
            for part in ("fill_color", "stroke_color"):
                now = m._get_paint(part)
                if isinstance(now, Gradient):
                    stops = [st if (to := other(st.color)) is None else st._replace(color=to) for st in now.stops]
                    to = with_stops(now, stops) if any(a is not b for a, b in zip(stops, now.stops)) else None
                else:
                    to = None if isinstance(now, Paint) else other(now)
                if to is not None:
                    m._set_paint(part, to)
        return self

    def match_color(self, mobject):
        return self.set_color(mobject.get_color())


__all__ = ["STROKE_WIDTH_UNIT", "STYLE_KEYWORDS", "STROKE_FORMS", "apply_style", "StyleMixin"]


# The play form's script state answers the paint reads after a play (`plain_reads.SCRIPT_READS`).
plain_reads.install(StyleMixin)
at_line.install(StyleMixin)


def _guard_family(handle, family: bool = True) -> None:
    """Refuses an edit of a handle the timeline has taken before it changes anything: of
    its whole family when the edit reaches the family, else of the handle alone. In a baked
    call the primitive the edit reaches decides (`stepping.CALL`): it journals or refuses."""
    if _IN_CALL and CALL.get() is not None:
        return
    if family:
        _handle.guard_family(handle)
    else:
        _handle._guard_edit(handle)
