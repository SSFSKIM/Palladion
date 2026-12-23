"""`Mesh`: a lit triangle mesh of its own points, as an imported model is (C5)."""

from __future__ import annotations

from palladion.core import Surface
from palladion.mobject.handle import Mobject
from palladion.theme.colors import BLUE, srgb_to_linear
from palladion.theme.colors import color as _color


class Mesh(Mobject):
    """`vertices` (n x 3, in metres) and `faces` (m x 3 vertex numbers, counter-clockwise as seen
    from the front). `normals` (one a vertex) or `smooth` (True, or the sharpest crease in radians
    to shade as round) as the core `Surface` takes them; neither draws it flat, a facet a triangle."""

    def __init__(self, vertices, faces, *, normals=None, smooth=None, color=BLUE, metalness: float = 0.0,
                 roughness: float = 0.5, double_sided: bool = False, key: str | None = None):
        node = Surface(positions=vertices, indices=faces, normals=normals, smooth=smooth, double_sided=double_sided,
                       key=key, type_name="Mesh")
        node.base_color = srgb_to_linear(_color(color))
        node.metalness = metalness
        node.roughness = roughness
        super().__init__(node)
