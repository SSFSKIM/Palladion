"""Bodies with flat faces, Manim's: `Polyhedron`, the platonic solids that are not a `Cube`, and `ConvexHull3D` (C5).

Each face is a lit thing of its own (`body.faces[2]`), and so is the ball at each corner (`body.graph[0]`) and the rod
along each edge (`body.graph.edges[0, 1]`). The whole moves, turns and scales as one."""

from __future__ import annotations

import inspect

import numpy as np

from palladion.core import Group
from palladion.core.bodies import Skin, all_bound
from palladion.expr import call_site
from palladion.mobject.frame import is_live
from palladion.theme import constants as C
from palladion.theme.colors import BLUE

from .clear import clear_of
from .clear import refuse as refuse_clear
from .shapes import Shape, join
from .coloring import say_all_closed
from .shapes import Shape
from .solids import Dot3D, Line3D, Solid, Solids

_PIXEL = 0.01  # of a stroke's width, in the scene's units: Manim's
_FACE = frozenset(inspect.signature(Solid.__init__).parameters) - {"self", "shape", "place", "turn", "size", "default", "key"}


def _refuse(message: str):
    from palladion.ir.diagnostics import DiagnosticError

    file, line = call_site()
    raise DiagnosticError("SOLID_INVALID", message, file, line)


def _numbers(points, what: str, name: str) -> np.ndarray:
    rows = [list(p) for p in points]
    if any(is_live(*p) for p in rows):
        _refuse(f"{what}({name}): a corner that follows a value is not drawn yet; a body moves, turns and scales as a whole, and a "
                "ParametricSurface changes shape")
    if not rows or any(len(p) != 3 for p in rows) or not np.isfinite(out := np.array(rows, float)).all():
        _refuse(f"{what}({name}): three numbers a corner")
    return out


def _finish(config, what: str, name: str) -> dict:
    """Manim's words for how a part looks, `fill_color` and `fill_opacity`, as a solid takes them."""
    out = dict(config)
    for theirs, ours in (("fill_color", "color"), ("fill_opacity", "opacity")):
        if theirs in out:
            out[ours] = out.pop(theirs)
    if unknown := sorted(set(out) - _FACE):
        _refuse(f"{what}({name}={{{unknown[0]!r}: ...}}): it takes fill_color, fill_opacity, "
                + ", ".join(sorted(_FACE - {"color", "opacity"})))
    return out


def _face_look(config, what: str) -> dict:
    out = dict(config)
    lines = {k: out.pop(k) for k in ("stroke_color", "stroke_width", "stroke_opacity") if k in out}
    if lines and lines.get("stroke_opacity", 1) != 0 and lines.get("stroke_width", 1) != 0:
        _refuse(f"{what}(faces_config={{{next(iter(lines))!r}: ...}}): a face has no outline of its own; its edges are rods: "
                'graph_config={"edge_config": {"stroke_width": 2, "stroke_color": P.WHITE}}')
    return _finish(out, what, "faces_config")


def _rod_look(config, what: str) -> dict:
    """An edge's: Manim's stroke, whose width is the rod's, or `Line3D`'s own words."""
    out = dict(config)
    for theirs, ours in (("stroke_color", "color"), ("stroke_opacity", "opacity")):
        if theirs in out:
            out[ours] = out.pop(theirs)
    if "stroke_width" in out:
        out["thickness"] = out.pop("stroke_width") * _PIXEL / 2
    thickness, resolution = out.pop("thickness", 0.02), out.pop("resolution", None)
    return {"thickness": thickness, "resolution": resolution, **_finish(out, what, "graph_config: edge_config")}


def _own(config, names, what: str, name: str) -> tuple[dict, dict]:
    """What a config says of all, and what it says of single ones, which are its keys that name one."""
    single = {k: v for k, v in config.items() if not isinstance(k, str)}
    if strangers := [k for k in single if k not in names]:
        _refuse(f"{what}(graph_config: {name}={{{strangers[0]!r}: ...}}): there is no such one")
    return {k: v for k, v in config.items() if isinstance(k, str)}, single


class _Corner(Dot3D):
    """A ball that stays at its corner: the faces are fixed when they are made, and would stay behind."""

    def shift(self, *vectors):
        self._stays()

    def _frame_edit(self, L, about, v) -> None:
        if v is not None or self._leaves(L, about):
            self._stays()
        super()._frame_edit(L, about, v)

    def _stays(self):
        raise NotImplementedError(f"{self!r} is the corner of a body, whose faces do not follow it: move the whole body, or make "
                                  "one with the corner elsewhere")

    def _leaves(self, L, about) -> bool:
        at = np.asarray(self.node.translation, float)
        to = np.asarray(L) @ (at - np.asarray(about)) + np.asarray(about) - at
        return any(is_live(c) or abs(c) > 1e-9 for c in to)


