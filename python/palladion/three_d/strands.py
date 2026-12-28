"""`Strands`: hair, fur and fibres, very many thin things that the scene's light goes round and through (C5; `core.Strands`,
package.fbs Lines.strand), and what they grow out of (`_ground`)."""

from __future__ import annotations

import math
import os

import numpy as np

from palladion import expr as X
from palladion import files
from palladion.core import Strands as StrandsNode
from palladion.core import Surface, Table, meshes
from palladion.expr import call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import frame, stepping
from palladion.mobject.handle import Mobject
from palladion.mobject.values import fold, is_expr
from palladion.paint.node import Paint
from palladion.theme.colors import WHITE
from palladion.theme.colors import color as _color

from .coloring import SurfaceHandle, grid_of

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
stepping.register(globals())

BROWN = "#6B4A32"  # a light brown hair's
MOST = 1 << 22  # rows, which the build says too (cpp/eval lines.h kMostStrandRows)
CELLS = 96  # along the longest side of what they grow from, to tell how deep it is
_FILE = ("points", "radius", "color", "tip_color", "ground")


def _refuse(message: str, fix: str):
    raise DiagnosticError("LINES_INVALID", message, *call_site(), fix=fix)


class Strands(SurfaceHandle):
    """Hair, fur, fibres: `P.Strands(points, radius=.0004, color="#6B4A32")`. `points` are n strands by k points by x, y, z, the
    root of each first, all with as many points; the light of the scene goes round them and through them.

    - `radius`: half of how thick a strand is, in units of the scene: one number, one for each strand, or n by k, for each point. A
      hair of a head is .00004 of a metre, and one that thins to its tip says so by its points.
    - `color`: one colour, or an array of red, green and blue from 0 to 1, n by 3 for each strand or n by k by 3 for each point.
      `tip_color`, one or n by 3, is what `color`, then the root's, goes over to at the tip. Where the points have colours of their
      own, `set_color` tints them all.
    - `ground`: what they grow out of, which keeps light from coming through from below: a `P.Mesh`, a solid, a surface or a group
      of them, as it stands now. Or the way out of it at each root, n by 3, as long as it is deep there, in units of the scene.
      None: they grow from nothing, as a loose lock.
    - `roughness`, from 0, wet and sleek, to 1, dull; `specular`, how much of the white gloss they have; and `scale_tilt`, in
      radians, by how much that gloss leans towards the root, as the scales of a hair make it. The first two may follow a value
      and are animated: `coat.animate.set(roughness=.1)`.
    - `opacity`; `motion_blur`, the share of the shutter that they are seen for; `casts_shadows`.

    A picture draws only so many of them as it can show, the first ones, each wider by as much. So they are put in an even random
    order, by `seed`; `shuffled=True` says that they come in one.

    It is moved, turned, sized, faded and animated as every thing of the scene, and keeps its shape: what bends its skin, or blows,
    does not take its strands along yet."""

    def __init__(self, points, radius=.00004, color=None, *, tip_color=None, ground=None, roughness=.3, specular=1.0, scale_tilt=.035,
                 seed: int = 0, shuffled: bool = False, opacity=None, motion_blur=None, casts_shadows: bool = True, key: str | None = None):
        points = _points(points)
        n, k = points.shape[:2]
        width, thick = _radius(radius, n, k)
        colors = _colors(color, tip_color, n, k)
        ground = None if ground is None else _given_ground(ground, points) if _numbers(ground) else _ground(ground, points)
        if not shuffled:
            order = np.random.default_rng(seed).permutation(n)
            points, thick, colors, ground = (a if a is None or len(a) != n else a[order] for a in (points, thick, colors, ground))
        table = Table(n * k)
        table.constant("place", _narrow(points, fold(radius)).reshape(-1, 3), "place")
        for name, values, kind in (("width", thick, "number"), ("color", colors, "color"),
                                   ("ground", None if ground is None else np.repeat(ground[:, None], k, 1), "place")):
            if values is not None:
                table.constant(name, values.reshape(n * k, -1).astype(np.float16 if kind == "color" else np.float32), kind)
        named = {c.name: c.name for c in table.columns}
        if isinstance(scale_tilt, bool) or is_expr(scale_tilt) or not isinstance(scale_tilt, (int, float)) or not abs(scale_tilt) < math.pi / 2:
            _refuse(f"Strands(scale_tilt={scale_tilt!r}): an angle in radians, less than a quarter turn", "A hair's is about .035, two degrees.")
        Mobject.__init__(self, StrandsNode(table, strand=k, scale_tilt=scale_tilt, casts_shadows=bool(casts_shadows), key=key, type_name="Strands", **named))
        self.node.stroke_width = width
        self._set_paint("fill_color", WHITE if colors is not None else BROWN if color is None else color)
        self.roughness, self.specular = roughness, specular
        if opacity is not None:
            self.node.opacity = opacity
        if motion_blur is not None:
            self.motion_blur = motion_blur

    @classmethod
    def load(cls, path, **kwargs) -> Strands:
        """Strands that another tool made, from an `.npz` with the arrays `points` and `radius`, and where it has them `color`, `tip_color`
        (red, green and blue from 0 to 1, as a picture has them) and `ground`, each as `P.Strands` takes it. The rest is said
        here, `P.Strands.load("coat.npz", roughness=.4)`, and what is said here goes before what the file has."""
        named = f"Strands.load({os.fspath(path)!r})"
        try:
            with np.load(files.found(path, call_site()[0]), allow_pickle=False) as held:
                arrays = {name: held[name] for name in held.files} if isinstance(held, np.lib.npyio.NpzFile) else {}
        except (files.FileUnread, OSError, ValueError, EOFError) as e:
            _refuse(f"{named}: {e}", "Give an .npz that numpy.savez wrote, of arrays of numbers, beside the script.")
        if missing := [name for name in _FILE[:2] if name not in arrays and name not in kwargs]:
            _refuse(f"{named}: it has no {missing[0]!r}" + (f", but {', '.join(map(repr, arrays))}" if arrays else ""),
                    'Write it as numpy.savez("coat.npz", points=..., radius=...): points are strands by points by 3, root first.')
        if odd := [name for name in arrays if name not in _FILE]:
            _refuse(f"{named}: it has {odd[0]!r}, which is nothing of strands", f"Its arrays are named {', '.join(_FILE)}.")
        said = {**{name: a if a.ndim else float(a) for name, a in arrays.items()}, **kwargs}
        return cls(said.pop("points"), **said)

    # -- its look ---------------------------------------------------------------------------------------------------------------
    def _of_a_surface(self, name: str) -> None:
        """What a surface has and strands have not."""
        _refuse(f"Strands({name}=...): it is a surface's", "Strands have a color, a tip_color, a roughness, a specular and a scale_tilt.")

    def _free(self, name: str) -> None:
        self._of_a_surface(name)

    def _shine(self, name: str):
        self._of_a_surface(name)

    def _set_material(self, name: str, value) -> None:
        if isinstance(value, Paint):
            _no_paint(value)
        super()._set_material(name, value)

    def _share(self, name: str, value, most: float, why: str) -> None:
        v = fold(value)
        if isinstance(v, Paint) or not is_expr(v) and (isinstance(v, bool) or not isinstance(v, (int, float)) or not 0 <= v <= most):
            _refuse(f"Strands({name}={value!r}): {why}", "Give one number for all of them, or one that follows a value.")
        self._set_number(name, v)

    @property
    def roughness(self):
        """How rough they are, from 0, wet and sleek, to 1, dull."""
        return self._get_number("roughness")

    @roughness.setter
    def roughness(self, value) -> None:
        self._share("roughness", value, 1, "from 0, sleek, to 1, dull")

    @property
    def specular(self):
        """How much of the white gloss they have: 1 as hair has it, 0 none."""
        return self._get_number("specular")

    @specular.setter
    def specular(self, value) -> None:
        self._share("specular", value, 25, "from 0, no gloss, over 1, a hair's, to 25")

    @property
    def motion_blur(self):
        """The share of the shutter that they are seen for, about its middle: 1, as filmed, to 0, sharp however fast they go."""
        return self._get_number("motion_blur")

    @motion_blur.setter
    def motion_blur(self, value) -> None:
        self._share("motion_blur", value, 1, "the share of the shutter they are seen for, from 0, sharp, to 1, as filmed")

    # -- where it is ------------------------------------------------------------------------------------------------------------
    def _points(self) -> np.ndarray:
        return next(c for c in self.node.table.columns if c.name == "place").values

    def _uncovers(self, start, end) -> None:
        raise DiagnosticError("NOT_DRAWN_YET", "Create of Strands: a part of each of them is not drawn yet", *call_site(),
                              fix="Let them come by P.FadeIn, or be there from the start.")


