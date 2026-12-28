"""Solids made of other solids when the scene is built: joined, cut out of one another, rounded, and given a relief
(docs/doperpowers/specs/2026-12-28-modelling-by-script.md). `forms.py` works them out. What comes out is a closed `Mesh`, which keeps
its form, so that a cut through a joint of two balls is made in the balls and not in their triangles."""

from __future__ import annotations

import numpy as np

from palladion.core import Surface
from palladion.core.meshes import smoothed
from palladion.theme.colors import color as _color

from . import forms
from .coloring import SurfaceHandle
from .mesh import Mesh

_CREASE = .61  # 35 degrees: what a relief leaves as a sharp edge


def solids_in(*things) -> bool:
    """Whether any of the things is, or holds, a surface in space."""
    return any(isinstance(m, SurfaceHandle) for t in things if hasattr(t, "get_family") for m in t.get_family())


def _surfaces(thing) -> list:
    return [m for m in thing.get_family() if isinstance(m, SurfaceHandle) and isinstance(m.node, Surface)]


def _look(things: tuple, look: dict) -> dict:
    """What `look` leaves unsaid of its material, roughness and the like, as the first solid of `things` has it. Its colour goes with the form."""
    from .materials import worn_material
    from .terrain import Terrain
    from .weathered import Weathered

    every = [m for t in things for m in _surfaces(t)]
    m = every[0]
    if not {"material", "color", "color_by", "vertex_colors"} & look.keys():
        for one in every:
            if isinstance(one, (Weathered, Terrain)) and worn_material(one.node) is not None:
                forms.refuse(f"what is made of a {type(one).__name__} can't wear its look, which goes by the form that it was laid on",
                             "make the whole first and lay the look on that, or say a color=")
        if (worn := worn_material(m.node)) is not None:
            return {"material": worn, **look}
        if forms._hue(m) is None:
            forms.refuse(f"the colour of this {type(m).__name__} is a picture's, a scale's or a value's, which doesn't go over to what is made of it",
                         "say a color= or a material= for the whole")
    out = dict(look)
    if look.get("material") is None:
        for name in ("roughness", "metalness", "specular"):
            if name not in look and isinstance(v := getattr(m, name), (int, float)):
                out[name] = v
    return out


def _coloured(form, points, step: float, look: dict) -> tuple[dict, object]:
    """`look` with the colour that the solids brought along, unless it says one itself; and the colour that the whole then has."""
    if "color" in look and look["color"] is not None:
        return look, np.array(_color(look["color"]), float)[:3]
    if {"color_by", "vertex_colors", "material"} & look.keys() or form.hue is None:
        return look, None
    return {**look, **({"vertex_colors": form.hue(points, step)} if callable(form.hue) else {"color": form.hue})}, form.hue


class _Modelled(Mesh):
    """A mesh that knows the form it was made of."""

    def _shape(self, form, finest, look: dict) -> None:
        what = f"P.{type(self).__name__}"
        step = forms.step_of(form, finest, what)
        skin = forms.meshed(form, step)
        if not len(skin.triangles):
            forms.refuse(f"{what}: nothing is left of it", "see that the solids meet, or a smaller finest= if what is left is thinner than that")
        forms.tell_lost(form, step, what)
        look, hue = _coloured(form, skin.points, step, look)
        if form.inner is not None and not callable(form.inner) and "inside" not in look:
            look = {**look, "inside": tuple(form.inner)}
        super().__init__(skin.points, skin.triangles, normals=skin.normals, closed=True, **look)
        self._form = form._replace(hue=hue)


def _radius(value, what: str) -> float:
    if not float(value) >= 0:
        raise ValueError(f"{what}={value!r}: metres, 0 or more")
    return float(value)


class Union(_Modelled):
    def __init__(self, *solids, inner_radius: float = 0, finest: float | None = None, **look):
        r = _radius(inner_radius, "P.Union(inner_radius)")
        self._shape(forms.joined([forms.form_of(s, "P.Union(...)") for s in solids], r), finest, _look(solids, look))


class Difference(_Modelled):
    def __init__(self, solid, *tools, bevel: float = 0, finest: float | None = None, **look):
        body, cuts = forms.form_of(solid, "P.Difference(...)"), [forms.form_of(t, "P.Difference(...)") for t in tools]
        r, inside = _radius(bevel, "P.Difference(bevel)"), body.inner
        form = forms.without(body, cuts, r)
        if inside is not None and (skin := body.hue) is not None:

            def hue(points, step):  # the skin where it was, and what it is made of where something was cut out
                deep = np.clip((-body.at(points, False)[0] - .3 * step) / max(.3 * r, .5 * step), 0, 1)[:, None]
                return (skin(points, step) if callable(skin) else skin) * (1 - deep) + (inside(points, step) if callable(inside) else inside) * deep

            form = form._replace(hue=hue)
        self._shape(form, finest, _look((solid,), look))


class Intersection(_Modelled):
    def __init__(self, *solids, bevel: float = 0, finest: float | None = None, **look):
        self._shape(forms.shared([forms.form_of(s, "P.Intersection(...)") for s in solids], _radius(bevel, "P.Intersection(bevel)")), finest,
                    _look(solids[:1], look))


