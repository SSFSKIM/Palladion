"""`ParametricSurface`: a lit surface traced from `fn(u, v) -> (x, y, z)` (C3 AD12; V7, C5).

Its colour is Manim's sRGB constant, decoded to linear reflectance for the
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
from palladion.mobject.handle import Mobject
from palladion.theme.colors import BLUE, srgb_to_linear
from palladion.theme.colors import color as _color


class ParametricSurface(Mobject):
    def __init__(self, fn, *, u_range=(0, 1), v_range=(0, 1), resolution=32, color=BLUE,
                 metalness: float = 0.0, roughness: float = 0.5, key: str | None = None):
        nu, nv = surface_counts(resolution, 1, "resolution",
                                written=f"{type(self).__name__}(..., resolution={resolution!r})")
        node = Surface(fn, u_range=u_range, v_range=v_range, samples=(nu + 1, nv + 1), key=key,
                       type_name="ParametricSurface")
        node.base_color = srgb_to_linear(_color(color))
        node.metalness = metalness
        node.roughness = roughness
        super().__init__(node)
