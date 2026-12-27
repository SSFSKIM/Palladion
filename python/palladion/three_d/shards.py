"""Things that break: `P.Shards`, one thing in many pieces that fit into each other and hold together until something hits them too hard."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import ColorBy, Surface, meshes
from palladion.core import Group as GroupNode
from palladion.core.bakes import Break, Piece
from palladion.mobject import at_line
from palladion.mobject.collection import Group
from palladion.mobject.copying import copy_node
from palladion.mobject.frame import linear_of, numbers, quaternion_matrix
from palladion.mobject.handle import Mobject
from palladion.mobject.owner import Owner
from palladion.results import kept_by
from palladion.theme.colors import color as _color

from . import shatter as shatterer
from .cloth import Cloth
from .coloring import SurfaceHandle, grid_points, surface_look
from .copies import Copies
from .materials import worn_material
from .shatter import _SKIN, Torn, _area, _volume, shatter, solids
from .solids import _refuse


class Shard(Owner):
    """One piece of a `P.Shards`: a side of what the thing looked like, and its break. What it broke from, its node has (`bakes.Piece`)."""

    @property
    def breaks(self) -> tuple[Break, ...]:
        return self.node.piece.breaks


class Shards(Group):
    """A thing in pieces that fit into each other: `vase = P.Shards(P.SolidOfRevolution(profile), 60)`, a solid, a mesh or a model that is closed. It stands
    for the thing, looks as it did, and is added in its place. `P.Loose(vase, touches=floor, kind="porcelain")` lets it fall: the pieces hold together until
    something hits them too hard, and then break where they are hit, along their breaks, and go on breaking as they land.

    `count` is about how many pieces. `at=(x, y, z)`, or several places, is where it is hit: there they are small, and larger the further off. `rough`, from 0, breaks
    as flat as a crystal's, to 1, says how crooked they are. `inside` is the colour of the breaks, else the thing's own. `holds` is how fast, in metres a
    second, it may hit something hard before it begins to break: 0 lets it fall apart as soon as it is let go, `float("inf")` never; else its kind says it. Another `seed`
    breaks it another way. `shards[0]` is one of the pieces, and `shards.copy()` a second such thing."""

    def __init__(self, thing: Mobject, count: int = 40, *, at=None, rough: float = .75, inside=None, holds: float | None = None, seed: int = 0):
        if not isinstance(thing, Mobject):
            _refuse(f"P.Shards({thing!r}): a solid, a mesh or a model")
        if isinstance(count, bool) or not isinstance(count, (int, np.integer)) or not 2 <= count <= 4000:
            _refuse(f"P.Shards(count={count!r}): how many pieces, a whole number from 2 to 4000")
        if isinstance(rough, bool) or not isinstance(rough, (int, float)) or not 0 <= rough <= 1:
            _refuse(f"P.Shards(rough={rough!r}): from 0, flat breaks, to 1, crooked ones")
        if holds is not None and (isinstance(holds, bool) or not isinstance(holds, (int, float)) or not holds >= 0):
            _refuse(f"P.Shards(holds={holds!r}): metres a second, from 0")
        what = _What(thing)
        rng = np.random.default_rng((int(seed), 5))
        size = np.ptp(what.points, 0).max()
        seeds, piece = _seeds(what, int(count), _places(at, what), rng)
        cuts = what.points, what.faces, what.corners, seeds, float(rough), max(piece / 4, size / 160), int(seed), what.part

        def cut():
            return [(s.points, s.corners, s.of, s.seed, s.beside) for s in shatter(*cuts)]

        try:
            cut = [shatterer.Shard(*s) for s in kept_by("shards", cuts, cut, shatterer.__file__)]
        except Torn as e:
            _refuse(f"P.Shards({thing!r}): it can't be cut into pieces that fit: {e}. Its skin may go through itself somewhere: mend it there, or try another seed= or count=")
        shards = [what.shard(s, inside) for s in cut]
        breaks: list[list[Break]] = [[] for _ in cut]
        beside: list[list] = [[] for _ in cut]
        for k, s in enumerate(cut):
            for other, places, area in s.beside:
                t = s.points[s.of == cut[other].seed]
                way = -np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]).sum(0)  # its breaks look away from it
                way /= max(float(np.linalg.norm(way)), 1e-300)
                breaks[k].append(Break(shards[other].node, places, tuple(way.tolist()), area))
                beside[k].append(shards[other].node)
                beside[other].append(shards[k].node)
        for shard, of, by in zip(shards, breaks, beside, strict=True):
            shard.node.piece = Piece(tuple(of), tuple(by), None if holds is None else float(holds))
        super().__init__(*shards)


class _What:
    """A thing's surfaces as one skin of triangles, as large as it is, in the space that its turn and its place then put where it stands."""

    def __init__(self, thing: Mobject):
        node = thing.node
        if node is None:
            _refuse(f"P.Shards({thing!r}): one thing. Of a group, make each member's own, `[P.Shards(m) for m in group]`")
        if isinstance(thing, (Cloth, Copies)):
            _refuse(f"P.Shards({thing!r}): a solid, a mesh or a model")
        if node.parent is not None or (at_line.script() is not None and at_line.script().holds(thing) is not None):
            _refuse(f"P.Shards({thing!r}): it is in the scene already. Add the shards in its place")
        self.surfaces, self.outer = [], node
        self.blank, self.has = [], []  # of each surface, a copy without its mesh, and where what goes with its points stands beside them
        stack = [(node, np.eye(3), np.zeros(3))]
        while stack:
            n, L, t = stack.pop()
            if any(n.clips(p) for p in ("translation", "rotation", "angle", "scale", "skew")) or not numbers(n):
                raise NotImplementedError(f"P.Shards({thing!r}): it is moved, turned or sized by a play or by a value, and pieces are cut of what stands still. Cut it first, and move the shards")
            if any(float(v) for v in n.base("skew")):
                raise NotImplementedError(f"P.Shards({thing!r}): it is skewed, which is not done yet")
            own = linear_of(n).astype(float)
            if n is node:  # its turn stays its own, and its size goes into the points
                q, a = [float(v) for v in n.base("rotation")], float(n.base("angle"))
                turn = quaternion_matrix(q) @ np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
                L, t = turn.T @ own, np.zeros(3)
            else:
                L, t = L @ own, t + L @ np.array([float(v) for v in n.base("translation")])
            if isinstance(n, Surface):
                self.surfaces.append((n, L, t))
            stack += [(c, L, t) for c in reversed(n.children)]
        if not self.surfaces:
            _refuse(f"P.Shards({thing!r}): it is no solid. What is drawn flat breaks as a P.Extrusion of it")
        parts = [self._skin(thing, k, *s) for k, s in enumerate(self.surfaces)]
        points, corners = (np.concatenate([p[i] for p in parts]) for i in (0, 1))
        flat = points.reshape(-1, 3)
        # Places that differ by a rounding are one, as where a side begins again after a whole turn.
        far = float(np.ptp(flat, 0).max())
        if not far > 0:
            _refuse(f"P.Shards({thing!r}): it has no size")
        from scipy.sparse import coo_matrix
        from scipy.sparse.csgraph import connected_components
        from scipy.spatial import cKDTree

        some, which = np.unique(flat + 0., axis=0, return_inverse=True)
        near = cKDTree(some).query_pairs(1e-6 * far, output_type="ndarray")
        _, group = connected_components(coo_matrix((np.ones(len(near)), (near[:, 0], near[:, 1])), (len(some), len(some))), directed=False)
        _, first = np.unique(group, return_index=True)
        self.points, names = some[first], group[which.reshape(-1)].reshape(-1, 3).astype(np.int64)
        real = (names[:, 0] != names[:, 1]) & (names[:, 1] != names[:, 2]) & (names[:, 2] != names[:, 0])
        self.faces, self.corners = names[real], corners[real]
        n = len(self.points)
        sides = np.concatenate([self.faces[:, [k, (k + 1) % 3]] for k in range(3)])
        there, back = np.sort(sides[:, 0] * n + sides[:, 1]), np.sort(sides[:, 1] * n + sides[:, 0])
        if len(there) != len(back) or (there != back).any():
            _refuse(f"P.Shards({thing!r}): it has a rim and no inside, so there is nothing to break. Give it a thickness: a bowl is a P.SolidOfRevolution of a line with two sides, a pane a thin P.Box")
        stays, turn, self.part, sheet = solids(self.points, self.faces)
        if sheet.any():
            _refuse(f"P.Shards({thing!r}): {'a part of it' if not sheet.all() else 'it'} is a sheet with two sides and nothing between them. Give it a thickness")
        self.faces[turn], self.corners[turn] = self.faces[turn, ::-1], self.corners[turn, ::-1]
        self.corners[turn, :, :3] *= -1  # and what is round looks out too,
        self.corners[turn, :, 10] *= -1  # with its picture the same way round
        self.faces, self.corners, self.part = self.faces[stays], self.corners[stays], self.part[stays]

    def _skin(self, thing, number: int, n: Surface, L: np.ndarray, t: np.ndarray):
        """Of each triangle the corners, and at each: normal 3, uv 2, uv2 2, tangent 4, colour 4, value 1, which surface 1."""
        if n.shape is not None or n.bent is not None:
            raise NotImplementedError(f"P.Shards({thing!r}): its points move by themselves, and pieces are cut of what keeps its shape")
        if n.lines is not None:
            _refuse(f"P.Shards({thing!r}): the thin lines on it go by its own u and v, which pieces have none of. Make it with lines=False")
        from palladion.shader.effects import PaintedMaterial, reads_of_its_point

        if (material := worn_material(n)) is not None and not isinstance(material, PaintedMaterial) and (np.abs(L - np.eye(3)).max() > 1e-9 or np.abs(t).max() > 1e-9) and reads_of_its_point(material, "own[XY]?"):
            _refuse(f"P.Shards({thing!r}): its material {material.node.type_of!r} draws by the place on the thing itself, at.own, and that is another on pieces of a thing that has been "
                    "sized or put together. Make it of its size, a P.Mesh, or have the shader go by at.uv")
        color_by, uvs2, tangents, colors = n.color_by, None, None, None
        if n.mesh is None:
            nu, nv = n.samples
            points = grid_points(n) if not any(c.has_time for c in n.components[:3]) else np.zeros((0, 3))
            if len(points) != nu * nv:
                raise NotImplementedError(f"P.Shards({thing!r}): a surface by a formula that changes, or that is nowhere somewhere, is not cut yet")
            i = np.arange(nu * nv).reshape(nu, nv)
            a, b, c, d = i[:-1, :-1].reshape(-1), i[1:, :-1].reshape(-1), i[1:, 1:].reshape(-1), i[:-1, 1:].reshape(-1)
            places, values = points, None
            if color_by is not None and color_by.value == "formula":
                values = grid_points(n, n.components[3:] * 3)[:, :1] if not n.components[3].has_time else ()
                if len(values) != len(points):
                    _refuse(f"P.Shards({thing!r}): the number that colours it, color_by=, changes as the scene plays, or is none somewhere, and what a piece's skin shows stays. Give it "
                            "a number that keeps, or one color=")
            points, faces, normals, source = meshes.smoothed(points, np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)]).astype(np.uint32), meshes.SMOOTH)
            uvs = np.stack(np.meshgrid(np.linspace(0, 1, nu), np.linspace(0, 1, nv), indexing="ij"), -1).reshape(-1, 2)[source]
            values = None if values is None else values[source]
        else:
            points, faces, normals = (np.asarray(a) for a in n.mesh)
            points, faces, normals = points.reshape(-1, 3).astype(float), faces.reshape(-1, 3).astype(int), normals.reshape(-1, 3).astype(float)
            uvs, uvs2, tangents, values, colors = (None if a is None else np.asarray(a, float).reshape(len(points), -1) for a in (n.uvs, n.uvs2, n.tangents, n.values, n.colors))
            places = points
        if color_by is not None:  # by the number that it has on the whole, and what the colours run over there
            low, high = color_by.range or _runs_over(n, places, values)
            color_by = ColorBy("vertex", color_by.stops, (low, high))
            if n.color_by.value in ("x", "y", "z"):
                values = points[:, ["xyz".index(n.color_by.value)]]
        flat = not len(normals)
        lean = next((m.uv_set for m in n.maps if m.kind == "normal"), None)
        if lean is not None and tangents is None and (uvs, uvs2)[lean] is not None:
            made = meshes.with_tangents((points.reshape(-1), faces.reshape(-1), normals.reshape(-1)), (uvs, uvs2, None, values, colors), lean)
            points, faces = made[0].reshape(-1, 3), made[1].reshape(-1, 3).astype(int)
            normals, (uvs, uvs2, tangents, values, colors) = made[2].reshape(-1, 3), (None if a is None else a.reshape(len(points), -1) for a in made[3:])
        mirrored = np.linalg.det(L) < 0
        corners, has = np.zeros((len(faces), 3, 17)), {}
        if not flat:
            corners[..., :3] = _unit(normals @ np.linalg.inv(L))[faces]
        if tangents is not None:
            tangents = np.concatenate([_unit(tangents[:, :3] @ L.T), tangents[:, 3:] * (-1 if mirrored else 1)], 1)
        for name, at, a in (("uvs", 3, uvs), ("uvs2", 5, uvs2), ("tangents", 7, tangents), ("colors", 11, colors), ("values", 15, values)):
            if a is not None:
                corners[..., at:at + a.shape[1]] = a[faces]
                has[name] = slice(at, at + a.shape[1])
        corners[..., 16] = number
        if mirrored:
            faces, corners = faces[:, ::-1], corners[:, ::-1]
        self.has.append((flat, has))
        self.blank.append(_blank(n, color_by))
        return points[faces] @ L.T + t, corners

    def shard(self, s, inside) -> Shard:
        parts, skin = [], s.of == _SKIN
        for k in range(len(self.surfaces)):
            of = skin & (np.rint(s.corners[:, 0, 16]) == k)
            if of.any():
                parts.append(self._side(k, s.points[of], s.corners[of]))
        if (~skin).any():
            parts.append(self._break(s.points[~skin], inside))
        shard = Shard(GroupNode(type_name="Shard"), *parts)
        for name in ("translation", "rotation", "angle"):
            v = self.outer.base(name)
            setattr(shard.node, name, tuple(float(x) for x in v) if np.ndim(v) else float(v))
        return shard

    def _side(self, k: int, points: np.ndarray, corners: np.ndarray) -> SurfaceHandle:
        """What it has of one of the thing's surfaces, which looks as that does."""
        rows, faces = np.unique(np.concatenate([points + 0., corners], 2).reshape(-1, 20), axis=0, return_inverse=True)
        points, data, faces = rows[:, :3], rows[:, 3:], faces.reshape(-1, 3)
        faces = faces[(faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 2] != faces[:, 0])].astype(np.uint32)
        new, (flat, has) = copy_node(self.blank[k], {}), self.has[k]
        new.mesh = (points.reshape(-1), faces.reshape(-1), np.zeros(0) if flat else _unit(data[:, :3]).reshape(-1))
        data[:, 7:10] = _unit(data[:, 7:10])
        for name, at in has.items():
            setattr(new, name, data[:, at].reshape(-1))
        return SurfaceHandle(new)

    def _break(self, points: np.ndarray, inside) -> SurfaceHandle:
        some, faces = np.unique(points.reshape(-1, 3) + 0., axis=0, return_inverse=True)
        faces = faces.reshape(-1, 3)
        node = Surface(positions=some, indices=faces[(faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 2] != faces[:, 0])], normals="smooth", crease=math.radians(50), closed=True, type_name="Break")
        of = self.surfaces[0][0]
        look = {name: v for name in ("metalness", "roughness") if isinstance(v := of.base(name), (int, float))}
        look["roughness"] = max(look.get("roughness", .5), .6)
        surface_look(node, "P.Shards", material=None, color=None if inside is None else _color(inside), default="#cccccc", **look)
        if inside is None:
            node.base_color = of.base("base_color")
        node.opacity = of.base("opacity")
        node.casts_shadows, node.double_sided = of.casts_shadows, of.double_sided
        return SurfaceHandle(node)