class _Edges(dict):
    """Rods by their two corners, whichever is said first."""

    def __missing__(self, key):
        if isinstance(key, tuple) and len(key) == 2 and key[::-1] in self:
            return self[key[::-1]]
        raise KeyError(key)


class Skeleton(Solids):
    """A body's corners and edges, as Manim's `graph`: `vertices[0]` (or `graph[0]`) a ball, `edges[0, 1]` a rod."""

    def __init__(self, corners: np.ndarray, edges: list, config: dict, what: str):
        config = dict(config)
        make = config.pop("vertex_type", None) or _Corner
        balls, one_ball = _own(config.pop("vertex_config", {}), range(len(corners)), what, "vertex_config")
        given = config.pop("edge_config", None)
        pairs = {*edges, *(e[::-1] for e in edges)}
        rods, one_rod = _own({"stroke_opacity": 0} if given is None else given, pairs, what, "edge_config")
        if config:
            _refuse(f"{what}(graph_config={{{next(iter(config))!r}: ...}}): it takes vertex_type, vertex_config and edge_config")
        if make is Dot3D:
            make = _Corner

        def ball(i):
            look = {**balls, **one_ball.get(i, {})}
            if make is _Corner:
                size = {k: look.pop(k) for k in ("radius", "resolution") if k in look}
                look = {**size, **_finish(look, what, "graph_config: vertex_config")}
            return make(corners[i], **look)

        def rod(a, b):
            return Line3D(corners[a], corners[b],
                          **_rod_look({**rods, **one_rod.get((b, a), {}), **one_rod.get((a, b), {})}, what))

        self.vertices = {i: ball(i) for i in range(len(corners))}
        self.edges = _Edges({(a, b): rod(a, b) for a, b in edges})
        super().__init__(Group(key="graph", type_name="Skeleton"), *self.vertices.values(), *self.edges.values())


class Face(Solid):
    """One flat face of a body."""

    def __init__(self, corners: np.ndarray, what: str, number: int, **look):
        shape = _flat(corners, what, number)
        super().__init__(shape, place=corners.mean(0), key=f"face.{number}", **look)
        self._show_both_sides()  # a body may be open, or see-through, and its faces listed either way round


class _Body(Solid):
    """All the faces of a body as one skin, which a clear one has."""

    def __init__(self, corners: np.ndarray, faces: list, what: str, **look):
        parts = [(corners[f], *_flat(corners[f], what, k)[1:]) for k, f in enumerate(faces)]
        super().__init__(Shape(*join(*parts)), key="body", **look)


def _flat(corners: np.ndarray, what: str, number: int) -> Shape:
    """A flat face about its middle."""
    p = corners - corners.mean(0)
    area = np.cross(p, np.roll(p, -1, 0)).sum(0) / 2
    size, reach = float(np.linalg.norm(area)), float(np.abs(p).max())
    if size < 1e-9 * reach * reach or not size:
        _refuse(f"{what}: face {number} has no area: its corners lie on one line")
    normal = area / size
    if np.abs(p @ normal).max() > 1e-3 * reach:
        _refuse(f"{what}: the corners of face {number} do not lie in one plane: split it into triangles")
    return Shape(p, _triangles(p, normal, what, number), np.tile(normal, (len(p), 1)), body=False)


def _triangles(p: np.ndarray, normal: np.ndarray, what: str, number: int) -> np.ndarray:
    n = len(p)
    if n == 3:
        return np.array([[0, 1, 2]])
    a = np.cross(normal, np.eye(3)[np.abs(normal).argmin()])
    a /= np.linalg.norm(a)
    flat = np.column_stack([p @ a, p @ np.cross(normal, a)])
    on = np.roll(flat, -1, 0) - flat
    if (on[:, 0] * np.roll(on[:, 1], -1) - on[:, 1] * np.roll(on[:, 0], -1) >= -1e-12).all():  # no corner points inwards
        return np.array([[0, k, k + 1] for k in range(1, n - 1)])
    from . import outlines

    if outlines.crossing([flat]):
        _refuse(f"{what}: the sides of face {number} cross each other: list its corners in the order round it")
    return outlines.triangles([flat])


