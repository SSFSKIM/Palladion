"""`ParametricSurface`: a lit surface traced from `fn(u, v) -> (x, y, z)` (C3 AD12; V7, C5).

Its colour says its height unless the author gives it one colour or another value to
be coloured by. An author's colour is sRGB, decoded to linear reflectance for the
scene-referred material (root I4).

`resolution` is Manim's (`Surface._get_u_values_and_v_values`, manim/mobject/three_d/
three_dimensions.py of Manim CE 0.20.1): a count of faces along u and along v, a whole
number or a pair, 32 by default, sampled at `faces + 1` points each way
(`np.linspace(*u_range, u_res + 1)`). The core node counts those samples. A count below
one face, or one that is not a whole number, is refused here (SURFACE_RESOLUTION_INVALID).
`resolution="auto"` leaves the triangles to each picture, and `"fast"` does with wider ones.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

from palladion.core import Surface, nodes
from palladion.core.lighting import curve_lengths
from palladion.core.nodes import surface_counts
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.theme.colors import color as _color

from .coloring import SurfaceHandle, refuse_checkerboard, refuse_lines, say_closed, surface_look
from .materials import refuse_beside


_CELLS = (1, 2, 3, 4, 5, 6, 8, 10, 12, 15, 16, 18, 20, 24, 30, 36, 40, 45, 48, 60)  # what a turn or a unit is divided by


@dataclass(frozen=True)
class SurfaceLines:
    """The thin lines of a `ParametricSurface`, `lines=P.SurfaceLines((10, 36), color=P.GREY_B)`: how many cells they divide it
    into along u and along v, or None for as many as fit its shape; their colour; and their width, a stroke's, the same
    everywhere in the picture."""

    cells: int | tuple[int, int] | None = None
    color: object = (0.945, 0.982, 1.0)
    stroke_width: float = 1.4
    stroke_opacity: float = 0.55


def _lines(node, what: str, lines, by_value: bool) -> nodes.SurfaceLines | None:
    """`lines=` of a surface as its node holds them. None: thin light ones where it is `by_value`, whose cells are about as
    long as wide and a twentieth of the surface's size, as it stands when the scene starts."""
    if isinstance(lines, nodes.SurfaceLines):
        return lines
    look = lines if isinstance(lines, SurfaceLines) else SurfaceLines()
    if look is lines:
        lines = True if look.cells is None else look.cells
    if lines is False or lines is None and not by_value:
        return None
    if lines is None or lines is True:
        try:
            along_u, along_v, size = curve_lengths(node)
            cells = [min(_CELLS, key=lambda c: abs(math.log(c * size / (20 * at)))) for at in (along_u, along_v)]
        except (ValueError, ZeroDivisionError, OverflowError):  # of no size, or one that nobody can tell
            cells = [10, 10]
    else:
        cells = [lines, lines] if isinstance(lines, int) else lines
        if not (isinstance(cells, (tuple, list)) and len(cells) == 2 and all(isinstance(c, int) and c >= 0 for c in cells) and any(cells)):
            refuse_lines(f"{what}(lines={lines!r}): how many cells they divide the surface into, as a pair of whole numbers along u "
                         "and along v (0: no lines across that way), True for a number that fits its shape, False for none")
    return nodes.SurfaceLines(*(c + 1 if c else 0 for c in cells), color=tuple(map(float, _color(look.color))), opacity=float(look.stroke_opacity),
                              width=float(look.stroke_width) * STROKE_WIDTH_UNIT)