def _unit(v: np.ndarray) -> np.ndarray:
    return v / np.maximum(np.sqrt((v * v).sum(1, keepdims=True)), 1e-300)


def _blank(n: Surface, color_by: ColorBy | None) -> Surface:
    """A copy of a surface that has all of its look and nothing of its shape."""
    own = ("mesh", "uvs", "uvs2", "tangents", "values", "colors")
    kept = {name: getattr(n, name) for name in own}
    try:
        for name in own:
            setattr(n, name, None)
        new = copy_node(n, {})
    finally:
        for name, v in kept.items():
            setattr(n, name, v)
    new.key, new.color_by, new.closed_box = None, color_by, ()
    if kept["mesh"] is None:
        new.components = None
    new.translation, new.rotation, new.angle, new.scale = (0., 0., 0.), (0., 0., 0., 1.), 0., (1., 1., 1.)
    return new


def _runs_over(n: Surface, points: np.ndarray, values: np.ndarray | None) -> tuple[float, float]:
    """What the two ends of its colours mean where nobody says: as the engine finds it of the whole (cpp/eval/src/color_range.cpp), the numbers below and
    above which three hundredths of it lie."""
    of = {"x": 0, "y": 1, "z": 2}.get(n.color_by.value)
    if n.mesh is not None:
        numbers, weigh = (values if of is None else points), np.ones(len(points))
    else:
        from palladion.layout.ink import _Over

        parts = n.components[3:] if of is None else n.components[:3]
        u, v = (a.reshape(-1) for a in np.meshgrid(*(np.linspace(*r, min(k, 33)) for r, k in zip((n.u_range, n.v_range), n.samples, strict=True))))
        at = lambda parts, u, v: np.stack([np.broadcast_to(np.asarray(_Over([u, v], {}).value(c, None), float), u.shape) for c in parts], 1)  # noqa: E731
        h, k = (1e-6 * (r[1] - r[0]) for r in (n.u_range, n.v_range))
        with np.errstate(all="ignore"):
            numbers = at(parts, u, v)
            weigh = np.linalg.norm(np.cross(at(n.components[:3], u + h, v) - at(n.components[:3], u - h, v), at(n.components[:3], u, v + k) - at(n.components[:3], u, v - k)), axis=1)
        weigh = np.where(np.isfinite(weigh), weigh, 0)
        if not weigh.sum() > 0:
            weigh = np.ones(len(numbers))
    ends = []
    for a in numbers.T:
        order = np.argsort(a, kind="stable")
        a, w = a[order], weigh[order]
        low, high = a[min(np.searchsorted(np.cumsum(w), .03 * w.sum()), len(a) - 1)], a[::-1][min(np.searchsorted(np.cumsum(w[::-1]), .03 * w.sum()), len(a) - 1)]
        ends.append((low, high) if low < high else (a[0], a[-1]))
    low, high = ends[of or 0]
    if not high - low > 2.**-20 * np.abs(ends).max():
        low = high = low + (high - low) / 2
    return float(low), float(high)