class Polyhedron(Solids):
    """`Polyhedron(vertex_coords, faces_list)`: a body by its corners, and its faces as the numbers of their corners in the
    order round each. `faces_config` and `graph_config` are Manim's: how the faces look, and the corners' balls and the
    edges' rods (`graph_config={"edge_config": {"stroke_width": 2}}`; without it no rods are seen). `color`, `opacity`,
    `roughness` and what else a solid takes may be said straight, for the faces."""

    def __init__(self, vertex_coords, faces_list, faces_config=None, graph_config=None, *, key: str | None = None, **kwargs):
        what = type(self).__name__
        corners = _numbers(vertex_coords, what, "vertex_coords=...")
        faces = [[int(i) for i in f] for f in faces_list]
        for k, f in enumerate(faces):
            if len(f) < 3 or len(set(f)) < len(f) or min(f) < 0 or max(f) >= len(corners):
                _refuse(f"{what}(faces_list=...): face {k}, {f}: at least three different corners, by their numbers from 0 to "
                        f"{len(corners) - 1}")
        look = {"default": BLUE, **_face_look({**(faces_config or {}), **kwargs}, what)}
        inside = look.pop("inside", None)
        edges: dict = {}
        for f in faces:
            for a, b in zip(f, f[1:] + f[:1], strict=True):
                if (b, a) not in edges:
                    edges[a, b] = None
        self.vertex_coords, self.faces_list = corners, faces
        clear = look["clear"] = None if look.get("clear") is None else clear_of(look["clear"])
        whole = clear is not None and not clear.thin
        self.faces = self._solid = Solids(Group(key="faces", type_name="Faces"), *(
            [_Body(corners, faces, what, **look)] if whole else (Face(corners[f], what, k, **look) for k, f in enumerate(faces))))
        if not whole:
            skin = Skin(turns=True)
            for f in self.faces.submobjects:
                f.node.skin = skin
        if clear is not None:  # its corners show where they are asked for
            graph_config = {"vertex_config": {"opacity": 0}, **(graph_config or {})}
        self.graph = Skeleton(corners, list(edges), graph_config or {}, what)
        super().__init__(Group(key=key, type_name=what), self.faces, self.graph)
        if inside is not None:
            self.faces.inside = inside

    @property
    def closed(self) -> bool:
        """Whether its faces bound a body together, so that a face closes it where it is cut open (`cut_by`): along every edge
        two of them meet, whichever way round each is listed. One that moves by itself, or that `leave=` names, leaves
        sheets. `closed=True` says so of faces with a hole, and `False` that they are sheets."""
        return all_bound([f.node for f in self.faces.submobjects])

    @closed.setter
    def closed(self, value) -> None:
        say_all_closed(list(self.faces.submobjects), value)

    @property
    def clear(self):
        """What its faces are as a clear solid (`P.Clear`), or None: said where the body is made, `P.Octahedron(clear="diamond")`, and
        later changed for another."""
        return self.faces.clear

    @clear.setter
    def clear(self, value) -> None:
        value = None if value is None else clear_of(value)
        if value is not None and not value.thin and any(isinstance(f, Face) for f in self.faces._submobjects):
            what = type(self).__name__
            refuse_clear(f"{what}: it was made of single faces, each a sheet, and there is no inside that light could go through",
                         f'Say it where it is made, {what}(..., clear="diamond"): it is then one body, with one face for all.')
        self.faces.clear = value

    @property
    def edges(self) -> list:
        """The pairs of corners that an edge joins."""
        return list(self.graph.edges)


def _signs(*rows) -> np.ndarray:
    """Every row with every choice of sign for its numbers that are not 0, plus before minus."""
    out = []
    for row in rows:
        at = [i for i, c in enumerate(row) if c]
        for k in range(1 << len(at)):
            p = list(row)
            for j, i in enumerate(at):
                if k >> (len(at) - 1 - j) & 1:
                    p[i] = -p[i]
            out.append(p)
    return np.array(out, float)


_GOLD = (1 + np.sqrt(5)) / 4


class _Platonic(Polyhedron):
    def __init__(self, edge_length=1, faces_config=None, graph_config=None, **kwargs):
        from .solids import _number, _size

        what = type(self).__name__
        size = _number(_size(edge_length, what, "edge_length"), what, "edge_length",
                       "its corners are fixed when it is made: animate its scale")
        super().__init__(self._CORNERS * size, self._FACES, faces_config, graph_config, **kwargs)


