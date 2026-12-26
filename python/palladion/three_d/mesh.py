"""`Mesh`: a lit triangle mesh of its own points, as an imported model is (C5)."""

from __future__ import annotations

import numpy as np

from palladion.core import Surface, meshes
from palladion.scale import ColorScale
from palladion.theme.colors import BLUE, WHITE
from palladion.theme.colors import color as _color

from .coloring import SurfaceHandle, _refuse, say_closed, surface_look
from .materials import refuse_beside


def _linear(colors) -> np.ndarray:
    """Colours as names, or an array of sRGB-encoded numbers, as rows of linear ones; a fourth number is an opacity."""
    rows = colors.astype(float) if isinstance(colors, np.ndarray) and colors.ndim == 2 else np.array([_color(c) for c in colors], float)
    c = rows[:, :3]
    return np.concatenate([np.where(c <= 0.04045, c / 12.92, ((np.maximum(c, 0) + 0.055) / 1.055) ** 2.4), rows[:, 3:]], axis=1)


class Mesh(SurfaceHandle):
    """`vertices` (n x 3, in metres) and `faces` (m x 3 vertex numbers, counter-clockwise as seen
    from the front). `normals` is "flat", a facet a triangle, unless given: "smooth", which shades an
    edge as round up to a `crease` of 30 degrees or the one stated, in radians (`crease=45*P.DEGREES`),
    or one normal a vertex, as an imported model has them.
    `uvs` (n x 2, v upwards) says where on an image each vertex lies: `color`, `roughness`, `metalness` and `specular` may each be an
    `ImagePaint`, and `normal` and `occlusion` are.
    `emission` is light of its own, a colour or an image, times `emission_strength`; `unlit=True` shows its colour as written.
    `opacity` below 1 lets light through; a closed mesh then shows its far side with `double_sided=True`.
    `color_by="height"` (or "x", "y") with `palette` and `color_range` colours it by value, as `ParametricSurface`, and
    `color_by=numbers`, one for each vertex, by those: a temperature, a pressure, a probability. Where some are missing, nan
    or None, the triangles about them have the `missing=` colour of the `ColorScale` that is its palette.
    `vertex_colors` gives each vertex a colour of its own, a name or red, green and blue from 0 to 1, or all of them as an
    array of n x 3; what lies between the vertices is mixed. `color` tints them.
    Where it is cut open (`cut_by`) a face in the colour `inside` closes it if it bounds a body, which its triangles say: along every
    edge two run opposite ways, and they face outwards. `closed=` says otherwise.
    `coat`, `coat_roughness`, `coat_normal`, `anisotropy`, `anisotropy_turn`, `sheen` and `sheen_roughness`, a varnish over it, a gloss
    drawn out one way and the soft rim of cloth, are the properties of these names (`SurfaceHandle`).
    `material` is a `ShaderMaterial`, which gives all of its look; it reads `vertex_colors`, and `values`, a number of yours
    for each vertex, where its type asks for them."""

    def __init__(self, vertices, faces, *, normals=None, crease: float | None = None, color=None, color_by=None, palette=None,
                 color_range=None, vertex_colors=None, values=None, uvs=None, opacity=None, metalness=0.0, roughness=0.5, specular=1.0, normal=None, occlusion=None, emission=None,
                 emission_strength=1, unlit: bool = False, double_sided: bool = False,
                 casts_shadows: bool = True, lights_others: float = 1, material=None, closed: bool | None = None, inside=None, key: str | None = None, **over):
        if material is not None and vertex_colors is not None:
            refuse_beside(type(self).__name__, "vertex_colors", material)
        if values is not None and material is None:
            raise TypeError(f"{type(self).__name__}(values=...): numbers for a material to read, and there is none; "
                            "color_by=numbers colours a mesh by them")
        own = values if material is not None else None if color_by is None or isinstance(color_by, str) or callable(color_by) else color_by
        holes = own is not None and material is None and self._with_holes(own, palette)
        node = Surface(values=np.asarray(own, float) if holes else own, holes=holes, colors=None if vertex_colors is None else _linear(vertex_colors), positions=vertices, indices=faces, normals=normals, crease=crease, double_sided=double_sided,
                       casts_shadows=casts_shadows, lights_others=lights_others, key=key, type_name="Mesh", uvs=uvs)
        surface_look(node, type(self).__name__, material=material, color=color, default=BLUE if vertex_colors is None else WHITE, color_by=color_by, palette=palette,
                     color_range=color_range, metalness=metalness, roughness=roughness, specular=specular, normal=normal, occlusion=occlusion,
                     emission=emission, emission_strength=emission_strength, unlit=unlit, **over)
        if opacity is not None:
            node.opacity = opacity
        node.closed = meshes.BoundsBody(node.mesh)
        if closed is not None:
            say_closed(node, type(self).__name__, closed)
        super().__init__(node)
        if inside is not None:
            self.inside = inside

    @classmethod
    def _with_holes(cls, numbers, palette) -> bool:
        """Whether some vertices have no number, which only a scale with a colour for that can show."""
        try:
            lost = np.flatnonzero(np.isnan(np.asarray(numbers, float)))
        except (TypeError, ValueError):  # `Surface` says what it takes
            return False
        if len(lost) and not (isinstance(palette, ColorScale) and palette.missing is not None):
            _refuse(f"{cls.__name__}(color_by=...): vertex {lost[0]} has no number (nan)" + (f", nor have {len(lost) - 1} others" if len(lost) > 1 else "") +
                    ": say what colour a hole in the data has, `palette=P.ColorScale(\"viridis\", (0, 40), missing=P.GRAY)`, or leave its triangles out")
        return bool(len(lost))
