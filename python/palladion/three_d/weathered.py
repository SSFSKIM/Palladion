"""`P.Weathered`: a solid that has been used, stood in the rain or lain in the ground. What wears is read from its form: where it stands out,
where it lies in, how open it is. These go with the mesh as the colours of its points, and one shader makes the look of them
(shader/weathered.slang)."""

from __future__ import annotations

from pathlib import Path

import numpy as np

from palladion.shader import ShaderMaterial

from . import forms
from .forms import Form
from .mesh import Mesh
from .modelled import _Modelled

_SHADER = Path(__file__).parents[1] / "shader" / "weathered.slang"
_DENSE = 20_000  # triangles from which on a mesh is taken as it is

_PLAIN = dict(patchy=.3, metal=0.0, rough=.5, underMetal=0.0, underRough=.6, growthRough=.95, growth_color="#7a4a2a", relief=0.0, thick=0.0, scratched=0.0,
              polished=0.0, fibre=0.0, years=0.0,
              grime="#241d16", dust_color="#a89a86", rim="#5a3a24", wear=.5, dirt=.4, dust=.25, growth=0.0)
# What each thing is made of; relief and thickness are shares of the size of its patches.
KINDS = {
    "painted metal": dict(color="#3f6f63", tint="#58806f", under="#8c8f92", underMetal=1.0, underRough=.38, rim="#6b3a1f", growth_color="#7b4322", growth=.18,
                          rough=.42, relief=.0011, thick=.0016, scratched=.5),
    "painted wood": dict(color="#5d8791", tint="#7ea2a6", under="#8f6f4c", underRough=.8, rim="#cfc6b2", rough=.55, relief=.0022, thick=.0024),
    "steel": dict(color="#8b9094", tint="#74797e", metal=1.0, rough=.36, under="#c3c7ca", underMetal=1.0, underRough=.22, rim="#9a9ea1", growth_color="#8a4f2a",
                  growth=.12, relief=.0008, scratched=1.0),
    "rusty iron": dict(color="#5b4438", tint="#8a4a26", patchy=.9, rough=.85, under="#77787a", underMetal=.9, underRough=.45, rim="#3a2a22", growth_color="#a55a2b",
                       growth=.5, relief=.0050, wear=.3),
    "bronze": dict(color="#6d4a2a", tint="#4c3722", metal=.95, rough=.42, under="#c08a4a", underMetal=1.0, underRough=.24, rim="#7d5a34", growth_color="#5a8474",
                   growth=.36, relief=.0014, dirt=.35, dust=.1),
    "copper": dict(color="#9a5a3c", tint="#7a4630", metal=.95, rough=.38, under="#d98d66", underMetal=1.0, underRough=.2, rim="#8a5038", growth_color="#5f9484",
                   growth=.55, relief=.0012, dirt=.3, dust=.1),
    "stone": dict(color="#8f887b", tint="#a59a86", patchy=.7, rough=.9, under="#a39b8b", underRough=.92, rim="#958d7e", growth_color="#767a55", growth=.2, relief=.0060,
                  dirt=.5, wear=.35),
    "concrete": dict(color="#9a9791", tint="#86847f", patchy=.6, rough=.86, under="#b2aea6", underRough=.9, rim="#a19d95", relief=.0035, dirt=.55, wear=.25),
    "terracotta": dict(color="#b0623e", tint="#c47a55", patchy=.6, rough=.8, under="#d08d68", underRough=.88, rim="#bd7550", growth_color="#d9cbb8", growth=.22,
                       relief=.0030, dirt=.35, wear=.35),
    "plaster": dict(color="#d8cfbd", tint="#c7b99e", patchy=.5, rough=.9, under="#a38a6c", underRough=.92, rim="#e2dbcd", relief=.0030, thick=.0050, wear=.3, dirt=.4),
    "wood": dict(color="#7a5230", tint="#6a4426", patchy=.5, rough=.46, under="#4b2f1b", underRough=.24, polished=1.0, fibre=.0011, years=.0045, relief=.0003,
                 wear=.45, dirt=.3, dust=.15),
    "rough wood": dict(color="#8b7a64", tint="#6d655b", patchy=.8, rough=.85, under="#a98457", underRough=.8, rim="#7c6a53", fibre=.0024, years=.0060,
                       relief=.0030, wear=.4, dirt=.45),
    "leather": dict(color="#6b3f26", tint="#54301c", patchy=.5, rough=.5, under="#a8734a", underRough=.55, rim="#83512f", relief=.0050, scratched=.3, wear=.45, dirt=.3,
                    dust=.05),
    "plastic": dict(color="#c9b98f", tint="#d2bd83", patchy=.3, rough=.38, under="#ddd2b6", underRough=.6, rim="#d2c49f", relief=.0004, scratched=.8, wear=.3, dirt=.3),
}


