"""`Mesh`: a lit triangle mesh of its own points, as an imported model is (C5)."""

from __future__ import annotations

from palladion.core import Surface
from palladion.mobject.handle import Mobject
from palladion.theme.colors import BLUE

from .coloring import surface_color


class Mesh(Mobject):
    """`vertices` (n x 3, in metres) and `faces` (m x 3 vertex numbers, counter-clockwise as seen
    from the front). `normals` (one a vertex) or `smooth` (True, or the sharpest crease in radians
    to shade as round) as the core `Surface` takes them; neither draws it flat, a facet a triangle.
    `color_by="height"` (or "x", "y") with `palette` and `color_range` colours it by value, as `ParametricSurface`."""

    def __init__(self, vertices, faces, *, normals=None, smooth=None, color=None, color_by=None, palette=None,
                 color_range=None, metalness: float = 0.0, roughness: float = 0.5, double_sided: bool = False, key: str | None = None):
        node = Surface(positions=vertices, indices=faces, normals=normals, smooth=smooth, double_sided=double_sided,
                       key=key, type_name="Mesh")
        surface_color(node, None, type(self).__name__, color=color, default=BLUE, color_by=color_by, palette=palette,
                      color_range=color_range)
        node.metalness = metalness
        node.roughness = roughness
        super().__init__(node)