# -- what an author gives --------------------------------------------------------------------------------------------------------
def _numbers(value) -> bool:
    return isinstance(value, (np.ndarray, list, tuple)) and not (len(value) and isinstance(np.ravel(np.asarray(value, object))[0], Mobject))


def _array(value, name: str, takes: str) -> np.ndarray:
    try:
        a = np.asarray(value)
        if a.dtype.kind not in "iuf" or not np.isfinite(a).all():
            raise ValueError
    except (TypeError, ValueError):
        _refuse(f"Strands({name}=...): {'a value of it is no finite number' if getattr(value, 'dtype', np.dtype(object)).kind == 'f' else 'it is no array of numbers'}",
                f"Give {takes}.")
    return a


def _points(value) -> np.ndarray:
    takes = "n strands by k points by 3, the root of each first, every strand with as many points"
    a = _array(value, "points", takes)
    if a.ndim != 3 or a.shape[2] != 3 or not len(a) or a.shape[1] < 2:
        _refuse(f"Strands(points=<{' by '.join(map(str, a.shape))}>): {takes}", "One strand of two points is [[(0, 0, 0), (0, 0, 1)]]; bring strands "
                "of unlike length to as many points each, spread evenly along them.")
    if a.shape[0] * a.shape[1] > MOST:
        _refuse(f"Strands(points=<{' by '.join(map(str, a.shape))}>): {a.shape[0] * a.shape[1]} points, and at most {MOST} can be", "Give each strand "
                "fewer points, which 8 often do, or leave some of the strands out and make the others thicker.")
    return a.astype(float)