class Tetrahedron(_Platonic):
    """`Tetrahedron(edge_length=1)`: four triangles."""

    _CORNERS = np.array([(1, 1, 1), (1, -1, -1), (-1, 1, -1), (-1, -1, 1)]) * np.sqrt(2) / 4
    _FACES = ((0, 1, 2), (3, 0, 2), (0, 1, 3), (3, 1, 2))


class Octahedron(_Platonic):
    """`Octahedron(edge_length=1)`: eight triangles."""

    _CORNERS = _signs((1, 0, 0), (0, 1, 0), (0, 0, 1)) * np.sqrt(2) / 2
    _FACES = ((2, 4, 1), (0, 4, 2), (4, 3, 0), (1, 3, 4), (3, 5, 0), (1, 5, 3), (2, 5, 1), (0, 5, 2))


class Icosahedron(_Platonic):
    """`Icosahedron(edge_length=1)`: twenty triangles."""

    _CORNERS = np.array([(0, .5, _GOLD), (0, -.5, _GOLD), (0, .5, -_GOLD), (0, -.5, -_GOLD),
                         (.5, _GOLD, 0), (.5, -_GOLD, 0), (-.5, _GOLD, 0), (-.5, -_GOLD, 0),
                         (_GOLD, 0, .5), (_GOLD, 0, -.5), (-_GOLD, 0, .5), (-_GOLD, 0, -.5)])
    _FACES = ((1, 8, 0), (1, 5, 7), (8, 5, 1), (7, 3, 5), (5, 9, 3), (8, 9, 5), (3, 2, 9), (9, 4, 2), (8, 4, 9), (0, 4, 8),
              (6, 4, 0), (6, 2, 4), (11, 2, 6), (3, 11, 2), (0, 6, 10), (10, 1, 0), (10, 7, 1), (11, 7, 3), (10, 11, 7),
              (10, 11, 6))


class Dodecahedron(_Platonic):
    """`Dodecahedron(edge_length=1)`: twelve pentagons."""

    _CORNERS = np.vstack([_signs((_GOLD, _GOLD, _GOLD)),
                          np.array([(0, .5, _GOLD + .5), (0, .5, -_GOLD - .5), (0, -.5, -_GOLD - .5), (0, -.5, _GOLD + .5),
                                    (.5, _GOLD + .5, 0), (-.5, _GOLD + .5, 0), (.5, -_GOLD - .5, 0), (-.5, -_GOLD - .5, 0),
                                    (_GOLD + .5, 0, .5), (-_GOLD - .5, 0, .5), (_GOLD + .5, 0, -.5), (-_GOLD - .5, 0, -.5)])])
    _FACES = ((18, 16, 0, 12, 1), (3, 18, 16, 2, 14), (3, 10, 9, 1, 18), (1, 9, 5, 13, 12), (0, 8, 4, 13, 12),
              (2, 16, 0, 8, 11), (4, 17, 6, 11, 8), (17, 19, 5, 13, 4), (19, 7, 15, 6, 17), (6, 15, 14, 2, 11),
              (19, 5, 9, 10, 7), (7, 10, 3, 14, 15))


class ConvexHull3D(Polyhedron):
    """`ConvexHull3D(*points)`: the smallest body without a hollow that holds the points. Triangles that lie in one plane, to
    within `tolerance`, are one face."""

    def __init__(self, *points, tolerance: float = 1e-5, **kwargs):
        from scipy.spatial import ConvexHull, QhullError

        what = type(self).__name__
        p = _numbers(points, what, "*points")
        try:
            hull = ConvexHull(p)
        except (ValueError, QhullError):  # too few, or flat
            _refuse(f"{what}: {len(points)} points that lie in one plane hold no body: P.Polygon draws a flat one")
        faces = []  # [its plane, its corners]
        for triangle, plane in zip(hull.simplices, hull.equations, strict=True):
            at = next((f for f in faces if np.abs(f[0] - plane).max() < tolerance), None)
            at[1].update(triangle) if at else faces.append((plane, set(triangle)))
        number = {int(v): k for k, v in enumerate(sorted({v for _, f in faces for v in f}))}
        rounds = []
        for plane, found in faces:
            at = np.array(sorted(found))
            out = p[at] - p[at].mean(0)
            side = np.cross(plane[:3], out[0])
            order = np.argsort(np.arctan2(out @ side, out @ out[0] * np.linalg.norm(plane[:3])))
            rounds.append([number[int(v)] for v in at[order]])
        super().__init__(p[list(number)], rounds, **kwargs)
