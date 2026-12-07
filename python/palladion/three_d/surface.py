"""`ParametricSurface`: a lit surface traced from `fn(u, v) -> (x, y, z)` (C3 AD12; V7, C5).

Its colour is Manim's sRGB constant, decoded to linear reflectance for the
scene-referred material (root I4).
"""

from __future__ import annotations

from palladion.core import Surface
from palladion.mobject.handle import Mobject
from palladion.theme.colors import BLUE, srgb_to_linear
from palladion.theme.colors import color as _color


class ParametricSurface(Mobject):
    def __init__(self, fn, *, u_range=(0, 1), v_range=(0, 1), resolution=(32, 32), color=BLUE,
                 metalness: float = 0.0, roughness: float = 0.5, key: str | None = None):
        if isinstance(resolution, int):
            resolution = (resolution, resolution)
        node = Surface(fn, u_range=u_range, v_range=v_range, resolution=resolution, key=key,
                       type_name="ParametricSurface")
        node.base_color = srgb_to_linear(_color(color))
        node.metalness = metalness
        node.roughness = roughness
        super().__init__(node)