def _narrow(points: np.ndarray, radius) -> np.ndarray:
    """In 32 bits where they lie there within a hundredth of a strand's thickness."""
    small = points.astype(np.float32)
    least = np.max(radius) if not is_expr(radius) else 0.0
    return small if np.abs(small - points).max() <= .01 * least else points


def _radius(value, n: int, k: int) -> tuple:
    """How thick they are across, a number or an expression, and what each row multiplies it by."""
    v = fold(value)
    if is_expr(v):
        return 2 * v, None
    takes = f"half of how thick a strand is: a number, one for each of the {n} strands, or {n} by {k}, one for each point"
    a = _array(v, "radius", takes).astype(float)
    if a.shape not in ((), (n,), (n, k)):
        _refuse(f"Strands(radius=<{' by '.join(map(str, a.shape))}>): {takes}", "It is in units of the scene.")
    if a.min() < 0 or not a.max() > 0:
        _refuse(f"Strands(radius=...): the least is {a.min():g} and the largest {a.max():g}", "None is below 0, and some are above it.")
    most = float(a.max())
    return 2 * most, None if a.ndim == 0 else np.broadcast_to((a / most).reshape(n, -1), (n, k))


def _colors(color, tip, n: int, k: int) -> np.ndarray | None:
    """sRGB-encoded, n by k by 3; None where all have one colour."""
    root = _rgb(color, "color", n, k)
    if tip is None and (root is None or root.ndim == 1):
        return None
    if root is None:
        root = np.array(_color(BROWN), float)[:3]
    if tip is None:
        return np.broadcast_to(root.reshape(n, -1, 3), (n, k, 3))
    if root.ndim == 3:
        _refuse("Strands(color=<one for each point>, tip_color=...): the tip has two colours", "Leave tip_color out, or give color one for each "
                "strand, its root's.")
    end, share = _rgb(tip, "tip_color", n, 0), np.linspace(0, 1, k)[:, None]
    root, end = (np.broadcast_to(c, (n, 3))[:, None] for c in (root, end))
    return root + (end - root) * share


