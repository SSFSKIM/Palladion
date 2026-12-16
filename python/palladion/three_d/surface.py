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
default, `Surface.set_fill_by_checkerboard`; each entry read by `ManimColor`, the face at
`(u_index, v_index)` taking entry `(u_index + v_index) % n`, so only the first
`min(n, u_faces + v_faces - 1)` entries are drawn) and outlines each face (`stroke_color` LIGHT_GREY at `stroke_width` 0.5 by default, `Surface._setup_in_uv_space`;
a width drawn as `VMobject.get_stroke_width`'s `max(0, width)`). Either one, which would draw a
different frame here, is refused where it is written (MANIM_FORM_UNSUPPORTED), printing the
whole call that draws what Manim draws without it: both off and the fill it means. So Manim's
default `Surface(f)` is refused, naming `Surface(f, checkerboard_colors=False,
fill_color="#29ABCA", stroke_width=0)` (BLUE_D). A checkerboard whose colours are all one
colour, or whose drawn entries are, is that colour, as in Manim. `fill_opacity` is the node's opacity. A gradient that gives a
Manim `Surface`'s faces different colours (`set_color_by_gradient`, its faces' colours in
Manim) is refused by the style setters.

**Both sides.** Manim's Cairo camera fills a face whatever its winding, so `Surface` is
drawn double-sided; `ParametricSurface` keeps the node's default (one side, the side
`d/du x d/dv` points to), which a solid with outward normals draws at the cost of one.

**Straight edges.** Each face here is flat between its grid samples, as Manim's are with
`should_make_jagged=True`; by default Manim bends a face's edges along the function
(`VMobject.apply_function` with `pre_function_handle_to_anchor_scale_factor`), so the two
differ where a face is large against the surface's curvature, less as `resolution` rises
(the coverage row names it). `surface_piece_config` is unused by the release.

`ParametricSurface` (root I1's name) takes the same keywords with the defaults that draw what
it draws: `color` (BLUE), no checkerboard, no stroke, the node's opacity left as it is.
`Surface` takes Manim's signature and defaults: its faces take `fill_color` (BLUE_D), and with
`fill_color=None` the colour Manim's `VMobject.__init__` leaves, `color` (WHITE unless given),
each read as Manim's `ManimColor.parse` reads it (an array of integers in 0-255).
"""

from __future__ import annotations

from palladion.core import Surface as _SurfaceNode
from palladion.core.nodes import surface_counts
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.handle import Mobject
from palladion.mobject.style import draws_stroke
from palladion.theme.colors import BLUE, BLUE_D, BLUE_E, LIGHT_GREY, WHITE, ManimColor, srgb_to_linear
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
    """For display only: the colour's 8-bit hex."""
    return c.to_hex()


def _paint(name: str, fill, checkerboard, stroke_width, faces: tuple[int, int]):
    """The one colour the surface is drawn in (`fill`, or the one colour its checkerboard draws
    over `faces`, the counts along u and v), or MANIM_FORM_UNSUPPORTED at the author's line for a
    checkerboard that draws distinct colours or a stroke that draws: what Manim draws and a
    surface here does not, printing the whole call that draws without them."""
    given = checkerboard.value if isinstance(checkerboard, _Default) else checkerboard
    width = stroke_width.value if isinstance(stroke_width, _Default) else stroke_width
    reasons = []
    drawn = fill
    if given is not False and given is not None:
        colours = [ManimColor(c) for c in given]  # Manim's reading of each entry (`Surface.__init__`)
        # the face (i, j) takes entry (i + j) % n (`set_fill_by_checkerboard`): i + j runs over
        # 0 .. nu + nv - 2, so the entries past nu + nv - 1 are never drawn
        reached = colours[:faces[0] + faces[1] - 1]
        distinct = len({tuple(c) for c in reached})
        if distinct > 1:
            shown = (checkerboard if isinstance(checkerboard, _Default)
                     else "[" + ", ".join(f'"{_hex(c)}"' for c in colours) + "]")
            reasons.append(f"checkerboard_colors={shown!s} fills its faces in turn with {distinct} colours "
                           "(Manim's checkerboard), and a surface here is drawn in one colour")
            drawn = reached[0]  # the first face's: the fill the refusal names
        elif reached:
            drawn = reached[0]  # Manim fills every face with it, over fill_color
    if draws_stroke(width):
        reasons.append(f"stroke_width={stroke_width!r} outlines each of its faces (Manim's mesh lines), which is not "
                       "drawn here")
    if reasons:
        file, line = call_site()
        whole = f'{name}(f, checkerboard_colors=False, fill_color="{_hex(drawn)}", stroke_width=0)'
        raise DiagnosticError("MANIM_FORM_UNSUPPORTED", f"{name}(...): {'; '.join(reasons)}. Write it as `{whole}` "
                              "(f its function; its arguments other than these three as they are), which draws its "
                              "faces in that one colour without outlines.", file, line)
    return drawn


class ParametricSurface(Mobject):
    _TYPE = "ParametricSurface"
    _DOUBLE_SIDED = False  # the node's default: one side, the side d/du x d/dv points to

    def __init__(self, fn, *, u_range=(0, 1), v_range=(0, 1), resolution=32, color=BLUE, fill_color=None,
                 fill_opacity=None, checkerboard_colors=False, stroke_color=None, stroke_width=0,
                 metalness: float = 0.0, roughness: float = 0.5, key: str | None = None):
        name = type(self).__name__
        nu, nv = surface_counts(resolution, 1, "resolution", written=f"{name}(..., resolution={resolution!r})")
        drawn = _paint(name, _color(color if fill_color is None else fill_color), checkerboard_colors, stroke_width,
                       (nu, nv))
        self.u_range, self.v_range, self.resolution = u_range, v_range, resolution
        self._manim_faces = nu * nv  # Manim's members: a gradient across them is refused (style.py)
        node = _SurfaceNode(fn, u_range=u_range, v_range=v_range, samples=(nu + 1, nv + 1), key=key,
                            type_name=self._TYPE, double_sided=self._DOUBLE_SIDED)
        node.base_color = srgb_to_linear(drawn)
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
    _DOUBLE_SIDED = True  # Manim's Cairo camera fills a face whatever its winding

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
        # Manim's VMobject.__init__: the fill is fill_color where given, else the colour the
        # mobject has (`color`, WHITE by default); Mobject's and VMobject's `ManimColor.parse`
        # read each, so an array of integers is in 0-255, as there
        color = WHITE if color is None else ManimColor(color)
        fill_color = None if fill_color is None else ManimColor(fill_color)
        super().__init__(func, u_range=u_range, v_range=v_range, resolution=resolution,
                         color=color, fill_color=fill_color, fill_opacity=fill_opacity,
                         checkerboard_colors=checkerboard_colors, stroke_color=stroke_color,
                         stroke_width=stroke_width, metalness=metalness, roughness=roughness, key=key)
        if z_index:
            self.z_index = z_index

    def func(self, u, v):
        """Manim's `Surface.func`: the function's point at `(u, v)`."""
        return self._func(u, v)


__all__ = ["ParametricSurface", "Surface"]
