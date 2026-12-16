"""`ParametricSurface` and Manim's `Surface`: a lit surface traced from `fn(u, v) -> (x, y, z)`
(C3 AD12; V7, C5).

Its colour is Manim's sRGB constant, decoded to linear reflectance for the
scene-referred material (root I4).

`resolution` is Manim's (`Surface._get_u_values_and_v_values`, manim/mobject/three_d/
three_dimensions.py of Manim CE 0.20.1): a count of faces along u and along v, a whole
number or a pair, 32 by default, sampled at `faces + 1` points each way
(`np.linspace(*u_range, u_res + 1)`). The core node counts those samples. A count below
one face, or one that is not a whole number, is refused here (SURFACE_RESOLUTION_INVALID).

**One colour, no outlines.** The surface node carries one base colour and draws no stroke.
Manim's `Surface` fills its faces in turn with `checkerboard_colors` (BLUE_D and BLUE_E by
default, `Surface.set_fill_by_checkerboard`) and outlines each face (`stroke_color`
LIGHT_GREY at `stroke_width` 0.5 by default, `Surface._setup_in_uv_space`). Either one, which
would draw a different frame here, is refused where it is written (MANIM_FORM_UNSUPPORTED),
naming the keywords that draw what Manim draws without it: `checkerboard_colors=False` (with
`fill_color` the first face's colour) and `stroke_width=0`. So Manim's default `Surface(f)`
is refused, and `Surface(f, checkerboard_colors=False, stroke_width=0)` draws its faces in
`fill_color`, BLUE_D. A checkerboard whose colours are all one colour is that colour, as in
Manim. `fill_opacity` is the node's opacity.

`ParametricSurface` (root I1's name) takes the same keywords with the defaults that draw what
it draws: `color` (BLUE), no checkerboard, no stroke, the node's opacity left as it is.
`Surface` takes Manim's signature and defaults; its `color` is not drawn, as Manim's faces take
`fill_color` (`VMobject.__init__` sets the fill from `fill_color` after `color`).
`should_make_jagged` and `pre_function_handle_to_anchor_scale_factor` shape Manim's faces'
Bezier edges, which the surface does not have, and `surface_piece_config` is unused by the
release: they are taken and change nothing.
"""

from __future__ import annotations

from palladion.core import Surface as _SurfaceNode
from palladion.core.nodes import surface_counts
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold, is_expr
from palladion.theme.colors import BLUE, BLUE_D, BLUE_E, LIGHT_GREY, srgb_to_linear
from palladion.theme.colors import color as _color


class _Default:
    """A keyword left at Manim's default, which the refusal names as such."""

    def __init__(self, value, shown: str):
        self.value, self.shown = value, shown

    def __repr__(self) -> str:
        return self.shown


_CHECKERBOARD = _Default([BLUE_D, BLUE_E], "Manim's default [BLUE_D, BLUE_E]")
_STROKE = _Default(0.5, "Manim's default 0.5")


def _hex(c) -> str:
    return _color(c).to_hex()


def _shown_colours(colours) -> str:
    return "[" + ", ".join(f'"{_hex(c)}"' for c in colours) + "]"