def _no_paint(value) -> None:
    _refuse(f"Strands: a colour that is {type(value).__name__}", "Strands have no places across them for a picture: give each one its "
            "own colour, color=, n by 3, taken from the picture where its root is.")


def _rgb(value, name: str, n: int, k: int) -> np.ndarray | None:
    """One colour, 3 numbers, or n by 3, or where `k` isn't 0 n by k by 3; None for None."""
    if value is None:
        return None
    given = np.asarray(value, dtype=None if isinstance(value, np.ndarray) else object) if isinstance(value, (np.ndarray, list, tuple)) else None
    if given is None or given.shape[:1] == (3,) and given.ndim == 1 and not isinstance(given[0], str):
        if isinstance(value, Paint):
            _no_paint(value)
        c = np.array(_color(value), object)[:3]
        if any(map(is_expr, c)):
            _refuse(f"Strands({name}={value!r}): it follows a value", "Give a colour, and animate it: coat.animate.set_color(...).")
        return c.astype(float)
    takes = f"a colour, or red, green and blue from 0 to 1 for each of the {n} strands, {n} by 3" + (f", or for each point, {n} by {k} by 3" if k else "")
    a = np.array([_color(c)[:3] for c in value], float) if given.ndim == 1 and all(isinstance(c, str) for c in given) else _array(value, name, takes)
    if a.shape not in ((n, 3), (n, k, 3)):
        _refuse(f"Strands({name}=<{' by '.join(map(str, a.shape))}>): {takes}", "A picture's bytes are divided by 255.")
    if a.min() < 0 or a.max() > 1:
        _refuse(f"Strands({name}=...): it goes from {a.min():g} to {a.max():g}, and a colour's numbers are from 0 to 1", "A picture's bytes are divided by 255.")
    return a.astype(float)


# -- what they grow out of ------------------------------------------------------------------------------------------------------
def _given_ground(value, points: np.ndarray) -> np.ndarray:
    takes = f"the way out of what each of the {len(points)} strands grows from, {len(points)} by 3, as long as that is deep there"
    a = _array(value, "ground", takes).astype(float)
    if a.shape != (len(points), 3):
        _refuse(f"Strands(ground=<{' by '.join(map(str, a.shape))}>): {takes}", "Or give the mesh itself that they grow from, ground=head.")
    if not (length := np.linalg.norm(a, axis=1)).min() > 0:
        _refuse(f"Strands(ground=...): strand {int(np.argmin(length))} has no way out of it, a length of 0", "Leave ground out for strands that "
                "grow from nothing.")
    return a


def _ground(thing, points: np.ndarray) -> np.ndarray:
    """The normal of the triangle of `thing` that is nearest to each root, times how far it is through `thing` from there inwards."""
    at, corners, sheet = _skin(thing)
    normals = _normals(at[corners])
    low = at.min(0)
    cell = float(np.ptp(at, 0).max()) / CELLS
    roots = points[:, 0]
    near = _nearest(roots, at[corners], cell)
    out = normals[near]
    # An open sheet has no inside to say which of its sides is the front: that is the one on which most of the strands stand.
    leans = np.bincount(sheet[near], ((points[:, 1] - roots) * out).sum(1), sheet.max() + 1)
    leans[0] = 1  # of what is closed
    out = np.where((leans < 0)[sheet[near], None], -out, out)
    inside = _inside(at[corners], low, cell)
    # Inwards from the root by half a cell at a time till it leaves; from a cell on, for so coarse is where the skin lies.
    depth, on = np.full(len(roots), cell), np.arange(len(roots))
    for step in range(2, 4 * CELLS):
        c = np.floor((roots[on] - out[on] * (step * cell / 2) - low) / cell).astype(int)
        held = ((c >= 0) & (c < inside.shape)).all(1)
        held[held] = inside[tuple(c[held].T)]
        on = on[held]
        if not len(on):
            break
        depth[on] = step * cell / 2 + cell / 2
    return out * depth[:, None]