def masks(form: Form, places: np.ndarray, normals: np.ndarray, size: float) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """Of each point of a skin, 0 to 1: how far it stands out as an edge, how far it lies in a hollow, and how open it is. By how far the skin
    is from places just inside of it and just outside, at several distances: on a flat one they are as far as they were put."""
    n = len(places)
    edge, hollow, open_, all_ = np.zeros(n), np.zeros(n), np.zeros(n), 0.0
    for far, much in ((.010, 1.0), (.026, .85), (.055, .6)):
        h = far * size
        away, out = form.at(places - h * normals)
        thin = (out * normals).sum(1) < -.2  # a thin sheet: what is near there is its other side
        edge = np.maximum(edge, much * np.where(thin, 0, np.clip((1 + away / h) / .42, 0, 1)))
        away, _ = form.at(places + h * normals, False)
        hollow = np.maximum(hollow, much * np.clip((1 - away / h) / .45, 0, 1))
    for k, far in enumerate((.02, .05, .11, .22)):
        h, share = far * size, .75 ** k
        open_ += share * np.clip(form.at(places + h * normals, False)[0] / h, 0, 1)
        all_ += share
    return edge, hollow, np.clip((open_ / all_ - .25) / .72, 0, 1)


class Weathered(_Modelled):
    """`P.Weathered(solid, "painted metal", color="#3b6f5c")`: a solid that shows its use. Its edges are rubbed bare, dirt lies in its
    hollows and runs down from them, dust on what faces up, and nothing on it has one colour or one gloss.

    What it is made of: "painted metal", "painted wood", "steel", "rusty iron", "bronze", "copper", "stone", "concrete", "terracotta", "plaster",
    "wood" (planed and waxed: hands make its edges darker and smoother), "rough wood" (sawn, left outside), "leather" or "plastic". `color` is its own, else one that such a thing has: what colour the solid had is not asked. `wear`, `dirt`, `dust` and `growth` (rust, patina,
    lichen) say how much, from 0, none, to 1; unsaid, as is usual for the kind. `size` is how large the largest patches are, in metres, and
    `seed` lays them otherwise. `under="#b5794a"` and the other colours of the look, `tint`, `rim`, `grime`, `dust_color`, `growth_color`, replace the kind's. It ages
    as the film goes: `crate.animate.set(wear=.9, dirt=.8)`; the rest of its look are fields of its `material`, `crate.material.animate.set(rim="#8a3b1c")`.

    Give edges that wear a `bevel=` or `P.Rounded`: none of them is as sharp as a computer's. A form with a relief, `P.Relief(...)`, keeps it."""

    def __init__(self, solid, kind: str = "painted metal", *, color=None, wear: float | None = None, dirt: float | None = None, dust: float | None = None,
                 growth: float | None = None, size: float | None = None, seed: int = 0, finest: float | None = None, under=None, tint=None, rim=None, grime=None,
                 dust_color=None, growth_color=None, roughness: float | None = None, grain=None, **look):
        if kind not in KINDS:
            raise ValueError(f"P.Weathered({kind!r}): one of {', '.join(map(repr, KINDS))}")
        skin = None
        found = forms.bodies_of(solid, "P.Weathered(...)") if hasattr(solid, "get_family") else []
        if len(found) == 1 and found[0][0].node.mesh is not None and len(found[0][0].node.mesh[1]) // 3 >= _DENSE and finest is None:
            points, normals, faces = forms.drawn(*found[0][:3], "P.Weathered(...)")
            form = forms.of_triangles(points, normals, faces)
        else:
            form = forms.form_of(solid, "P.Weathered(...)")
            step = forms.step_of(form, finest, "P.Weathered", form.size / 260)
            skin = forms.meshed(form, step)
            points, faces, normals = skin.points, skin.triangles, skin.normals
            if not len(faces):
                forms.refuse("P.Weathered(...): the solid is lost in its mesh", f"a smaller finest= than {step:.2g}")
            forms.tell_lost(form, step, "P.Weathered(...)")
        wide = form.high - form.low
        s = float(np.prod(np.maximum(wide, .15 * wide.max())) ** (1 / 3))
        edge, hollow, open_ = masks(form, points, normals, min(s, 5 * float(wide.min())))  # of a board its edges, and not all of its front
        seen = np.stack([edge, hollow, open_], 1)
        if skin is not None:
            skin, seen = forms.thinned(skin, step, seen)
            points, faces, normals = skin.points, skin.triangles, skin.normals
        values = {**_PLAIN, **KINDS[kind]}
        own = values.pop("color")
        for name, v in dict(under=under, tint=tint, rim=rim, grime=grime, dust_color=dust_color, growth_color=growth_color, wear=wear, dirt=dirt, dust=dust,
                            growth=growth, rough=roughness).items():
            if v is not None:
                values[name] = v
        z = float(size or .35 * s)
        if color is not None and tint is None:  # the patches of another colour go along with it
            from palladion.theme.colors import color as rgb

            a, b, c = (np.array(rgb(v), float)[:3] for v in (color, own, KINDS[kind]["tint"]))
            values["tint"] = tuple(np.clip(a * np.clip((c + .05) / (b + .05), .5, 1.6), 0, 1))
            if under is None and values["polished"]:
                values["under"] = tuple(.6 * a)
        values["relief"] *= z
        values["thick"] *= z
        lean, pith, frame = np.ones(3), np.zeros(3), np.eye(3)
        if kind in ("wood", "rough wood", "painted wood") or grain is not None:
            way = np.eye(3)[int(np.argmax(wide))] if grain is None else forms.unit(np.asarray(grain, float))
            # The patterns are laid out along it, across it in the broad side, and out of that.
            thin = min((k for k in range(3) if abs(way[k]) < .8), key=lambda k: wide[k])
            out = forms.unit(np.eye(3)[thin] - way[thin] * way)
            frame, lean = np.stack([way, np.cross(out, way), out]), np.array([.3, 3.2, 3.2])
            # A board lies some way out from the middle of its trunk, below its broad side.
            chance = np.random.default_rng(int(seed)).uniform(-1, 1, 2)
            pith = frame @ ((form.low + form.high) / 2)
            pith[2] -= (.055 + .5 * wide[thin] + .03 * chance[0]) * (1 if seed % 2 else -1)
            pith[1] += .3 * float(np.abs(frame[1]) @ wide) * chance[1]
        material = ShaderMaterial(_SHADER, "Weathered", values=dict(values, size=z, grain=tuple(lean), pith=tuple(pith), way=tuple(frame[0]), side=tuple(frame[1]), draw=(int(seed) * 16) & 0xFFFF))
        Mesh.__init__(self, points, faces, normals=normals, closed=True, color=own if color is None else color, material=material,
                      vertex_colors=_shown(seen), **look)


def _much(name: str, what: str) -> property:
    def read(self):
        return self.material.value(name)

    def write(self, value) -> None:
        from palladion.mobject.handle import is_view

        (self._vs.view(self.material) if is_view(self) else self.material).set(**{name: value})

    return property(read, write, doc=what)


for _name, _what in dict(wear="How far its edges are rubbed bare, 0 to 1.", dirt="How much lies in its hollows, 0 to 1.", dust="How much lies on what faces up, 0 to 1.",
                         growth="How much rust, patina or lichen it has, 0 to 1.").items():
    setattr(Weathered, _name, _much(_name, _what))


def _shown(v: np.ndarray) -> np.ndarray:
    """A number from 0 to 1 as a colour is written, so that it arrives as it is."""
    return forms.encoded(v)