class Rounded(_Modelled):
    """`P.Rounded(solid, radius)`: the solid, or a group of them as one, with its outer edges and corners rounded, as a cast, a
    pebble or a used thing has them; no made thing has none. A `Box` and an `Extrusion` have a `bevel=` of their own,
    which is exact and costs less. `finest=` is the size in metres of the finest thing that the mesh shows."""

    def __init__(self, solid, radius: float, *, finest: float | None = None, **look):
        r = _radius(radius, "P.Rounded(radius)")
        if not r:
            raise ValueError("P.Rounded(radius=0): metres, above 0")
        form = forms.form_of(solid, "P.Rounded(...)")
        step = forms.step_of(form._replace(fine=forms._least([r, form.fine])), finest, "P.Rounded")
        self._shape(forms.rounded(form, r, step), step, _look((solid,), look))


class Tube(_Modelled):
    """`P.Tube(points, thickness=.1)`: a round solid along a way through the points, its radius `thickness`, or one for each of them, with
    round ends: an arm, a branch, a neck, a handle. `P.Union(chest, P.Tube([shoulder, elbow, hand], (.05, .04, .03)), inner_radius=.03)` grows
    it on. What moves, and a line of one width, is a `Curve3D`."""

    def __init__(self, points, thickness=.1, *, finest: float | None = None, **look):
        p = np.asarray(points, float)
        if p.ndim != 2 or p.shape[1] != 3 or len(p) < 2:
            raise ValueError("P.Tube(points, ...): two points or more, each x, y and z")
        r = np.asarray(thickness, float)
        if r.shape not in ((), (len(p),)) or not (r > 0).all():
            raise ValueError(f"P.Tube(thickness={thickness!r}): one radius above 0, or one for each of the {len(p)} points")
        self._shape(forms.tube(p, np.broadcast_to(r, len(p))), finest, look)


# -- a relief --------------------------------------------------------------------------------------------------------------------
class Relief(_Modelled):
    """`P.Relief(solid, "rock")`: the solid with a relief worked into its skin, for the things that no hand made smooth.

    The kinds: "rock", broken faces with rough ones between; "stone", worn round, pitted; "clay", pressed by fingers; "plaster",
    laid on with a trowel; "hammered", beaten metal; "bark"; "cracked", dry mud or old glaze; "concrete", poured, with
    bubbles; "wood", which the weather has eaten along its grain, that of the longest side or `along=`. `height` is how far it goes from its lowest to its highest, in metres, `size` how large the
    largest thing in it is, both by the solid's size unless given, and `seed` picks another of the kind. In place of a kind a function
    gives how high each point rises, in metres: `lambda r: .01 * P.noise(r.place, .2, "ridges")`, with `r.place` and `r.normal`, where all of
    them stand and their ways out, n x 3, and `r.chance`, a number of its own for each, 0 to 1. A list of kinds and functions lays one on the other.

    What is finer than about a hundredth of the thing belongs to its material (`at.uneven` in a shader), which costs nothing."""

    def __init__(self, solid, kind="rock", *, height: float | None = None, size: float | None = None, seed: int = 0, along=None,
                 finest: float | None = None, **look):
        from . import reliefs

        form = forms.form_of(solid, "P.Relief(...)")
        many = kind if isinstance(kind, (list, tuple)) else [kind]
        made = [reliefs.of(k, form, height, size, seed + 101 * i, along) for i, k in enumerate(many)]
        for m in made:
            form = m.form or form
        if (deep := max(m.deep for m in made)) and forms.sharp(form):  # an edge as sharp as the solid's would come apart, and none is on such a thing
            form = forms.rounded(form, min(deep, .1 * float((form.high - form.low).min())), forms.step_of(form, None, "P.Relief", form.size / 160))
        step = forms.step_of(form, finest, "P.Relief", forms._least([form.size / 260, *(m.finest for m in made)]))
        skin = forms.meshed(form, step)
        if not len(skin.triangles):
            forms.refuse("P.Relief(...): the solid is lost in its mesh", f"a smaller finest= than {step:.2g}")
        forms.tell_lost(form, step, "P.Relief(...)")
        count = int(skin.same.max()) + 1
        put = lambda v: np.bincount(skin.same, v, count)  # noqa: E731
        times = np.maximum(put(None), 1)
        place = np.stack([put(skin.points[:, c]) for c in range(3)], 1) / times[:, None]
        way = forms.unit(np.stack([put(skin.normals[:, c]) for c in range(3)], 1))
        faces = skin.same[skin.triangles]
        start = place
        for m in made:
            place = place + way * np.broadcast_to(np.asarray(m.height(place, way), float), len(place))[:, None]
            way = forms.normals_of(place, faces)
        # What went in so far that it passed what came from the other side has its outside inside: just below its skin lies no body.
        if (((place - start) * forms.unit(np.stack([put(skin.normals[:, c]) for c in range(3)], 1))).sum(1) < -.5 * step).any():
            of = np.unique(faces)
            of = of[:: max(1, len(of) // 20_000)]
            below = place[of] - .2 * step * way[of]
            if (forms.of_triangles(place, way, faces).at(below, False)[0] > .02 * step).mean() > .004:
                forms.refuse("P.Relief(...): it goes in further than the solid is thick there, and would turn it inside out", "a smaller height=, or a thicker solid")
        used, back = np.unique(faces, return_inverse=True)
        place, normals, faces = place[used], way[used], back.reshape(-1, 3)
        if len(used) != len(skin.same):  # it has sharp edges, which a relief leaves
            place, faces, normals, _ = smoothed(place, faces, _CREASE)
        Mesh.__init__(self, place, faces, normals=normals, closed=True, **_coloured(form, place, step, _look((solid,), look))[0])