def _surfaces(thing) -> list[tuple]:
    """Of every surface that `thing` holds its node, and its triangles in the scene as it stands now: points, and the numbers of three a row, turned so that a
    closed one faces outwards, as a function's surface may not, and an open one as it does where it isn't mirrored; and
    whether it is closed."""
    held, many = [], thing if isinstance(thing, (list, tuple)) else [thing]
    for h in many:
        if not isinstance(h, Mobject):
            _refuse(f"Strands(ground={h!r}): what they grow out of", "Give a mesh, a solid or a surface, or an array of the way out at each root.")
        for m in h.get_family():
            node = m.node
            if not isinstance(node, Surface):
                continue
            if node.mesh is None and any(c.has_time for c in node.components[:3]):
                _refuse(f"Strands(ground={m!r}): it changes shape as the scene plays", "Give the way out at each root as an array, n by 3, as long as it "
                        "is deep there.")
            at, corners = (node.mesh[0].reshape(-1, 3), np.asarray(node.mesh[1]).reshape(-1, 3)) if node.mesh is not None else grid_of(node)
            turned = False
            while node is not None and hasattr(type(node), "translation"):
                if not frame.numbers(node) or any(map(is_expr, node.base("translation"))):
                    _refuse(f"Strands(ground={m!r}): where it stands follows a value", "Make the strands on it where it stands still, and then give both "
                            "to one group that moves: P.Group(head, hair).")
                M = frame.linear_of(node).astype(float)
                at = at @ M.T + np.array(node.base("translation"), float)
                turned, node = turned != (np.linalg.det(M) < 0), node.parent
            corners = corners[:, ::-1] if turned else corners
            shut = meshes.closed(at, corners)
            held.append((m.node, at, corners[:, ::-1] if shut and meshes.volume(at, corners) < 0 else corners, shut))
    return held


def _skin(thing) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """The triangles of all of them: points, the numbers of three a row, and of each which of the open surfaces it is of, from 1 on, or 0."""
    held, first = [], 0
    for _, at, corners, shut in _surfaces(thing):
        held.append((at, corners + first, 0 if shut else len(held) + 1))
        first += len(at)
    if not held:
        _refuse(f"Strands(ground={thing!r}): it holds no mesh, no solid and no surface", "Give what they grow out of, or an array of the way out at "
                "each root, n by 3.")
    at, corners, sheet = np.concatenate([a for a, _, _ in held]), np.concatenate([c for _, c, _ in held]), np.repeat([k for _, _, k in held], [len(c) for _, c, _ in held])
    whole = np.isfinite(at[corners]).all((1, 2))
    whole[whole] = np.linalg.norm(_across(at[corners[whole]]), axis=1) > 0  # a triangle without an area faces no way
    corners, sheet = corners[whole], sheet[whole]
    if not len(corners):
        _refuse(f"Strands(ground={thing!r}): it has no area", "Give what they grow out of as it is when they are made.")
    used, corners = np.unique(corners, return_inverse=True)
    return at[used], corners.reshape(-1, 3), sheet


def _across(t: np.ndarray) -> np.ndarray:
    return np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])


def _normals(t: np.ndarray) -> np.ndarray:
    n = _across(t)
    return n / np.linalg.norm(n, axis=1, keepdims=True)


