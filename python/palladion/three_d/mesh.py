"""`Mesh`: a lit triangle mesh of its own points, as an imported model is (C5)."""

from __future__ import annotations

import warnings
from fractions import Fraction

import numpy as np

from palladion import expr as X
from palladion.core import Surface, meshes, shapes
from palladion.core.meshes import crease_angle, triangles
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.scale import ColorScale
from palladion.theme.colors import BLUE, WHITE
from palladion.theme.colors import color as _color

from .clear import ROUGHNESS
from .clear import refuse_beside as refuse_beside_clear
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
    `material` is a `ShaderMaterial`, which gives all of its look; it reads `vertex_colors`, `values`, a number of yours for each
    vertex, and `uvs2`, two more (n x 2), where its type asks for them. The rows of `P.Rows.on` read both, `r.color` and `r.value`.
    `clear="ruby"`, or a `P.Clear`, makes it a clear solid that bends what is seen through it, in place of a colour. The mesh is then the
    skin of a body, closed all round: small holes are filled, and one that is inside out is turned. One sheet that stands for a
    pane or a bubble is `clear=P.Clear("glass", thin=True)`."""

    def __init__(self, vertices, faces, *, normals=None, crease: float | None = None, color=None, color_by=None, palette=None,
                 color_range=None, vertex_colors=None, values=None, uvs=None, uvs2=None, opacity=None, metalness=0.0, roughness=ROUGHNESS, specular=1.0, normal=None, occlusion=None, emission=None,
                 emission_strength=1, unlit: bool = False, double_sided: bool = False,
                 casts_shadows: bool = True, lights_others: float = 1, material=None, clear=None, closed: bool | None = None, inside=None, key: str | None = None, **over):
        if values is not None and material is None and color is None and vertex_colors is None:
            raise TypeError(f"{type(self).__name__}(values=...): numbers for a material to read, and there is none; "
                            "color_by=numbers colours a mesh by them. For the rows that lie on it (r.value of P.Rows.on) say its color= too")
        if uvs2 is not None and material is None:
            raise TypeError(f"{type(self).__name__}(uvs2=...): two more numbers a vertex for a material to read, and there is none; an image lies by uvs=")
        if clear is not None and (vertex_colors is not None or values is not None):
            refuse_beside_clear(type(self).__name__, "values" if vertex_colors is None else "vertex_colors", clear)
        own = values if material is not None or values is not None and color_by is None else None if color_by is None or isinstance(color_by, str) or callable(color_by) else color_by
        holes = own is not None and values is None and material is None and self._with_holes(own, palette)
        node = Surface(values=np.asarray(own, float) if holes else own, holes=holes, colors=None if vertex_colors is None else _linear(vertex_colors), positions=vertices, indices=faces, normals=normals, crease=crease, double_sided=double_sided,
                       casts_shadows=casts_shadows, lights_others=lights_others, key=key, type_name="Mesh", uvs=uvs, uvs2=uvs2)
        surface_look(node, type(self).__name__, material=material, color=color, default=BLUE if vertex_colors is None else WHITE, color_by=color_by, palette=palette,
                     color_range=color_range, metalness=metalness, roughness=roughness, specular=specular, normal=normal, occlusion=occlusion,
                     emission=emission, emission_strength=emission_strength, unlit=unlit, clear=clear, **over)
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

    @classmethod
    def from_samples(cls, fps, samples, faces, *, sliding: bool = False, time=None, exact: bool = False, normals: str = "smooth",
                     crease: float | None = None, uvs=None, vertex_colors=None, values: str | None = None, color=None, color_by=None, palette=None,
                     color_range=None, opacity=None, metalness=0.0, roughness=ROUGHNESS, normal=None, occlusion=None, double_sided: bool = False,
                     casts_shadows: bool = True, material=None, key: str | None = None) -> Mesh:
        """A mesh that bends as data says: water, cloth, a simulation, a surface that was solved elsewhere.
        `Mesh.from_samples(24, points, faces)`: `points` are moments by points by x, y, z, `fps` moments a second from the
        scene's start on, and `faces` hold for them all. After the last moment it stays.

        For more, a dict: `dict(place=points, velocity=v, foam=foam)`. `velocity`, a second, says how each point moves, which
        motion blur and slow motion show; without it, it is made from the moments beside each. `normal` is one for each point,
        if yours are better than those of the triangles. Any other name is a number at each point, up to four, for
        `color_by="foam"`. With `material=`, write `values="foam"` to choose the number the shader reads at each point;
        otherwise it reads the first named number. A generator that gives one moment at a time, an array or a dict, is read as it comes, so
        a film's moments never have to be in memory together. Each is packed and written to the blob store at once.

        `sliding=True`: the points are a grid's, through which the thing moves (a height field, a sheet laid out anew for each
        frame), and `velocity` is the thing's own, which is kept and not drawn yet. Else a point is a point of the thing, and goes from moment to moment along
        a curve.
        `time=`: the seconds along the samples, an expression: `0.25 * P.expr.time()` for slow motion, a tracker's value to
        hold it or run it back. `exact=True` keeps the points as 32-bit floats; else `mesh.rounding` says by how many metres
        one may be off, some millionths of the size of 64 points that lie together.
        `normals` "smooth" or "flat"; a `crease`, in radians, is found at the first moment. `uvs` for each point, or for each
        corner of the faces (faces by 3 by 2), where an image has a seam. The rest is `Mesh`'s. Its place and size are asked at
        the first moment."""
        what = f"{cls.__name__}.from_samples"
        if material is not None and vertex_colors is not None:
            refuse_beside(what, "vertex_colors", material)
        step = _step(what, fps)
        if normals not in ("smooth", "flat"):
            raise ValueError(f'{what}(normals={normals!r}): "smooth" or "flat"; normals of your own are among the samples, dict(place=..., normal=...)')
        if crease is not None and normals != "smooth":
            raise TypeError(f'{what}: crease= is how sharp an edge normals="smooth" still shades as round')
        if isinstance(samples, (list, tuple)) and samples and isinstance(samples[0], tuple):
            shapes.refuse(f"{what}: its moments have faces of their own. That is `{cls.__name__}.flip_book`: flip_book({fps!r}, [(points, faces), ...])")
        if values is not None and material is None:
            raise TypeError(f"{what}(values={values!r}): name a number for a material to read with material=, or use color_by={values!r}")
        moments = _moments(what, samples, values)
        first = next(moments, None)
        if first is None:
            shapes.refuse(f"{what}: there is no moment")
        names = tuple(first["names"])
        faces = triangles(faces, len(first["place"]))
        colors = None if vertex_colors is None else _linear(vertex_colors)
        held = shapes.constant(first["place"], faces, normals=normals, crease=None if crease is None else crease_angle(crease), uvs=uvs, colors=colors)

        strayed = None if sliding or "velocity" not in first else []  # from the first moments that tell; one that agrees will do

        def all_of():
            yield first
            nonlocal strayed
            before = first
            for k, m in enumerate(moments, 1):
                if len(m["place"]) != len(first["place"]) or tuple(m["names"]) != names or m.keys() != first.keys():
                    shapes.refuse(f"{what}: moment {k} has {len(m['place'])} points and {', '.join(m['names']) or 'no values'}, and the first "
                                  f"{len(first['place'])} and {', '.join(names) or 'none'}")
                if strayed is not None and len(strayed) < 3:
                    ratio, before = _strayed(before, m, step / FLICKS_PER_SECOND), m
                    strayed = None if ratio == 0 else strayed if ratio is None else [*strayed, ratio]
                yield m

        shape = shapes.Shape(held, shapes.write_blocks(all_of(), held, step / FLICKS_PER_SECOND, exact=exact, sliding=sliding), step, not sliding, names)
        node = Surface(mesh=(first["place"][held.numbers][held.vertices].reshape(-1), held.indices.reshape(-1).astype(np.uint32), np.zeros(0)),
                       uvs=None if held.uvs is None else held.uvs.reshape(-1).astype(float), double_sided=double_sided, casts_shadows=casts_shadows, key=key, type_name="Mesh")
        node.shape, node.colors = shape, None if held.colors is None else held.colors.reshape(-1)
        node.sample_time = X.time() if time is None else time
        surface_look(node, what, material=material, color=color, default=BLUE if colors is None else WHITE, color_by=color_by, palette=palette,
                     color_range=color_range, metalness=metalness, roughness=roughness, normal=normal, occlusion=occlusion)
        if opacity is not None:
            node.opacity = opacity
        if strayed:
            ratio = float(np.median(strayed))
            how = f"they are {ratio:.3g} times as long as the points' real ways" if not .67 < ratio < 1.5 else "they point another way"
            warnings.warn_explicit(SpeedWarning(
                f"{what}: velocity= doesn't say how the points move from one moment to the next: {how}. It is metres a second of "
                f"the samples, x, y, z ({fps} moments a second). Where the points are a grid's, through which the thing moves, say "
                "sliding=True; without velocity= the speeds are made from the points."), SpeedWarning, *node.site)
        self = cls.__new__(cls)
        SurfaceHandle.__init__(self, node)
        return self

    @classmethod
    def flip_book(cls, fps, moments, *, time=None, exact: bool = False, normals: str = "smooth", crease: float | None = None, color=None,
                  color_by=None, palette=None, color_range=None, opacity=None, metalness=0.0, roughness=ROUGHNESS, double_sided: bool = False,
                  casts_shadows: bool = True, material=None, key: str | None = None, **over) -> Mesh:
        """A mesh that is another one at each moment, as water that parts and joins is, or what an artist sculpted anew for each:
        `Mesh.flip_book(24, [(points, faces), (points, faces), ...])`, `fps` moments a second from the scene's start on, or a generator
        of them, which is read as it comes. A frame shows the moment that is nearest to it, and after the last that one stays.

        For more, a dict in place of the points: `(dict(place=points, velocity=v, foam=foam), faces)`. No point is any of the next
        moment's, so only `velocity`, metres a second, says how each goes on from there: motion blur shows it, and so does slow
        motion, in which a thing without it jumps from one moment to the next. `normal` and numbers of your own at each point are as
        in `from_samples`, and so are `time`, `exact`, `normals` and `crease`. Where nothing is there, give no faces: `(points, [])`."""
        what = f"{cls.__name__}.flip_book"
        step = _step(what, fps)
        if normals not in ("smooth", "flat"):
            raise ValueError(f'{what}(normals={normals!r}): "smooth" or "flat"; normals of your own are among the moments, (dict(place=..., normal=...), faces)')
        if crease is not None and normals != "smooth":
            raise TypeError(f'{what}: crease= is how sharp an edge normals="smooth" still shades as round')
        each = _with_faces(what, moments)
        first = next(each, None)
        if first is None:
            shapes.refuse(f"{what}: there is no moment")
        names = tuple(first["names"])

        def all_of():
            yield first
            for k, m in enumerate(each, 1):
                if tuple(m["names"]) != names or ("velocity" in m) != ("velocity" in first):
                    shapes.refuse(f"{what}: moment {k} says {', '.join(n for n in m if n in _OWN)} and {', '.join(m['names']) or 'no values'}, and the first "
                                  f"{', '.join(n for n in first if n in _OWN)} and {', '.join(names) or 'none'}")
                yield m

        own = shapes.write_own(all_of(), normals=normals, crease=None if crease is None else crease_angle(crease), exact=exact)
        node = Surface(mesh=(first["place"].reshape(-1), first["faces"].reshape(-1).astype(np.uint32), np.zeros(0)), double_sided=double_sided, casts_shadows=casts_shadows, key=key, type_name="Mesh")
        node.shape = shapes.Shape(None, own, step, False, names)
        node.sample_time = X.time() if time is None else time
        surface_look(node, what, material=material, color=color, default=BLUE, color_by=color_by, palette=palette, color_range=color_range,
                     metalness=metalness, roughness=roughness, **over)
        if opacity is not None:
            node.opacity = opacity
        self = cls.__new__(cls)
        SurfaceHandle.__init__(self, node)
        return self

    @property
    def rounding(self) -> float:
        """Of `from_samples` and `flip_book`: by how many metres a point may lie beside where it was given."""
        return 0.0 if self.node.shape is None else self.node.shape.error


_OWN = {"place": 3, "velocity": 3, "normal": 3}


class SpeedWarning(UserWarning):
    """The velocities of a mesh given over time don't say how its points move from one moment to the next."""