def _paint(name: str, base, fill_color, checkerboard, stroke_width):
    """The one colour the surface is drawn in, or MANIM_FORM_UNSUPPORTED at the author's line
    for a checkerboard of distinct colours or a stroke: what Manim draws and a surface here
    does not, with the keywords that draw it without."""
    given = checkerboard.value if isinstance(checkerboard, _Default) else checkerboard
    width = stroke_width.value if isinstance(stroke_width, _Default) else stroke_width
    reasons, fixes = [], []
    drawn = base
    if given is not False and given is not None:
        colours = list(given)
        if colours and len({_hex(c) for c in colours}) > 1:
            shown = checkerboard if isinstance(checkerboard, _Default) else _shown_colours(colours)
            reasons.append(f"checkerboard_colors={shown!s} fills its faces in turn with {len(colours)} colours "
                           "(Manim's checkerboard), and a surface here is drawn in one colour")
            fixes.append("checkerboard_colors=False")
            if fill_color is None or _hex(fill_color) != _hex(colours[0]):
                fixes.append(f'fill_color="{_hex(colours[0])}"')
        elif colours:
            drawn = colours[0]  # Manim fills every face with it, over fill_color
    width = fold(width)
    if is_expr(width) or width != 0:
        reasons.append(f"stroke_width={stroke_width!r} outlines each of its faces (Manim's mesh lines), which is not "
                       "drawn here")
        fixes.append("stroke_width=0")
    if reasons:
        file, line = call_site()
        add = ", ".join(fixes)
        raise DiagnosticError("MANIM_FORM_UNSUPPORTED", f"{name}(...): {'; '.join(reasons)}. Write `{add}` in the call, "
                              f"as in `{name}(f, {add})` with f its function, to draw its faces in one colour "
                              "without outlines.", file, line)
    return drawn


class ParametricSurface(Mobject):
    _TYPE = "ParametricSurface"

    def __init__(self, fn, *, u_range=(0, 1), v_range=(0, 1), resolution=32, color=BLUE, fill_color=None,
                 fill_opacity=None, checkerboard_colors=False, stroke_color=None, stroke_width=0,
                 metalness: float = 0.0, roughness: float = 0.5, key: str | None = None):
        name = type(self).__name__
        nu, nv = surface_counts(resolution, 1, "resolution", written=f"{name}(..., resolution={resolution!r})")
        drawn = _paint(name, color if fill_color is None else fill_color, fill_color, checkerboard_colors,
                       stroke_width)
        self.u_range, self.v_range, self.resolution = u_range, v_range, resolution
        node = _SurfaceNode(fn, u_range=u_range, v_range=v_range, samples=(nu + 1, nv + 1), key=key,
                            type_name=self._TYPE)
        node.base_color = srgb_to_linear(_color(drawn))
        node.metalness = metalness
        node.roughness = roughness
        super().__init__(node)
        if fill_opacity is not None:
            self.set_fill(opacity=fill_opacity)
        if stroke_color is not None:  # with no stroke drawn, kept as Manim keeps it
            self.set_stroke(color=stroke_color)


class Surface(ParametricSurface):
    """Manim's `Surface(func, u_range, v_range, resolution, ...)`, with its defaults: the
    module's docstring says what is drawn and what is refused."""

    _TYPE = "Surface"

    def __init__(self, func, u_range=(0, 1), v_range=(0, 1), resolution=32, surface_piece_config=None,
                 fill_color=BLUE_D, fill_opacity: float = 1.0, checkerboard_colors=_CHECKERBOARD,
                 stroke_color=LIGHT_GREY, stroke_width=_STROKE, should_make_jagged: bool = False,
                 pre_function_handle_to_anchor_scale_factor: float = 0.00001, *, color=None,
                 metalness: float = 0.0, roughness: float = 0.5, key: str | None = None, z_index: float = 0,
                 name: str | None = None):
        self._func = func
        self.surface_piece_config = dict(surface_piece_config or {})
        self.should_make_jagged = should_make_jagged
        self.pre_function_handle_to_anchor_scale_factor = pre_function_handle_to_anchor_scale_factor
        self.checkerboard_colors = (checkerboard_colors.value if isinstance(checkerboard_colors, _Default)
                                    else checkerboard_colors)
        super().__init__(func, u_range=u_range, v_range=v_range, resolution=resolution, color=BLUE_D,
                         fill_color=fill_color, fill_opacity=fill_opacity, checkerboard_colors=checkerboard_colors,
                         stroke_color=stroke_color, stroke_width=stroke_width, metalness=metalness,
                         roughness=roughness, key=key)
        if z_index:
            self.z_index = z_index

    def func(self, u, v):
        """Manim's `Surface.func`: the function's point at `(u, v)`."""
        return self._func(u, v)


__all__ = ["ParametricSurface", "Surface"]