def _nearest(points: np.ndarray, t: np.ndarray, cell: float) -> np.ndarray:
    """Which of the triangles `t` is nearest to each point: of those that the nearest of many places on them all lie on."""
    from scipy.spatial import cKDTree

    sides = np.linalg.norm(t - np.roll(t, 1, 1), axis=2).max(1)
    cuts = np.ceil(sides / cell).clip(1).astype(int)
    places, whose = [], []
    for n in np.unique(cuts):
        i, j = (v[np.add.outer(np.arange(n), np.arange(n)) < n] for v in np.meshgrid(np.arange(n), np.arange(n), indexing="ij"))
        a, b = (i + 1 / 3) / n, (j + 1 / 3) / n
        of = np.flatnonzero(cuts == n)
        places.append(np.einsum("pk,tkx->tpx", np.stack([1 - a - b, a, b], 1), t[of]).reshape(-1, 3))
        whose.append(np.repeat(of, len(i)))
    whose = np.concatenate(whose)
    near = whose[cKDTree(np.concatenate(places)).query(points, k=min(12, len(whose)))[1].reshape(len(points), -1)]
    far = np.stack([_away(points, t[near[:, k]]) for k in range(near.shape[1])], 1)
    return near[np.arange(len(points)), far.argmin(1)]


def _away(p: np.ndarray, t: np.ndarray) -> np.ndarray:
    """How far each of `p` is from its triangle, squared."""
    n = _normals(t)
    best = ((p - t[:, 0]) * n).sum(1) ** 2
    within = np.ones(len(p), bool)
    edges = np.full(len(p), np.inf)
    for k in range(3):
        a, way = t[:, k], t[:, (k + 1) % 3] - t[:, k]
        within &= (np.cross(way, p - a) * n).sum(1) >= 0
        share = (((p - a) * way).sum(1) / (way * way).sum(1)).clip(0, 1)
        edges = np.minimum(edges, ((p - a - way * share[:, None]) ** 2).sum(1))
    return np.where(within, best, edges)


def _inside(t: np.ndarray, low: np.ndarray, cell: float) -> np.ndarray:
    """Which cells of a grid from `low` on lie inside of the triangles: those that two of three rays, one along each axis, say do."""
    size = tuple(np.ceil(np.ptp(t.reshape(-1, 3), 0) / cell).astype(int).clip(1) + 1)
    votes = np.zeros(size, np.int8)
    for up in range(3):
        a, b = (up + 1) % 3, (up + 2) % 3
        p = (t - low) / cell - .5 - np.array([.00137, .00251, .00193])  # in cells, whose middles are whole numbers but for that
        u, v = p[..., a], p[..., b]
        first = np.stack([np.ceil(u.min(1)), np.ceil(v.min(1))], 1).astype(int).clip(0)
        many = (np.stack([np.floor(u.max(1)), np.floor(v.max(1))], 1).astype(int).clip(max=np.array([size[a], size[b]]) - 1) - first + 1).clip(0)
        count = many.prod(1)
        of = np.repeat(np.arange(len(t)), count)
        nth = np.arange(len(of)) - np.repeat(np.cumsum(count) - count, count)
        x, y = first[of, 0] + nth // many[of, 1].clip(1), first[of, 1] + nth % many[of, 1].clip(1)
        # How much of each corner there is at that place, times twice the area, which has the sign of the way the triangle faces.
        parts = np.stack([(u[of, (k + 1) % 3] - x) * (v[of, (k + 2) % 3] - y) - (u[of, (k + 2) % 3] - x) * (v[of, (k + 1) % 3] - y) for k in range(3)], 1)
        area = parts.sum(1)
        hit = (area != 0) & (parts * np.sign(area)[:, None] >= 0).all(1)
        of, x, y, parts, area = of[hit], x[hit], y[hit], parts[hit], area[hit]
        height = (parts * p[of][..., up]).sum(1) / area
        below = np.ceil(height).astype(int).clip(0, size[up])  # so many middles of that column lie below
        turns = np.zeros((size[a], size[b], size[up] + 1), np.int32)
        np.add.at(turns, (x, y, 0), np.sign(area).astype(int))
        np.add.at(turns, (x, y, below), -np.sign(area).astype(int))
        votes += np.moveaxis(turns.cumsum(2)[..., :-1] != 0, (0, 1, 2), (a, b, up))
    return votes >= 2


__all__ = ["Strands"]