class ParametricSurface(SurfaceHandle):
    """`fn(u, v)` over a grid, coloured by its height.

    `resolution=` is how many faces the grid has along u and along v, 32 each unless stated. `resolution="auto"` leaves that to
    the picture: each frame has triangles where it shows the surface, as small as its waves and bends need from there, so it is
    smooth near by, far off and as the camera closes in. `resolution="fast"` is the same with triangles up to twice as wide:
    a rough surface that fills the picture, as a sea does, is drawn in about two thirds of the time and is a little rougher
    along its crests, off by 1.0 of 255 on average in place of .6 at 2160 lines; a smooth one is nearly the same both ways.
    Previews are drawn so anyway. State a number for a surface that is meant to show its faces.

    `color=` gives it one colour, or an `ImagePaint` over its domain, as `roughness=`, `metalness=`, `specular=`, `normal=` and
    `occlusion=` take one. `color_by=` names the number a point is coloured by: "height" (its
    own z), "x" or "y", before the surface is moved, turned or stretched; or it is a function of u and v, which gives that number.
    `palette=` is a name of `palladion.theme.palettes.PALETTES`, a list of colours spread evenly, or a
    list of (colour, value) pairs. `color_range=(low, high)` is what its ends mean; not given, the build
    takes the range that all but 3% of the surface lies below, and above, over the whole scene, so that colours stay
    put while the surface moves. State it where colours are to be read as numbers: a longer scene can have another range.
    `lines=` are thin lines of constant u and of constant v on it: (10, 36) divides it into 10 cells along u and 36 along v,
    True into as many as fit its shape, and a `P.SurfaceLines` says their colour and width too. A surface coloured by value has them, one of a stated colour has none, and `lines=False` takes them away.
    `closed=True` says that it bounds a body, as a ball or a tube with both ends shut does, its u to the left of its v seen
    from outside: where it is cut open (`cut_by`) a face in the colour `inside` closes it. Else it is a sheet, whose back shows there.
    `emission=` is light of its own, a colour or an image, times `emission_strength=`; `unlit=True` shows its colours as written,
    with no light on them.
    `coat=`, `coat_roughness=`, `coat_normal=`, `anisotropy=`, `anisotropy_turn=`, `sheen=` and `sheen_roughness=`, a varnish over it,
    a gloss drawn out one way and the soft rim of cloth, are the properties of these names (`SurfaceHandle`).
    `material=` is a `ShaderMaterial`, which gives all of its look.
    Light and reflections follow the formula itself, finer than its triangles. One that is very long, as a sum of more than
    about 190 waves is, takes them from its triangles' corners: a finer `resolution=` makes up for it, which
    for so long a formula shows more than "auto" does.
    Both sides are drawn unless `double_sided=False`. `casts_shadows=False`: it keeps no light out."""

    def __init__(self, fn, *, u_range=(0, 1), v_range=(0, 1), resolution=32, color=None, color_by=None, palette=None,
                 color_range=None, lines=None, metalness=0.0, roughness=0.5, specular=1.0, normal=None, occlusion=None, emission=None,
                 emission_strength=1, unlit: bool = False, double_sided: bool = True, casts_shadows: bool = True, lights_others: float = 1, material=None,
                 closed: bool = False, inside=None, key: str | None = None, checkerboard_colors=None, **over):
        if checkerboard_colors:
            refuse_checkerboard(f"{type(self).__name__}(checkerboard_colors=...)")
        if material is not None and lines:
            refuse_beside(type(self).__name__, "lines", material)
        samples = resolution
        if not (isinstance(resolution, str) and resolution in ("auto", "fast")):
            nu, nv = surface_counts(resolution, 1, "resolution",
                                    written=f"{type(self).__name__}(..., resolution={resolution!r})")
            samples = nu + 1, nv + 1
        node = Surface(fn, u_range=u_range, v_range=v_range, samples=samples, double_sided=double_sided,
                       casts_shadows=casts_shadows, lights_others=lights_others, key=key, type_name="ParametricSurface")
        surface_look(node, type(self).__name__, material=material, color=color, default="height", color_by=color_by,
                     palette=palette, color_range=color_range, metalness=metalness, roughness=roughness, specular=specular, normal=normal,
                     occlusion=occlusion, emission=emission, emission_strength=emission_strength, unlit=unlit, **over)
        if material is None:
            node.lines = _lines(node, type(self).__name__, lines, node.color_by is not None)
        say_closed(node, type(self).__name__, closed)
        super().__init__(node)
        if inside is not None:
            self.inside = inside