def _strayed(before: dict, now: dict, seconds: float) -> float | None:
    """How fast the points go by their velocities for each metre a second that they really go from `before` to `now`, where most
    of those that move go otherwise than their velocities say; 0 where the two agree, None where nothing moves to tell."""
    way = (now["place"] - before["place"]) / seconds
    said = (before["velocity"] + now["velocity"]) / 2
    long = lambda v: np.sqrt((v * v).sum(1))  # noqa: E731
    went, off, told = long(way), long(way - said), long(said)
    if went.max() <= 1e-3 * told.max() or went.max() == 0:
        return None
    moved = np.maximum(went, told) > .1 * max(went.max(), told.max())
    if (off > np.maximum(went, told) / 3)[moved].mean() <= .5:
        return 0.0
    return float(np.median(told[moved]) / max(np.median(went[moved]), 1e-30))


def _step(what: str, fps) -> int:
    each = Fraction(fps).limit_denominator(1001)
    if not each > 0:
        raise ValueError(f"{what}({fps!r}, ...): how many moments there are a second, above 0")
    return round(FLICKS_PER_SECOND / each)


def _with_faces(what: str, moments):
    """Each moment of what `flip_book` was given, checked."""
    for k, pair in enumerate(moments):
        if not isinstance(pair, (tuple, list)) or len(pair) != 2:
            shapes.refuse(f"{what}: moment {k} is no pair (points, faces)")
        points, faces = pair
        if nothing := len(faces) == 0:  # a triangle without a size, which no rule finds normals for
            faces = [(0, 1, 2)]
            points = {n: np.tile((0., 0., float(n == "normal")), (3, 1)) if n in _OWN else np.zeros(3) for n in dict.fromkeys((*(points if isinstance(points, dict) else ("place",)), "normal"))}
        m = _moment(what, k, points)
        yield {**m, "faces": triangles(faces, len(m["place"])), "nothing": nothing}


