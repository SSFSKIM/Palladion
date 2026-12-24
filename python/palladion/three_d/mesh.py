"""`Mesh`: a lit triangle mesh of its own points, as an imported model is (C5)."""

from __future__ import annotations

from palladion.core import Surface
from palladion.theme.colors import BLUE

from .coloring import SurfaceHandle, surface_look


class Mesh(SurfaceHandle):
    """`vertices` (n x 3, in metres) and `faces` (m x 3 vertex numbers, counter-clockwise as seen
    from the front). `normals` is "flat", a facet a triangle, unless given: "smooth", which shades an
    edge as round up to a `crease` of 30 degrees or the one stated, in radians (`crease=45*P.DEGREES`),
    or one normal a vertex, as an imported model has them.
    `uvs` (n x 2, v upwards) says where on an image each vertex lies: `color`, `roughness` and `metalness` may each be an
    `ImagePaint`, and `normal` and `occlusion` are.
    `color_by="height"` (or "x", "y") with `palette` and `color_range` colours it by value, as `ParametricSurface`.
    `material` is a `ShaderMaterial`, which gives all of its look."""

    def __init__(self, vertices, faces, *, normals=None, crease: float | None = None, color=None, color_by=None, palette=None,
                 color_range=None, uvs=None, metalness=0.0, roughness=0.5, normal=None, occlusion=None, double_sided: bool = False,
                 casts_shadows: bool = True, material=None, key: str | None = None):
        node = Surface(positions=vertices, indices=faces, normals=normals, crease=crease, double_sided=double_sided,
                       casts_shadows=casts_shadows, key=key, type_name="Mesh", uvs=uvs)
        surface_look(node, type(self).__name__, material=material, color=color, default=BLUE, color_by=color_by, palette=palette,
                     color_range=color_range, metalness=metalness, roughness=roughness, normal=normal, occlusion=occlusion)
        super().__init__(node)