def _places(at, what: _What) -> np.ndarray:
    """Where it is hit, in the space that it is cut in."""
    if at is None:
        return np.zeros((0, 3))
    try:
        p = np.atleast_2d(np.asarray(at, float))
    except (TypeError, ValueError):
        p = np.zeros((0, 0))
    if p.ndim != 2 or p.shape[1] != 3 or not np.isfinite(p).all():
        _refuse(f"P.Shards(at={at!r}): a place, x, y, z, or a list of them")
    n = what.outer
    a = float(n.base("angle"))
    turn = quaternion_matrix([float(v) for v in n.base("rotation")]) @ np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])
    return (p - np.array([float(v) for v in n.base("translation")])) @ turn


def _seeds(what: _What, count: int, at: np.ndarray, rng) -> tuple[np.ndarray, float]:
    """Where the pieces lie, evenly through what there is of it, or the denser the nearer to `at`; and how large a piece is about."""
    t = what.points[what.faces]
    n = np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0])
    area = _area(t)
    n /= np.maximum(2 * area[:, None], 1e-300)
    size = float(np.ptp(what.points, 0).max())
    volume = _volume(t)
    # From places of its skin straight inward to where it comes out again: as much of it lies there as that is far.
    many = max(600, 8 * count)
    pick = np.searchsorted(np.cumsum(area) / area.sum(), rng.random(many))
    pick = np.minimum(pick, len(t) - 1)
    u, v = np.sqrt(rng.random(many)), rng.random(many)
    p = t[pick, 0] * (1 - u)[:, None] + t[pick, 1] * (u * (1 - v))[:, None] + t[pick, 2] * (u * v)[:, None]
    way = -n[pick]
    deep = np.full(many, np.inf)
    e1, e2 = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]
    step = max(1, int(1e6 // len(t)))
    for k in range(0, many, step):
        o, d = p[k:k + step], way[k:k + step]
        for c in range(0, len(t), 200_000):
            T0, E1, E2 = t[c:c + 200_000, 0], e1[c:c + 200_000], e2[c:c + 200_000]
            h = np.cross(d[:, None], E2[None])
            det = (h * E1[None]).sum(2)
            with np.errstate(divide="ignore", invalid="ignore"):
                s = o[:, None] - T0[None]
                a = (s * h).sum(2) / det
                q = np.cross(s, E1[None])
                b = (d[:, None] * q).sum(2) / det
                far = (q * E2[None]).sum(2) / det
                hit = (np.abs(det) > 1e-300) & (a >= 0) & (b >= 0) & (a + b <= 1) & (far > 1e-7 * size)
            deep[k:k + step] = np.minimum(deep[k:k + step], np.where(hit, far, np.inf).min(1))
    deep[~np.isfinite(deep)] = 0
    p = p + way * (deep * rng.random(many))[:, None]
    thin = volume / (area.sum() / 2)  # how thick it is
    piece = max(volume / count, 1e-300) ** (1 / 3)
    if piece > thin:  # a wall: its pieces are as thick as it
        piece = math.sqrt(area.sum() / 2 / count)
    if not (total := float(deep.sum())) > 0:
        _refuse("P.Shards: there is nothing in it")
    order = rng.choice(many, many, p=deep / total)
    p = p[np.unique(order, return_index=True)[0]] if len(np.unique(order)) >= 4 * count else p
    grain = np.ones(len(p))  # how far apart they are to be there, beside the others
    if len(at):
        far = np.sqrt(((p[:, None] - at[None]) ** 2).sum(2)).min(1)
        grain = .12 + far / (.6 * size)
    out = [int(rng.integers(len(p))) if not len(at) else int(np.argmin(grain))]
    near = np.linalg.norm(p - p[out[0]], axis=1)
    loose = rng.uniform(.6, 1, len(p))  # no two alike
    while len(out) < min(count, len(p)):
        out.append(int(np.argmax(near / grain * loose)))
        near = np.minimum(near, np.linalg.norm(p - p[out[-1]], axis=1))
    return p[out], piece


__all__ = ["Shards"]