def _moments(what: str, samples, selected=None):
    """Each moment of what `from_samples` was given: its arrays by name, checked, and `values` with their `names`."""
    if isinstance(samples, dict):
        samples = {n: a if hasattr(a, "ndim") else np.asarray(a) for n, a in samples.items()}
        if len({len(a) for a in samples.values()}) > 1:
            shapes.refuse(f"{what}: its arrays disagree on how many moments there are: " + ", ".join(f"{n} {len(a)}" for n, a in samples.items()))
        each = ({n: a[k] for n, a in samples.items()} for k in range(len(next(iter(samples.values()), ()))))
    else:
        each = iter(samples)
    for k, m in enumerate(each):
        yield _moment(what, k, m, selected)


def _moment(what: str, k: int, m, selected=None) -> dict:
    m = m if isinstance(m, dict) else {"place": m}
    if "place" not in m:
        shapes.refuse(f"{what}: moment {k} says no place; dict(place=points, ...)")
    out, count = {}, len(m["place"])
    for name, a in m.items():
        a = np.asarray(a)
        wide = _OWN.get(name)
        if a.dtype.kind not in "biuf" or a.shape != ((count, wide) if wide else (count,)):
            shapes.refuse(f"{what}: {name} at moment {k} has the shape {a.shape} for {count} points: give " +
                          ("x, y, z for each" if wide else "one number for each"))
        if a.dtype.kind == "f" and not (good := np.isfinite(a) & (np.abs(a) < 1e30)).all():
            at = int(np.flatnonzero(~(good.all(1) if wide else good))[0])
            shapes.refuse(f"{what}: {name} at moment {k}, point {at}, is {a[at].tolist()}, which is not finite")
        out[name] = a.astype(np.float64) if wide else a.copy()  # whoever gives it may go on in the same array
    names = [n for n in out if n not in _OWN]
    if (taken := [n for n in names if n in ("height", "x", "y", "z")]):
        shapes.refuse(f"{what}: a value is named {taken[0]}, which color_by= has for the surface's own: give it another name")
    if len(names) > shapes.MOST_VALUES:
        shapes.refuse(f"{what}: {len(names)} values at each point ({', '.join(names)}); there can be {shapes.MOST_VALUES}")
    if selected is not None:  # a material reads the first stream (Preparer, scene.cpp)
        if not isinstance(selected, str) or selected not in names:
            shapes.refuse(f"{what}(values={selected!r}): moment {k} has {', '.join(names) or 'no named values'}; give the name of a number at each point")
        names.insert(0, names.pop(names.index(selected)))
    if count == 0:
        shapes.refuse(f"{what}: moment {k} has no points")
    return {**{n: a for n, a in out.items() if n in _OWN}, "values": [out[n] for n in names], "names": names}
