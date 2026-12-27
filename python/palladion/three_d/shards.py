"""Things that break: `P.Shards`, one thing in many pieces that fit into each other and hold together until something hits them too hard."""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion.core import Group as GroupNode
from palladion.core import Surface, meshes
from palladion.mobject import at_line
from palladion.mobject.collection import Group
from palladion.mobject.copying import copy_node
from palladion.mobject.frame import linear_of, numbers, quaternion_matrix
from palladion.mobject.handle import Mobject
from palladion.mobject.owner import Owner
from palladion.results import kept_by
from palladion.theme.colors import color as _color

from .cloth import Cloth
from .coloring import SurfaceHandle, grid_points, surface_look
from .copies import Copies
from . import shatter as shatterer
from .shatter import _SKIN, shatter
from .solids import _refuse


@dataclass(frozen=True, eq=False)
class Break:
    """What a shard has in common with another: some places of it, in the space that both lie in, which way the shard lies from the other there, and how large it is."""

    other: Shard
    places: np.ndarray
    way: tuple[float, float, float]
    area: float


class Shard(Owner):
    """One piece of a `P.Shards`: a side of what the thing looked like, and its break."""

    breaks: tuple[Break, ...] = ()


class Shards(Group):
    """A thing in pieces that fit into each other: `vase = P.Shards(P.SolidOfRevolution(profile), 60)`, a solid, a mesh or a model that is closed. It stands
    for the thing, looks as it did, and is added in its place. `P.Loose(vase, touches=floor, kind="porcelain")` lets it fall: the pieces hold together until
    something hits them too hard, and then break where they are hit, along their breaks, and go on breaking as they land.

    `count` is about how many pieces. `at=(x, y, z)`, or several places, is where it is hit: there they are small, and larger the further off. `rough`, from 0, breaks
    as flat as a crystal's, to 1, says how crooked they are. `inside` is the colour of the breaks, else the thing's own. `holds` is how fast, in metres a
    second, it may hit something hard before it begins to break: 0 lets it fall apart as soon as it is let go, `P.INF` never; else its kind says it. Another `seed`
    breaks it another way. `shards[0]` is one of the pieces."""

    def __init__(self, thing: Mobject, count: int = 40, *, at=None, rough: float = .5, inside=None, holds: float | None = None, seed: int = 0):
        if not isinstance(thing, Mobject):
            _refuse(f"P.Shards({thing!r}): a solid, a mesh or a model")
        if isinstance(count, bool) or not isinstance(count, (int, np.integer)) or not 2 <= count <= 4000:
            _refuse(f"P.Shards(count={count!r}): how many pieces, a whole number from 2 to 4000")
        if isinstance(rough, bool) or not isinstance(rough, (int, float)) or not 0 <= rough <= 1:
            _refuse(f"P.Shards(rough={rough!r}): from 0, flat breaks, to 1, crooked ones")
        if holds is not None and (isinstance(holds, bool) or not isinstance(holds, (int, float)) or not holds >= 0):
            _refuse(f"P.Shards(holds={holds!r}): metres a second, from 0")
        self.holds = None if holds is None else float(holds)
        what = _What(thing)
        rng = np.random.default_rng((int(seed), 5))
        size = np.ptp(what.points, 0).max()
        seeds, piece = _seeds(what, int(count), _places(at, what), rng)
        cuts = what.points, what.faces, what.corners, seeds, rough * .5 * piece, max(piece / 4, size / 160), int(seed)
        cut = kept_by("shards", cuts, lambda: shatter(*cuts), shatterer.__file__)
        if not cut:
            _refuse(f"P.Shards({thing!r}): there is nothing in it")
        shards = [what.shard(s, inside) for s in cut]
        meets: list[list[Break]] = [[] for _ in cut]
        for k, s in enumerate(cut):
            for other, places, area in s.beside:
                t = s.points[s.of == cut[other].seed]
                way = -np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]).sum(0)  # its breaks look away from it
                way /= max(float(np.linalg.norm(way)), 1e-300)
                meets[k].append(Break(shards[other], places, tuple(way.tolist()), area))
        for shard, breaks in zip(shards, meets, strict=True):
            shard.breaks = tuple(breaks)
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
        self.points, names = some[first], group[which.reshape(-1)].reshape(-1, 3)
        real = (names[:, 0] != names[:, 1]) & (names[:, 1] != names[:, 2]) & (names[:, 2] != names[:, 0])
        self.faces, self.corners = names[real], corners[real]
        n = len(self.points)
        sides = np.concatenate([self.faces[:, [k, (k + 1) % 3]] for k in range(3)])
        there, back = np.sort(sides[:, 0] * n + sides[:, 1]), np.sort(sides[:, 1] * n + sides[:, 0])
        if len(there) != len(back) or (there != back).any():
            _refuse(f"P.Shards({thing!r}): it has a rim and no inside, so there is nothing to break. Give it a thickness: a bowl is a P.SolidOfRevolution of a line with two sides, a pane a thin P.Box")
        t = self.points[self.faces]
        if np.einsum("ij,ij->i", t[:, 0] - self.points[0], np.cross(t[:, 1] - self.points[0], t[:, 2] - self.points[0])).sum() < 0:
            self.faces, self.corners = self.faces[:, ::-1], self.corners[:, ::-1]
            self.turned = True
        else:
            self.turned = False

    def _skin(self, thing, number: int, n: Surface, L: np.ndarray, t: np.ndarray):
        """Of each triangle the corners, and at each: normal 3, uv 2, uv2 2, tangent 4, colour 4, value 1, which surface 1."""
        if n.shape is not None or n.bent is not None:
            raise NotImplementedError(f"P.Shards({thing!r}): its points move by themselves, and pieces are cut of what keeps its shape")
        if n.mesh is None:
            nu, nv = n.samples
            points = grid_points(n) if not any(c.has_time for c in n.components[:3]) else np.zeros((0, 3))
            if len(points) != nu * nv:
                raise NotImplementedError(f"P.Shards({thing!r}): a surface by a formula that changes, or that is nowhere somewhere, is not cut yet")
            i = np.arange(nu * nv).reshape(nu, nv)
            a, b, c, d = i[:-1, :-1].reshape(-1), i[1:, :-1].reshape(-1), i[1:, 1:].reshape(-1), i[:-1, 1:].reshape(-1)
            points, faces, normals, source = meshes.smoothed(points, np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)]).astype(np.uint32), meshes.SMOOTH)
            uvs = np.stack(np.meshgrid(np.linspace(0, 1, nu), np.linspace(0, 1, nv), indexing="ij"), -1).reshape(-1, 2)[source]
            uvs2 = tangents = values = colors = None
        else:
            points, faces, normals = (np.asarray(a) for a in n.mesh)
            points, faces, normals = points.reshape(-1, 3).astype(float), faces.reshape(-1, 3).astype(int), normals.reshape(-1, 3).astype(float)
            uvs, uvs2, tangents, values, colors = (None if a is None else np.asarray(a, float).reshape(len(points), -1) for a in (n.uvs, n.uvs2, n.tangents, n.values, n.colors))
        across = np.linalg.inv(L).T * np.sign(np.linalg.det(L))
        corners = np.zeros((len(faces), 3, 17))
        if len(normals):
            to = normals @ across.T
            corners[..., :3] = (to / np.maximum(np.linalg.norm(to, axis=1, keepdims=True), 1e-300))[faces]
        if tangents is not None:
            tangents = np.concatenate([tangents[:, :3] @ L.T, tangents[:, 3:]], 1)
        for at, a in ((3, uvs), (5, uvs2), (7, tangents), (11, colors), (15, values)):
            if a is not None:
                corners[..., at:at + a.shape[1]] = a[faces]
        corners[..., 16] = number
        if np.linalg.det(L) < 0:
            faces, corners = faces[:, ::-1], corners[:, ::-1]
        return points[faces] @ L.T + t, corners

    def shard(self, s, inside) -> Shard:
        parts, skin = [], s.of == _SKIN
        for k, (node, _, _) in enumerate(self.surfaces):
            of = skin & (np.rint(s.corners[:, 0, 16]) == k)
            if of.any():
                parts.append(self._side(node, s.points[of], s.corners[of]))
        if (~skin).any():
            parts.append(self._break(s.points[~skin], inside))
        shard = Shard(GroupNode(type_name="Shard"), *parts)
        for name in ("translation", "rotation", "angle"):
            v = self.outer.base(name)
            setattr(shard.node, name, tuple(float(x) for x in v) if np.ndim(v) else float(v))
        return shard

    def _side(self, node: Surface, points: np.ndarray, corners: np.ndarray) -> SurfaceHandle:
        """What it has of one of the thing's surfaces, which looks as that does."""
        rows, faces = np.unique(np.concatenate([points + 0., corners], 2).reshape(-1, 20), axis=0, return_inverse=True)
        points, data, faces = rows[:, :3], rows[:, 3:], faces.reshape(-1, 3)
        faces = faces[(faces[:, 0] != faces[:, 1]) & (faces[:, 1] != faces[:, 2]) & (faces[:, 2] != faces[:, 0])].astype(np.uint32)
        flat = node.mesh is not None and not len(node.mesh[2])
        kept, node.mesh = node.mesh, None if node.mesh is None else (np.zeros(0), np.zeros(0, np.uint32), np.zeros(0))  # not copied with it
        own = {name: getattr(node, name) for name in ("uvs", "uvs2", "tangents", "values", "colors")}
        try:
            for name in own:
                setattr(node, name, None)
            new = copy_node(node, {})
        finally:
            node.mesh = kept
            for name, v in own.items():
                setattr(node, name, v)
        new.key = None
        new.mesh = (points.reshape(-1), faces.reshape(-1), np.zeros(0) if flat else (data[:, :3] / np.maximum(np.linalg.norm(data[:, :3], axis=1, keepdims=True), 1e-300)).reshape(-1))
        if node.mesh is None:
            new.components = new.lines = None
            new.uvs = data[:, 3:5].reshape(-1)
        for name, at, width in (("uvs", 3, 2), ("uvs2", 5, 2), ("tangents", 7, 4), ("colors", 11, 0 if own["colors"] is None else np.size(own["colors"]) // (len(kept[0]) // 3)), ("values", 15, 1)):
            if own[name] is not None:
                setattr(new, name, data[:, at:at + width].reshape(-1))
        new.translation, new.rotation, new.angle, new.scale = (0., 0., 0.), (0., 0., 0., 1.), 0., (1., 1., 1.)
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
    area = np.linalg.norm(n, axis=1) / 2
    n /= np.maximum(2 * area[:, None], 1e-300)
    size = float(np.ptp(what.points, 0).max())
    volume = abs(float(np.einsum("ij,ij->i", t[:, 0] - what.points[0], np.cross(t[:, 1] - what.points[0], t[:, 2] - what.points[0])).sum()) / 6)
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
