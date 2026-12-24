"""`ParametricSurface`: a lit surface traced from `fn(u, v) -> (x, y, z)` (C3 AD12; V7, C5).

Its colour says its height unless the author gives it one colour or another value to
be coloured by. An author's colour is sRGB, decoded to linear reflectance for the
scene-referred material (root I4).

`resolution` is Manim's (`Surface._get_u_values_and_v_values`, manim/mobject/three_d/
three_dimensions.py of Manim CE 0.20.1): a count of faces along u and along v, a whole
number or a pair, 32 by default, sampled at `faces + 1` points each way
(`np.linspace(*u_range, u_res + 1)`). The core node counts those samples. A count below
one face, or one that is not a whole number, is refused here (SURFACE_RESOLUTION_INVALID).
"""

from __future__ import annotations

from palladion.core import Surface
from palladion.core.nodes import surface_counts

from .coloring import SurfaceHandle, surface_look


class ParametricSurface(SurfaceHandle):
    """`fn(u, v)` over a grid, coloured by its height.

    `color=` gives it one colour, or an `ImagePaint` over its domain, as `roughness=`, `metalness=`, `normal=` and
    `occlusion=` take one. `color_by=` names the number a point is coloured by: "height" (its
    own z), "x" or "y", before the surface is moved, turned or stretched.
    `palette=` is a name of `palladion.theme.palettes.PALETTES`, a list of colours spread evenly, or a
    list of (colour, value) pairs. `color_range=(low, high)` is what its ends mean; not given, the build
    takes the range that all but 3% of the surface lies below, and above, over the whole scene, so that colours stay
    put while the surface moves. State it where colours are to be read as numbers: a longer scene can have another range.
    `material=` is a `ShaderMaterial`, which gives all of its look.
    Both sides are drawn unless `double_sided=False`. `casts_shadows=False`: it throws no shadow."""

    def __init__(self, fn, *, u_range=(0, 1), v_range=(0, 1), resolution=32, color=None, color_by=None, palette=None,
                 color_range=None, metalness=0.0, roughness=0.5, normal=None, occlusion=None, double_sided: bool = True,
                 casts_shadows: bool = True, material=None, key: str | None = None):
        nu, nv = surface_counts(resolution, 1, "resolution",
                                written=f"{type(self).__name__}(..., resolution={resolution!r})")
        node = Surface(fn, u_range=u_range, v_range=v_range, samples=(nu + 1, nv + 1), double_sided=double_sided,
                       casts_shadows=casts_shadows, key=key, type_name="ParametricSurface")
        surface_look(node, type(self).__name__, material=material, color=color, default="height", color_by=color_by,
                     palette=palette, color_range=color_range, metalness=metalness, roughness=roughness, normal=normal,
                     occlusion=occlusion)
        super().__init__(node)
