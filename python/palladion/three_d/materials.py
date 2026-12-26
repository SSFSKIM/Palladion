"""A `ShaderMaterial` or a `ShaderMatter` (`shader/effects.py`) as what a 3D surface is made of (C12 N6; package.fbs Surface.shader)."""

from __future__ import annotations

import numpy as np

from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.handle import is_view
from palladion.theme.colors import srgb_to_linear


def refuse_beside(what: str, name: str, material) -> None:
    """Refuses `name`, a part of its look that the surface `what` states beside `material`."""
    of = getattr(getattr(material, "node", material), "type_of", None)
    file, line = call_site()
    raise DiagnosticError("SURFACE_COLOR_INVALID", f"{what}: {name}= beside the material {of!r}, which gives all of its look", file, line,
                          fix="Have the shader do it, by a field of its Params or a texture that it reads, or leave the "
                              "material out (`surface.material = None`).")


# Whether a surface may wear a ShaderMatter, as carved out of it. It is told places and widths in metres of the body at rest, and until a
# surface says how it lies in that (package.fbs, Surface.at_rest) a Box of 4 by 2 by 1 would have its veins 4 times as long as high.
CARVED = False


def worn_material(node):
    """The `ShaderMaterial` that `node` is made of, or None."""
    return None if getattr(node, "shader", None) is None else node.shader.__dict__.get("_from")


def refuse_color(what: str, node) -> None:
    """Refuses a new colour of `node`, which wears a material, unless the material reads it."""
    of = worn_material(node)
    if of is None or not of._own:
        refuse_beside(what, "color", node.shader)


def wear_material(node, what: str, material, color=None) -> None:
    """Makes `node` of `material`, or of its own one colour again for None. What the light it throws back is coloured by is
    then the mean of the material's colours, or `color` where it has none or goes by the surface's own (None: as it was)."""
    from palladion.shader import ShaderMaterial, ShaderMatter

    if material is None:
        node.shader = None
        return
    if not isinstance(material, (ShaderMaterial, ShaderMatter)) or is_view(material):
        raise TypeError(f"{what}: a material is a P.ShaderMaterial, not {type(material).__name__}; or a P.ShaderMatter, what the surface was carved out of")
    if isinstance(material, ShaderMatter) and not CARVED:
        raise DiagnosticError("NOT_DRAWN_YET", f"{what}(material=...): a P.ShaderMatter is told its places in metres of the body, which a surface "
                              "does not say of itself yet. What a surface is made of on its outside is a P.ShaderMaterial", *call_site())
    from .emission import clear
    from .images import tidy

    node.color_by, node.color_scale, node.maps, node.cut, node.lines = None, None, (), 0.0, None
    tidy(node)
    clear(node)
    node.shader = material.node
    if not material._own and (given := material._bounces):
        node.base_color = tuple(float(v) for v in np.mean([srgb_to_linear(c) for c in given], axis=0))
    elif color is not None:
        node.base_color = color
