"""`P.Rows.on(thing, count)`: a table whose rows lie on a thing and stay on it as it moves (C5;
docs/doperpowers/specs/2026-12-26-rows-on-a-surface.md).

A row is a place on a triangle, chosen once from the thing as it stands at the line that makes the rows. From then on where it is
is a formula: the place in the space of its part, and where that part is at each moment. Nothing of it is baked."""

from __future__ import annotations

import math
from fractions import Fraction
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core import PLACING, Copies, Surface, shapes
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import call_site
from palladion.ir import builder
from palladion.mobject import at_line
from palladion.mobject.bending import _cross, _dot
from palladion.mobject.frame import add, inverse, mul, standing, world_linear
from palladion.mobject.values import as_point, fold, is_expr, point
from palladion.rows import Row, Rows, chances, of_a_row
from palladion.theme.colors import LiveColor

from .images import encoded, picture_at, seen_at

_MOST_PARTS = 64  # that move each by itself
_TRIES = 64  # candidates a row, before a count is said not to fit
_GIVEN = ("uv", "value", "color", "chance", "grown", "size", "part", "own", "inside", "inside_by")
_OURS = {"place": "place on it", "turn": "turn on it", "normal": "normal on it"}


def _refuse(code: str, message: str, fix: str | None = None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError(code, message, *call_site(), fix=fix)


class _Part(NamedTuple):
    """A surface of the thing as triangles, corner by corner, in its own space."""

    node: Surface
    stands: np.ndarray  # 4 x 4, in the scene at this line
    corners: np.ndarray  # n x 3 x 3
    normals: np.ndarray
    uvs: np.ndarray | None  # n x 3 x 2: a formula's are its u and v
    lay: np.ndarray | None  # n x 3 x 2: the square on which its colour's picture lies, where it has one
    values: np.ndarray | None  # n x 3
    colors: np.ndarray  # n x 3 x 3, linear
    member: int  # which of the thing's own it belongs to
    numbers: np.ndarray | None  # n x 3 x how many: a simulation's
    round: bool  # whether its triangles stand for a round thing, which more of them come nearer to (`roundness.py`)
    worn: object = None  # its colour's picture (SurfaceMap)
    keeps: bool = False  # its form: rows within it go along with it whole, whatever it is made by
    under: tuple = ()  # where in the thing it is: which of its own, which of that one's, and so on
    closes: tuple = (False, False)  # whether its u and its v come round to where they began

    @property
    def formula(self) -> bool:
        return not self.keeps and self.node.mesh is None


# -- the thing as it stands ------------------------------------------------------------------------------
def parts_of(thing, who: str, what: str = "rows", most: int = _MOST_PARTS, code: str = "ROWS_ON_INVALID") -> list[_Part]:
    """The surfaces of `thing`, as it stands at this line. `who` asks, for `what` that lies on it, and is refused under `code`."""
    from .copies import Copies as Copied

    out, state = [], at_line.script()
    of = {id(h): k for k, m in enumerate(thing.submobjects) for h in m.get_family()}
    handled, under = {id(h.node) for h in thing.get_family()}, _paths(thing)
    for h in thing.get_family():
        if isinstance(h, Copied):
            _refuse("NOT_DRAWN_YET", f"{who}: it holds copies, and {what} don't lie on copies yet.", "Name what else is in it.")
        node = (h if state is None else state.state(h)).node
        for n, real in _surfaces(node, h.node, handled):
            if (part := _part(who, n, real, of.get(id(h), 0), code)) is not None:
                out.append(part._replace(under=under[id(h)], closes=getattr(h, "_closes", part.closes) if real is h.node else part.closes))
    if not out:
        _refuse(code, f"{who}: it has no surface to lie on: a solid, a mesh, a model, a formula's surface, or a "
                "group of them.")
    if len(out) > most:
        _refuse("NOT_DRAWN_YET", f"{who}: it has {len(out)} parts, each of which may move by itself, and {what} lie on "
                f"{most} at the most yet.", "Name the part they are to lie on, or make one mesh of it.")
    return out


def _paths(thing, path: tuple = ()) -> dict:
    """Where in `thing` each of its family is, by its id."""
    out = {id(thing): path}
    for k, m in enumerate(thing.submobjects):
        out = _paths(m, (*path, k)) | out
    return out


def _surfaces(node, real, handled: set) -> list:
    """The surfaces of a handle's own node and of the core's nodes under it that no handle has: as they stand at this line, and the
    film's."""
    if real is None:
        return []
    out = [(node, real)] if isinstance(real, Surface) and not getattr(real, "casts", None) else []
    if len(node.children) == len(real.children):
        for n, r in zip(node.children, real.children, strict=True):
            if id(r) not in handled:
                out += _surfaces(n, r, handled)
    return out


def _part(who: str, node: Surface, real: Surface, member: int, code: str) -> _Part | None:
    from palladion.flow import start

    stands = np.vstack([start.stands(node), (0, 0, 0, 1)])
    if not np.isfinite(stands).all():
        _refuse("NOT_DRAWN_YET", f"{who}: where it stands at this line follows a value that is known only as the film plays, so its "
                "sizes are not known here.", "Say it before it is given that place, to which it then goes along.")
    colors, numbers, worn = None, None, _picture(node)
    if node.mesh is None:
        found = _of_formula(node)
        if found is None:
            _refuse(code, f"{who}: the shape of {node.type_name} at this line is known only as the film plays.")
        corners, normals, uvs = found
        (u0, u1), (v0, v1) = node.u_range, node.v_range
        lay, values = (uvs - (u0, v0)) / ((u1 - u0) or 1, (v1 - v0) or 1), None
    else:
        points, tri = node.mesh[0].reshape(-1, 3), node.mesh[1].reshape(-1, 3)
        if node.shape is None:
            corners, normals = points[tri], node.mesh[2].reshape(-1, 3)[tri] if node.mesh[2].size else None
        elif (found := _then(node)) is None:
            _refuse(code, f"{who}: how far along its samples it is at this line is known only as the film plays.")
        else:
            corners, normals, numbers = found
        uvs, lay = (None if a is None else a.reshape(-1, 2)[tri] for a in (node.uvs, node.uvs2 if worn is not None and worn.uv_set else node.uvs))
        values = None if node.values is None or not node.values.size else node.values.reshape(-1)[tri]  # none: its samples have them
        colors = None if node.colors is None else node.colors.reshape(len(points), -1)[tri][..., :3]
    if not len(corners):
        return None
    flat = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    if normals is None:
        normals = np.repeat(flat[:, None], 3, 1)
    if colors is None:
        base = start.starts(node.base("base_color"))
        colors = np.broadcast_to(np.ones(3) if base is None else np.array(base), (len(corners), 3, 3))
    return _Part(real, stands, corners, normals, uvs, None if worn is None else lay, values, colors, member, numbers,
                 node.rounder is not None and node.values is None and node.colors is None, worn=worn)


def _picture(node: Surface):
    """The map that gives it its colour, or None."""
    return next((m for m in node.maps if m.kind == "color"), None)


def _over(values, params: list) -> np.ndarray | None:
    """Expressions of param(0), param(1), ... at arrays of them, a row for each place, as things stand at this line."""
    from palladion.flow.start import starts

    got = starts(values, params)
    return None if got is None else np.stack([np.broadcast_to(v, params[0].shape) for v in got], 1)


def _then(node: Surface) -> tuple | None:
    """A mesh by samples as it is at this line: its corners, their normals and the numbers there."""
    from palladion.flow.start import starts

    shape = node.shape
    if (time := starts((node.read("sample_time"),))) is None or not np.isfinite(time[0]):
        return None
    along = min(max(float(time[0]) * FLICKS_PER_SECOND / shape.step, 0.0), len(shape.samples) - 1.0)
    k = min(int(along), max(len(shape.samples) - 2, 0))
    c, s = shape.constant, along - k
    tri, ends = c.vertices[c.indices], [shapes.moment(m) for m in shape.samples[k: k + 2]]
    a, b = ends[0], ends[-1]
    mixed = lambda p, q: p * (1 - s) + q * s  # noqa: E731
    at = mixed(a["place"].astype(float), b["place"])
    if shape.carried and "speed" in a:  # along the curve that the speeds at both ends give
        second = shape.step / FLICKS_PER_SECOND
        go = b["place"].astype(float) - a["place"]
        at = at + s * (1 - s) * ((1 - s) * (a["speed"] * second - go) - s * (b["speed"] * second - go))
    return at[tri], mixed(_corner_normals(c, a), _corner_normals(c, b)), mixed(a["values"], b["values"])[tri] if "values" in a else None


def _corner_normals(c: shapes.Constant, moment: dict) -> np.ndarray:
    """The normals at the corners of a mesh by samples at one of its moments."""
    tri = c.vertices[c.indices]
    if "normal" in moment:
        return moment["normal"][tri]
    name = (np.arange(len(c.vertices)) if c.shares is None else c.shares)[c.indices]  # whose normals are one
    q = moment["place"].astype(np.float64)[tri]
    each = np.repeat(np.cross(q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]), 3, 0)
    n = np.stack([np.bincount(name.reshape(-1), each[:, k], len(c.vertices)) for k in range(3)], 1)
    return (n / np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-300))[name]


def _slopes(components) -> tuple:
    """How a formula's place changes along u, and along v."""
    from palladion.plot._derivative import derivative

    c, swap = tuple(components[:3]), {0: X.param(1), 1: X.param(0)}
    try:
        return tuple(derivative(c)), X.substitute(tuple(derivative(X.substitute(c, swap))), swap)
    except NotImplementedError:
        h, out = 1e-3, []
        for k in (0, 1):
            a, b = (X.substitute(c, {k: X.param(k) + s}) for s in (h, -h))
            out.append(tuple((p - q) / (2 * h) for p, q in zip(a, b, strict=True)))
        return tuple(out)


def _of_formula(node: Surface) -> tuple | None:
    nu, nv = node.samples
    u, v = np.repeat(np.linspace(*node.u_range, nu), nv), np.tile(np.linspace(*node.v_range, nv), nu)
    p = _over(node.components[:3], [u, v])
    slopes = _slopes(node.components)
    a, b = (_over(s, [u, v]) for s in slopes)
    if p is None or a is None or b is None:
        return None
    from .shapes import lattice

    n = np.cross(a, b)
    tri = lattice(nu, nv)
    corners = p[tri]
    flat = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    good = np.isfinite(corners).all((1, 2)) & (np.linalg.norm(flat, axis=1) > 0)
    tri = tri[good]
    n = np.where(np.isfinite(n).all(1, keepdims=True), n, 0.0)
    return p[tri], n[tri], np.stack([u, v], 1)[tri]


def in_scene(parts: list[_Part]) -> tuple[np.ndarray, np.ndarray]:
    """Their triangles, n x 3 x 3, and the normals at the corners, of any length."""
    return (np.concatenate([p.corners @ p.stands[:3, :3].T + p.stands[:3, 3] for p in parts]),
            np.concatenate([p.normals @ np.array(_cofactors(p.stands[:3, :3])) for p in parts]))


# -- the deal --------------------------------------------------------------------------------------------
class _Dealt(NamedTuple):
    part: np.ndarray
    triangle: np.ndarray  # among all of them; below 0 of what lies within a thing and not on it, by the body
    shares: np.ndarray  # n x 3
    place: np.ndarray  # in the scene at this line
    normal: np.ndarray
    chance: np.ndarray  # n x 2: the row's own number, and its turn


class _Deal:
    """Candidates one after another, each from the seed and its number alone."""

    def __init__(self, parts: list[_Part], seed: int):
        self.random, self.parts = np.random.Generator(np.random.PCG64(seed)), parts
        (self.corners, self.normals), self.part = in_scene(parts), np.repeat(np.arange(len(parts)), [len(p.corners) for p in parts])
        area = np.linalg.norm(np.cross(self.corners[:, 1] - self.corners[:, 0], self.corners[:, 2] - self.corners[:, 0]), axis=1) / 2
        self.ends, self.area = np.cumsum(area), float(area.sum())

    def more(self, n: int) -> _Dealt:
        r = self.random.random((n, 5))
        t = np.minimum(np.searchsorted(self.ends, r[:, 0] * self.area, "right"), len(self.ends) - 1)
        s = np.sqrt(r[:, 1])
        shares = np.stack([1 - s, s * (1 - r[:, 2]), s * r[:, 2]], 1)
        return self.laid(t, shares, r[:, 3:])

    def laid(self, t: np.ndarray, shares: np.ndarray, chance: np.ndarray) -> _Dealt:
        """Those at the shares of the corners of the triangles `t`."""
        normal = np.einsum("ni,nij->nj", shares, self.normals[t])
        long = np.linalg.norm(normal, axis=1, keepdims=True)
        place, own = np.zeros((len(t), 3)), _own_places(self.parts, self.part[t], t, shares)
        for k, p in enumerate(self.parts):
            mine = self.part[t] == k
            place[mine] = own[mine] @ p.stands[:3, :3].T + p.stands[:3, 3]
        return _Dealt(self.part[t], t, shares, place, normal / np.where(long > 0, long, 1), chance)


def _own_places(parts: list[_Part], part: np.ndarray, triangle: np.ndarray, shares: np.ndarray) -> np.ndarray:
    """Where places are in the own space of the surface that each is on. Of a round thing on that itself, which its triangles come
    nearer to where it is made again with more: half way from the triangle to where the planes at its corners lie, by their shares,
    which is the surface that is curved as its normals say."""
    first, own = np.cumsum([0] + [len(p.corners) for p in parts]), np.zeros((len(part), 3))
    for k, p in enumerate(parts):
        mine = part == k
        s, c = shares[mine], p.corners[triangle[mine] - first[k]]
        at = np.einsum("ni,nij->nj", s, c)
        if p.round:
            n = p.normals[triangle[mine] - first[k]]
            at = at + np.einsum("ni,ni,nij->nj", s, np.einsum("nij,nij->ni", c - at[:, None], n), n) / 2
        own[mine] = at
    return own


class _Fill:
    """Candidates within closed things, by their volume, each from the seed and its number alone.

    A place on a skin, by the area that lines of one direction see, a step from there into the body along such a line, and from there on
    even paces for as long as the line stays in it: so every place within is as likely, however thin or bent the body is."""

    def __init__(self, thing, parts: list[_Part], seed: int):
        self.random, self.parts, self.thing = np.random.Generator(np.random.PCG64(seed)), parts, thing
        self.skin, self.body, part = _bodies(thing, parts)
        self.bodies = int(self.body[-1]) + 1
        self.first, has = part[np.unique(self.body, return_index=True)[1]], np.unique(self.body * len(parts) + part) // len(parts)
        self.several = np.flatnonzero(np.bincount(has) > 1)
        self.of_part, self.walls = part, _Walls(self.skin, self.body, self.bodies)
        q = self.walls.skin
        seen = abs(_turning(q[:, 0, 1:], q[:, 1, 1:], q[:, 2, 1:]))
        self.pace = self._paces(seen)
        self.ends = np.cumsum(seen * self.pace[self.body])
        self.area = float(self.ends[-1])  # above 0 where there is anything to be within
        self.tried, self.found = 3, 1

    def _paces(self, seen: np.ndarray) -> np.ndarray:
        """A pace for each body, so long that what a line goes through seldom holds two rows, and not so long that hardly one in 64 lines
        brings one; 0 for a body that is flat."""
        r, ends = np.random.Generator(np.random.PCG64(7)), np.cumsum(seen)
        low, high = (np.r_[0, ends][np.searchsorted(self.body, np.arange(self.bodies), side)][:, None] for side in ("left", "right"))
        each = max(16, min(4096, (1 << 18) // self.bodies))
        t = np.minimum(np.searchsorted(ends, (low + r.random((self.bodies, each)) * (high - low)).ravel(), "right"), len(ends) - 1)
        t = np.clip(t, *(np.repeat(np.searchsorted(self.body, np.arange(self.bodies), side) - off, each) for side, off in (("left", 0), ("right", 1))))
        long = np.concatenate([self._way_in(some, self._on(some, r.random((len(some), 2))))[1] for some in np.array_split(t, len(t) // _LINES + 1)]).reshape(self.bodies, each)
        size = (self.walls.triangles.high - self.walls.triangles.low).max(1)
        mean, most = long.mean(1), long.max(1)
        with np.errstate(all="ignore"):
            return np.where(most > 1e-9 * size, np.minimum(np.minimum(2 * (long ** 2).mean(1) / mean, 64 * mean), most), 0)

    def _on(self, t, r) -> np.ndarray:
        """Places on triangles, as the lines have them, by two numbers each."""
        s = np.sqrt(r[:, 0])
        return np.einsum("ni,nij->nj", np.stack([1 - s, s * (1 - r[:, 1]), s * r[:, 1]], 1), self.walls.skin[t])

    def _way_in(self, t, p) -> tuple:
        """From places on triangles: whether their body lies further on along the line, and how long the line stays in it."""
        i, to, x = self.walls.through(p)
        mine, beyond = (self.body[to] == self.body[t[i]]) & (to != t[i]), (x > p[i, 0]) | (x == p[i, 0]) & (to > t[i])
        on = np.bincount(i[mine & beyond], minlength=len(t)) % 2 == 1
        ahead, long = mine & (beyond == on[i]), np.full(len(t), np.inf)
        np.minimum.at(long, i[ahead], abs(x - p[i, 0])[ahead])
        return on, np.where(np.isfinite(long), long, 0)

    def _first_around(self, p) -> np.ndarray:
        """The first body that each place lies in, or -1."""
        i, to, x = self.walls.through(p)
        pairs, often = np.unique((i * self.bodies + self.body[to])[x > p[i, 0]], return_counts=True)
        out, (i, b) = np.full(len(p), self.bodies), np.divmod(pairs[often % 2 == 1], self.bodies)
        np.minimum.at(out, i, b)
        return np.where(out < self.bodies, out, -1)

    def more(self, n: int) -> _Dealt:
        """At least `n` of them."""
        got, have = [], 0
        while have < n:
            r = self.random.random((min(max(1024, (n - have) * self.tried // self.found), _LINES), 8))
            t = np.minimum(np.searchsorted(self.ends, r[:, 0] * self.area, "right"), len(self.ends) - 1)
            p, pace = self._on(t, r[:, 1:3]), self.pace[self.body[t]]
            on, long = self._way_in(t, p)
            many = np.ceil(np.maximum(long / np.where(pace > 0, pace, 1) - r[:, 3], 0)).astype(int)
            i = np.repeat(np.arange(len(t)), many)
            k = np.arange(len(i)) - np.repeat(np.cumsum(many) - many, many)
            p, body = p[i], self.body[t[i]]
            p[:, 0] += np.where(on[i], 1, -1) * (r[i, 3] + k) * pace[i]
            good = self._first_around(p) == body if self.bodies > 1 else np.ones(len(p), bool)  # what lies within two of them is of the first
            got.append(self.of(p[good] @ _WAYS, body[good], ((r[i, 4:] + k[:, None] * .6180339887498949) % 1)[good]))
            have, self.tried, self.found = have + len(got[-1].part), self.tried + len(t), self.found + len(got[-1].part)
        return _joined(*got)

    def of(self, place, body, r) -> _Dealt:
        """Rows at places, each of the part of its body whose skin is nearest, turned any way by four numbers from 0 to 1."""
        part = self.first[body]
        for b in self.several:
            if len(mine := np.flatnonzero(body == b)):
                own = np.flatnonzero(self.body == b)
                part[mine] = self.of_part[own[nearest(place[mine], self.skin[own])[0]]]
        z = 2 * r[:, 0] - 1
        way = np.stack([np.sqrt(1 - z * z) * f(2 * math.pi * r[:, 1]) for f in (np.cos, np.sin)] + [z], 1)
        return _Dealt(part, -1 - body, np.zeros((len(place), 3)), place, way, r[:, 2:])

    def stated(self, count: int | None, at) -> _Dealt:
        given = _places(at, "at", 3, "Rows.inside")
        if count not in (None, len(given)):
            _refuse("ROWS_ON_INVALID", f"Rows.inside({self.thing!r}, {count}, at=...): at= has {len(given)} places, and so many rows there are.", "Leave the count out.")
        body = self._first_around(given @ _WAYS.T)
        if len(out := np.flatnonzero(body < 0)):
            _refuse("ROWS_ON_INVALID", f"Rows.inside({self.thing!r}, at=...): place {out[0]}, {tuple(given[out[0]].tolist())}, is not within it.")
        return self.of(given, body, self.random.random((len(given), 8))[:, 4:])

    def depth(self, d: _Dealt) -> np.ndarray:
        """How far each lies below the skin of what it is within."""
        out, body = np.zeros(len(d.part)), -1 - d.triangle
        for b in np.unique(body):
            out[body == b] = _below(self.skin[self.body == b], d.place[body == b], "r.depth")
        return out


_LINES = 1 << 16  # at once
_WELD = 1e-6  # how far apart, over how large a part is, two places are one


def _bodies(thing, parts: list[_Part]) -> tuple[np.ndarray, np.ndarray, np.ndarray]:
    """What bounds closed volumes in the scene, as triangles: where they are, which body each bounds, one after another, and of which part it is.

    The triangles that hang together by their edges are a body where an even number of them meets at every edge. Those with a rim are
    one with what closes it, looked for in their part, then in what holds that, and so on out. A shell that faces the other way than
    the one of its mesh that it stands in is a hollow in it."""
    skin, part = in_scene(parts)[0], np.repeat(np.arange(len(parts)), [len(p.corners) for p in parts])
    size = np.array([np.ptp(p.corners.reshape(-1, 3) @ p.stands[:3, :3].T, 0).max() for p in parts])
    welded, own, names = np.zeros((len(skin), 3), np.int64), np.arange(3 * len(skin)).reshape(-1, 3), 0
    for k, q in enumerate(parts):
        p = skin[part == k].reshape(-1, 3)
        cell = np.floor((p - p.min(0)) / max(_WELD * size[k], 1e-300) + .3141592).astype(np.int64)
        name = np.unique(cell @ (1 << 42, 1 << 21, 1), return_inverse=True)[1]
        welded[part == k], names = names + name.reshape(-1, 3), names + int(name.max()) + 1
        if q.node.mesh is not None and q.node.mesh[1].size == len(p):
            own[part == k] = np.flatnonzero(part == k)[0] * 3 + q.node.mesh[1].reshape(-1, 3)
    # What is closed by its mesh's own numbers is a body, wherever others touch it.
    body, odd = _hanging(own)
    whole = ~np.isin(body, body[odd // 3])
    at = np.where(whole[:, None], names + own, welded)
    real = (at != np.roll(at, 1, 1)).all(1)
    skin, part, at = skin[real], part[real], at[real]
    if not len(skin):
        _refuse("ROWS_ON_INVALID", f"Rows.inside({thing!r}): it has no inside as it stands at this line.")
    body, odd = _hanging(at)
    rim, of = np.stack([skin[odd // 3, odd % 3], skin[odd // 3, (odd % 3 + 1) % 3]], 1), odd // 3

    def capped(rims):
        """A face for each of the edges, all to one point, shuts what is said to be shut, as one body."""
        nonlocal skin, part, body
        name = np.full(len(rims), body[of[rims]].min())
        skin = np.concatenate([skin, np.concatenate([rim[rims], np.broadcast_to(rim[rims].mean((0, 1)), (len(rims), 1, 3))], 1)])
        part, body = np.r_[part, part[of[rims]]], np.r_[_renamed(body, body[of[rims]], name), name]

    levels = [[(k,) for k in range(len(parts))]] + [[p.under[:n] for p in parts] for n in range(max(len(p.under) for p in parts), -1, -1)]
    for n, level in enumerate(levels):
        names = list(dict.fromkeys(level))
        held = np.array([names.index(name) for name in level])
        for k in np.unique(held[part[of]]):
            mine = np.flatnonzero(held[part[of]] == k)
            group, shut = _sewn(rim[mine], body[of[mine]], 10 * _WELD * size[part[of[mine]]].max())
            body = _renamed(body, body[of[mine]], group)
            if n == 0 and _said(parts[k].node):
                for b in np.unique(group[~shut]):
                    capped(mine[group == b])
                shut[:] = True
            rim, of = np.delete(rim, mine[shut], 0), np.delete(of, mine[shut])
        together = [id(p.node.skin) if n == 0 and p.node.skin is not None and p.node.skin.closed else 0 for p in parts]
        for k in dict.fromkeys(together):  # the parts of one mesh, said to be shut as a whole
            if k and len(mine := np.flatnonzero(np.array(together)[part[of]] == k)):
                capped(mine)
                rim, of = np.delete(rim, mine, 0), np.delete(of, mine)
    if len(of):
        where, node = ", ".join(f"{c:.4g}" for c in rim[0].mean(0)), parts[part[of[0]]].node
        _refuse("ROWS_ON_INVALID", f"Rows.inside({thing!r}): it is not closed, so it has no inside: its {node.type_name} has a rim, or a wall that ends on another, at ({where}).",
                "Close its rims, name the parts of it that are closed, or say `closed = True` of a part whose holes count as shut.")
    body = _hollowed(parts, skin, body, part)
    order = np.argsort(body, kind="stable")
    return skin[order], np.unique(body[order], return_inverse=True)[1].reshape(-1), part[order]


def _said(node: Surface) -> bool:
    """Whether it is known to bound a body, whatever holes its triangles leave: the author says so, or it is a tube with round ends,
    whose very tips are left out."""
    return node.alone() or node.mesh is None and node.shuts


def _hanging(at: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """Of triangles by the names of their corners the least one that each hangs together with by edges, and the edges, three to a
    triangle, along which an odd number of them meets."""
    on = np.roll(at, -1, 1)
    key = (np.minimum(at, on) * (int(at.max()) + 1) + np.maximum(at, on)).ravel()
    order = np.argsort(key, kind="stable")
    key = key[order]
    same, begins = np.flatnonzero(key[1:] == key[:-1]), np.flatnonzero(np.r_[True, key[1:] != key[:-1]])
    return _groups(len(at), order[same] // 3, order[same + 1] // 3), np.sort(order[begins[np.diff(np.r_[begins, len(order)]) % 2 == 1]])


def _groups(n: int, a, b) -> np.ndarray:
    """Of n things the least one of those that each hangs together with, where a[k] and b[k] do."""
    of = np.arange(n)
    while True:
        x, y = of[a], of[b]
        if (x == y).all():
            return of
        np.minimum.at(of, np.maximum(x, y), np.minimum(x, y))
        while (of[of] != of).any():
            of = of[of]


def _renamed(body: np.ndarray, old: np.ndarray, new: np.ndarray) -> np.ndarray:
    old, first = np.unique(old, return_index=True)
    k = np.minimum(np.searchsorted(old, body), len(old) - 1)
    return np.where(old[k] == body, new[first][k], body)


def _sewn(rim: np.ndarray, body: np.ndarray, near: float) -> tuple[np.ndarray, np.ndarray]:
    """Of rims, edges as two places each, of bodies: which body each is one with, where rims lie on each other and all of them are shut
    so, else its own; and whether it is shut."""
    n, p = len(rim), rim.transpose(1, 0, 2).reshape(-1, 3)
    at = np.arange(2 * n)
    for by in np.ndindex(2, 2, 2):  # wherever two places so near lie, no border runs between them on one of these grids
        cell = np.unique(np.floor((p - p.min(0)) / near + .3141592 + np.array(by) / 2).astype(np.int64), axis=0, return_inverse=True)[1].reshape(-1)
        order = np.argsort(cell, kind="stable")
        same = np.flatnonzero(np.diff(cell[order]) == 0)
        at = _groups(2 * n, np.r_[np.arange(2 * n), order[same]], np.r_[at, order[same + 1]])
    a, b, of = at[:n], at[n:], np.arange(n)

    def alone():
        key = np.minimum(a, b) * 2 * n + np.maximum(a, b)
        _, name, often = np.unique(key, return_inverse=True, return_counts=True)
        return name.reshape(-1), (often[name.reshape(-1)] % 2 == 1) & (a != b)

    name, odd = alone()
    lone, corners = np.flatnonzero(odd), np.unique(np.r_[a[odd], b[odd]])
    if 0 < len(lone) * len(corners) < 1 << 26:  # a long edge may lie along several short ones
        e, q = p[b[lone]] - p[a[lone]], p[corners]
        pieces = [(np.arange(len(lone)), np.zeros(len(lone)), a[lone]), (np.arange(len(lone)), np.ones(len(lone)), b[lone])]
        for some in np.array_split(np.arange(len(lone)), len(lone) * len(corners) // (1 << 21) + 1):
            long = np.maximum((e[some] ** 2).sum(1), 1e-300)[:, None]
            d = q[None] - p[a[lone[some]]][:, None]
            along = (d * e[some][:, None]).sum(2) / long
            k, c = np.nonzero((np.linalg.norm(d - along[..., None] * e[some][:, None], axis=2) < near) & (np.minimum(along, 1 - along) * np.sqrt(long) > near))
            pieces.append((some[k], along[k, c], corners[c]))
        k, along, c = (np.concatenate(x) for x in zip(*pieces, strict=True))
        order = np.lexsort((along, k))
        k, c = k[order], c[order]
        next_ = np.flatnonzero(k[1:] == k[:-1])
        a, b, of = np.r_[a[~odd], c[next_]], np.r_[b[~odd], c[next_ + 1]], np.r_[of[~odd], lone[k[next_]]]
        name, odd = alone()
    order = np.argsort(name, kind="stable")
    same = np.flatnonzero(np.diff(name[order]) == 0)
    first, index = np.unique(body, return_inverse=True)
    index = index.reshape(-1)
    group = _groups(len(first), index[of[order[same]]], index[of[order[same + 1]]])
    open_ = np.zeros(len(first), bool)
    open_[group[index[of[odd]]]] = True
    shut = ~open_[group[index]]
    return np.where(shut, first[group[index]], body), shut


def _hollowed(parts: list[_Part], skin: np.ndarray, body: np.ndarray, part: np.ndarray) -> np.ndarray:
    """Bodies, those of one mesh that face the other way than its largest being hollows of what they stand in."""
    scope = {}
    of = np.array([scope.setdefault(id(p.node.skin) if p.node.skin is not None and not p.node.skin.turns else -1 - k, k) for k, p in enumerate(parts)])
    names, first, at = np.unique(body, return_index=True, return_inverse=True)
    at, out = at.reshape(-1), np.arange(len(names))
    home = of[part[first]]
    home[at[of[part] != home[at]]] = -1  # of several meshes
    if len(np.unique(home[home >= 0])) == (home >= 0).sum():
        return body
    q = skin - skin.mean((0, 1))
    middle = np.stack([np.bincount(at, q[:, 0, k]) for k in range(3)], 1) / np.bincount(at)[:, None]
    q = q - middle[at][:, None]
    side = np.array([np.sign(np.linalg.det(p.stands[:3, :3])) for p in parts])
    volume = np.bincount(at, (q[:, 0] * np.cross(q[:, 1], q[:, 2])).sum(1) * side[part])
    order = np.lexsort((-abs(volume), home))
    largest = order[np.searchsorted(home[order], home)]
    turned = np.flatnonzero((home >= 0) & (volume * volume[largest] < 0))
    if len(turned):
        p = skin[first[turned]].mean(1) @ _WAYS.T
        i, to, x = _Walls(skin, at, len(names)).through(p)
        pairs, often = np.unique((i * len(names) + at[to])[x > p[i, 0]], return_counts=True)
        i, b = np.divmod(pairs[often % 2 == 1], len(names))
        i, b = (v[(home[b] == home[turned[i]]) & ~np.isin(b, turned)] for v in (i, b))
        order = np.lexsort((abs(volume[b]), i))
        i, k = np.unique(i[order], return_index=True)
        out[turned[i]] = b[order][k]
    return names[out][at]


class _Boxes:
    """Boxes on planes, by cells: which of them a place on a plane may lie in."""

    def __init__(self, low, high, plane, planes: int):
        self.low, self.high = np.full((planes, 2), np.inf), np.full((planes, 2), -np.inf)
        np.minimum.at(self.low, plane, low), np.maximum.at(self.high, plane, high)
        self.across = np.clip(2 * np.sqrt(np.bincount(plane, minlength=planes)).astype(int), 1, 512)
        self.size, ends = np.maximum(self.high - self.low, 1e-300) / self.across[:, None], np.cumsum(self.across ** 2)
        self.begins = ends - self.across ** 2
        first, last = self._cell(low, plane), self._cell(high, plane)
        wide = last - first + 1
        many = wide.prod(1)
        box = np.repeat(np.arange(len(low)), many)
        k = np.arange(len(box)) - np.repeat(np.cumsum(many) - many, many)
        cell = self.begins[plane[box]] + (first[box, 0] + k // wide[box, 1]) * self.across[plane[box]] + first[box, 1] + k % wide[box, 1]
        self.box, self.ends = box[np.argsort(cell, kind="stable")], np.r_[0, np.cumsum(np.bincount(cell, minlength=ends[-1]))]

    def _cell(self, p, plane) -> np.ndarray:
        return np.clip(((p - self.low[plane]) / self.size[plane]).astype(int), 0, self.across[plane][:, None] - 1)

    def over(self, p, plane) -> tuple:
        """Pairs: which place, which box."""
        mine = np.flatnonzero(((p >= self.low[plane]) & (p <= self.high[plane])).all(1))
        x, y = self._cell(p[mine], plane[mine]).T
        cell = self.begins[plane[mine]] + x * self.across[plane[mine]] + y
        a, many = self.ends[cell], self.ends[cell + 1] - self.ends[cell]
        return np.repeat(mine, many), self.box[np.arange(many.sum()) + np.repeat(a - np.cumsum(many) + many, many)]


class _Walls:
    """Skins, by the lines along the first of _WAYS that go through them; places are as they lie along the three."""

    def __init__(self, skin: np.ndarray, body: np.ndarray, bodies: int):
        self.skin = skin @ _WAYS.T
        self.triangles = _Boxes(self.skin[:, :, 1:].min(1), self.skin[:, :, 1:].max(1), body, bodies)
        self.around = _Boxes(self.triangles.low, self.triangles.high, np.zeros(bodies, int), 1)
        a, b = self.skin[:, :, 1:], np.roll(self.skin[:, :, 1:], -1, 1)
        e = (b - a) * np.where(_turning(a[:, 0], a[:, 1], a[:, 2]) < 0, -1, 1)[:, None, None]
        # Of each side of a triangle the three numbers that say on which side of it a place is: above 0 within, all three.
        self.sides = np.stack([-e[..., 1], e[..., 0], e[..., 1] * a[..., 0] - e[..., 0] * a[..., 1]], 2)

    def through(self, p: np.ndarray) -> tuple:
        """Pairs: which place's line goes through which triangle; and where along it."""
        i, body = self.around.over(p[:, 1:], np.zeros(len(p), int))
        k, t = self.triangles.over(p[i, 1:], body)
        i = i[k]
        shares = []  # of the corner opposite to each side
        for j in range(3):
            e = self.sides[t, j]
            share = e[:, 0] * p[i, 1] + e[:, 1] * p[i, 2] + e[:, 2]
            hit = share > 0
            i, t, shares = i[hit], t[hit], [v[hit] for v in (*shares, share)]
        return i, t, (shares[1] * self.skin[t, 0, 0] + shares[2] * self.skin[t, 1, 0] + shares[0] * self.skin[t, 2, 0]) / sum(shares)


def _cofactors(M) -> tuple:
    """The rows of what takes a normal along, up to its length, as rows of (its transpose): `n @ rows`."""
    c = [tuple(float(M[i][j]) for i in range(3)) for j in range(3)]
    side = 1.0 if np.linalg.det(np.asarray(M, float)) >= 0 else -1.0
    return tuple(tuple(side * v for v in _cross(c[(j + 1) % 3], c[(j + 2) % 3])) for j in range(3))


def _joined(*of: _Dealt) -> _Dealt:
    return _Dealt(*(np.concatenate(a) for a in zip(*of, strict=True)))


def _kept(d: _Dealt, those) -> _Dealt:
    return _Dealt(*(a[those] for a in d))


class _Apart:
    """Takes places in their order and leaves out whom an earlier one is nearer to than `gap`."""

    def __init__(self, gap: float):
        self.gap, self.place, self.normal = gap, np.zeros((0, 3)), np.zeros((0, 3))

    def clear_of(self, rows):
        """Let an earlier table have first pick. Read its places now, even if the thing has moved since that deal."""
        from palladion.flow.start import Begins

        if not isinstance(rows, Rows) or "place" not in rows.columns():
            _refuse("ROWS_ON_INVALID", "Rows.on(clear_of=...): a table of rows with a place for each, as in Rows.on(hill, 20).")
        now, names = Begins(rows.table), rows.columns()
        for name in ("place", "normal"):
            if name == "normal" and name not in names:
                self.normal = np.zeros_like(self.place)
                break
            index = next(i for i, c in enumerate(rows.table.columns) if c.name == name)
            values = [now.of(index, j) for j in range(rows.table.columns[index].width)]
            if len(values) != 3 or any(v is None or not np.isfinite(v).all() for v in values):
                _refuse("ROWS_ON_INVALID", f"Rows.on(clear_of=...): the other rows' {name} must be three numbers known at this line.",
                        "Give their places as Rows(place=points).")
            setattr(self, name, np.stack(values, 1))

    def _cell(self, p: np.ndarray, by=(0, 0, 0)) -> np.ndarray:
        c = (np.floor(p / self.gap).astype(np.int64) + np.array(by) + (1 << 20)).astype(np.uint64) & np.uint64((1 << 21) - 1)
        return c[:, 0] << np.uint64(42) | c[:, 1] << np.uint64(21) | c[:, 2]

    def _near(self, p, n, to, to_n) -> tuple:
        """The pairs (of `p`, of `to`) that are too near."""
        own = self._cell(to)
        order = np.argsort(own, kind="stable")
        own, out = own[order], ([], [])
        for by in np.ndindex(3, 3, 3):
            key = self._cell(p, np.array(by) - 1)
            a, b = np.searchsorted(own, key, "left"), np.searchsorted(own, key, "right")
            i = np.repeat(np.arange(len(p)), b - a)
            j = order[np.arange(len(i)) - np.repeat(np.cumsum(b - a) - (b - a), b - a) + np.repeat(a, b - a)]
            # Two whose normals are opposed lie on the two sides of a leaf.
            there = (((p[i] - to[j]) ** 2).sum(1) < self.gap ** 2) & ((n[i] * to_n[j]).sum(1) > -.5)
            out[0].append(i[there]), out[1].append(j[there])
        return np.concatenate(out[0]), np.concatenate(out[1])

    def take(self, d: _Dealt) -> np.ndarray:
        """Which of `d` are taken."""
        free = np.ones(len(d.place), bool)
        for a in range(0, len(d.place), 4096):  # few at a time, so that a crowd in one cell is not paired with itself
            at = np.arange(a, min(a + 4096, len(d.place)))
            if len(self.place):
                free[at[self._near(d.place[at], d.normal[at], self.place, self.normal)[0]]] = False
                at = at[free[at]]
            p, n = d.place[at], d.normal[at]
            i, j = self._near(p, n, p, n) if len(at) else (np.zeros(0, int),) * 2
            i, j = i[j < i], j[j < i]
            known = np.zeros(len(at), np.int8)  # 1 taken, 2 not
            while (known == 0).any():
                waits = np.zeros(len(at), bool)
                known[i[known[j] == 1]] = 2
                waits[i[known[j] == 0]] = True
                known[(known == 0) & ~waits] = 1
            free[at[known == 2]] = False
            taken = known == 1
            self.place, self.normal = np.vstack([self.place, p[taken]]), np.vstack([self.normal, n[taken]])
        return free


def _dealt(thing, parts: list[_Part], count: int | None, gap: float | None, where, deal: _Deal | _Fill, clear_of=None) -> _Dealt:
    who, filled = ("Rows.on", None) if isinstance(deal, _Deal) else ("Rows.inside", deal)
    if not deal.area > 0:
        _refuse("ROWS_ON_INVALID", f"{who}({thing!r}): it has no {'area' if filled is None else 'inside'} as it stands at this line.")
    apart, got, tried = None if gap is None else _Apart(gap), [], 0
    if clear_of is not None:
        apart.clear_of(clear_of)
    have = 0
    while count is None or have < count:
        n = 4096 if count is None else max(1024, 2 * (count - have)) if filled is None or where or gap else count - have
        n = max(n, min(tried, 1 << 20))
        d = deal.more(n)
        tried += len(d.part)
        if where is not None:
            d = _kept(d, _wanted(thing, parts, d, where, filled))
        if apart is not None:
            d = _kept(d, apart.take(d if filled is None else d._replace(normal=np.zeros_like(d.normal))))  # nothing is between two of them
        got.append(d)
        have += len(d.part)
        if count is None and len(d.part) < .01 * have and tried >= 24 * have or count is not None and have < count and tried > _TRIES * max(count, 1024):
            break
        if count is None and tried > 4096 and have == 0:
            break
    out = _joined(*got)
    if count is not None and have < count or have == 0:
        why = " with ".join(w for w in ("" if where is None else "that where=", "" if gap is None else f"the gap of {gap:g}") if w) or "it"
        _refuse("ROWS_ON_INVALID", f"{who}({thing!r}, {'' if count is None else count}): {have} fit {why}.",
                "Ask for fewer, a smaller gap=, or no count, which gives as many as fit.")
    return out if count is None else _kept(out, slice(count))


def nearest(points: np.ndarray, corners: np.ndarray) -> tuple:
    """Of each point the triangle (n x 3 x 3) that is nearest to it, the shares of its corners at the place there, and how far it is.
    Of several as near, by an edge or a corner, the one that faces it."""
    middle = corners.mean(1)
    reach = np.sqrt(((corners - middle[:, None]) ** 2).sum(2).max(1))
    triangle, shares, far = np.zeros(len(points), int), np.zeros((len(points), 3)), np.zeros(len(points))
    a, e, f = corners[:, 0], corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]
    ee, ef, ff = (e * e).sum(1), (e * f).sum(1), (f * f).sum(1)
    det = ee * ff - ef * ef
    along = lambda x, y: np.clip(x / np.where(y > 0, y, 1), 0, 1)  # noqa: E731
    for i, p in enumerate(points):
        away = np.sqrt(((middle - p) ** 2).sum(1))
        t = np.flatnonzero(away - reach <= (away + reach * 1e-9).min())  # a middle is a place on its triangle
        d = p - a[t]
        de, df, E, F, G = (d * e[t]).sum(1), (d * f[t]).sum(1), ee[t], ff[t], ef[t]
        safe = np.where(det[t] > 1e-14 * E * F, det[t], 1)
        inner = np.stack([(de * F - df * G) / safe, (df * E - de * G) / safe], 1)
        good = (det[t] > 1e-14 * E * F) & (inner >= 0).all(1) & (inner.sum(1) <= 1)
        zero, one = np.zeros(len(t)), along(df - de + E - G, E - 2 * G + F)  # along each edge, where the foot is outside
        by = np.stack([np.where(good[:, None], inner, 0), np.stack([along(de, E), zero], 1), np.stack([zero, along(df, F)], 1), np.stack([1 - one, one], 1)])
        gone = ((by[..., :1] * e[t] + by[..., 1:] * f[t] - d) ** 2).sum(2)
        gone[0] = np.where(good, gone[0], np.inf)
        far2 = gone.min(0)
        same = np.flatnonzero(far2 <= far2.min() + 1e-12 * (far2.min() + reach[t].max() ** 2))
        j = same[0]
        if len(same) > 1:  # along an edge or at a corner: the one that is turned to the point the most
            n = np.cross(e[t[same]], f[t[same]])
            turned = abs((d[same] * n).sum(1)) / np.where((long := np.sqrt((n * n).sum(1))) > 0, long, 1)
            j = same[np.argmax(turned > turned.max() - 1e-9 * reach[t].max())]
        k = np.argmin(gone[:, j])
        triangle[i], far[i] = t[j], math.sqrt(gone[k, j])
        shares[i] = 1 - by[k, j].sum(), *by[k, j]
    return triangle, shares, far


def _places(given, name: str, width: int, who: str) -> np.ndarray:
    try:
        a = np.array(given, float)
    except (TypeError, ValueError):
        a = np.zeros(0)
    if a.ndim != 2 or a.shape[1] != width or not len(a) or not np.isfinite(a).all():
        _refuse("ROWS_ON_INVALID", f"{who}({name}=...): {'points of the scene, a row of x, y, z' if width == 3 else 'places as rows of u and v'} "
                f"for each{'' if width == 3 else ', or a function of the row, which is a column'}.")
    return a


def _stated(thing, parts: list[_Part], count: int | None, at, uv, seed: int) -> _Dealt:
    """Rows at places that the author has: the nearest on the thing to points of the scene, or by a surface's own u and v."""
    name, width = ("at", 3) if uv is None else ("uv", 2)
    given = _places(at if uv is None else uv, name, width, "Rows.on")
    if count not in (None, len(given)):
        _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, {count}, {name}=...): {name}= has {len(given)} places, and so many rows there are.", "Leave the count out.")
    deal = _Deal(parts, seed)
    if uv is None:
        t, shares, _ = nearest(given, deal.corners)
    else:
        if len(parts) > 1 or parts[0].uvs is None:
            _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, uv=...): " + (f"it has {len(parts)} parts, each with a u and v of its own." if len(parts) > 1 else "it has no u and v."),
                    "Name the part that they are on." if len(parts) > 1 else "Give the places by at=points.")
        flat = np.pad(parts[0].uvs, ((0, 0), (0, 0), (0, 1)))
        t, shares, far = nearest(np.pad(given, ((0, 0), (0, 1))), flat)
        low, high = parts[0].uvs.min((0, 1)), parts[0].uvs.max((0, 1))
        # Beside a pole its triangles leave gaps in u and v; a place far from any is on no part of the surface.
        off = np.flatnonzero((far > .05 * (high - low).max()) | (np.maximum(low - given, given - high) > 1e-6 * (high - low)).any(1))
        if len(off):
            k = off[0]
            _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, uv=...): row {k}, at ({given[k, 0]:g}, {given[k, 1]:g}), is not on it: its u goes from "
                    f"{low[0]:g} to {high[0]:g} and its v from {low[1]:g} to {high[1]:g}.")
    return deal.laid(t, shares, deal.random.random((len(t), 5))[:, 3:])


_WAYS = np.linalg.qr(np.array([(.3713, .5571, .7429), (.1, 1, .2), (1, .1, .3)]).T)[0].T  # the first is a line's, along no axis


def _skin(parts: list[_Part], member: int) -> np.ndarray:
    """The triangles of one of the thing's own, in the scene."""
    return np.concatenate([p.corners @ p.stands[:3, :3].T + p.stands[:3, 3] for p in parts if p.member == member])


def _within(skin: np.ndarray, at: np.ndarray) -> np.ndarray:
    """Whether each place lies within a closed skin: how often a line from there goes through it."""
    i, _, x = _Walls(skin, np.zeros(len(skin), int), 1).through(p := at @ _WAYS.T)
    from_, to = (skin @ _WAYS[0]).min(), (skin @ _WAYS[0]).max()  # an open sheet holds nothing far behind it
    return (np.bincount(i[x > p[i, 0]], minlength=len(at)) % 2 == 1) & (p[:, 0] >= from_) & (p[:, 0] <= to)


def _below(skin: np.ndarray, at: np.ndarray, asked: str = "r.inside_by") -> np.ndarray:
    """How far each place is from a skin, whichever way its triangles run."""
    make, ask = (builder.compiled(name) for name in ("body_depth", "depths"))
    if make is None or ask is None:
        _refuse("ROWS_ON_INVALID", f"{asked} is worked out by the SDK's compiled part, and this tree has none that fits: build the release preset")
    q = skin - skin.mean((0, 1))
    if np.einsum("ni,ni->", q[:, 0], np.cross(q[:, 1], q[:, 2])) < 0:
        skin = skin[:, ::-1]
    far = np.abs(np.frombuffer(ask(make(np.ascontiguousarray(skin)), np.ascontiguousarray(at))))
    lost = ~np.isfinite(far)  # it shuts in nothing, so none of it is a skin for that
    if lost.any():
        far = np.where(lost, 0, far)
        far[lost] = nearest(at[lost], skin)[2]
    return far


def _inside(parts: list[_Part], d: _Dealt, far: bool = False) -> np.ndarray:
    """Whether each place lies within another of the thing's own. `far`: how far below its skin, below the furthest of several,
    and 0 outside."""
    member, through = np.array([p.member for p in parts])[d.part], np.zeros(len(d.part), float if far else bool)
    for m in sorted({p.member for p in parts}):
        mine, skin = np.flatnonzero(member != m), _skin(parts, m)
        mine = mine[_within(skin, d.place[mine])]
        if len(mine):
            through[mine] = np.maximum(through[mine], _below(skin, d.place[mine])) if far else True
    return through


def _turning(a: np.ndarray, b: np.ndarray, p: np.ndarray) -> np.ndarray:
    """Twice the area of a, b and p on the plane, below 0 where they go round clockwise."""
    return (b[:, 0] - a[:, 0]) * (p[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (p[:, 0] - a[:, 0])


class _Live(Exception):
    """What is asked of a row is known only as the film plays."""


class _Still:
    """A row as it stands at that line, before there is a table: its columns stand for `params`, an array each."""

    _filled: _Fill | None = None

    def __init__(self, thing, parts: list[_Part], d: _Dealt, columns: dict, seed: int | None):
        self._thing, self._parts, self._d, self._columns, self._seed = thing, parts, d, columns, seed
        self._params, self._asked, self._making = [np.zeros(len(d.part))], {}, set()
        self._arrays = {"place": d.place, "normal": d.normal, "chance": d.chance[:, :1], **_laid(parts, d)[0], **_of_parts(parts, d)}

    def _put(self, name: str, a: np.ndarray):
        if name not in self._asked:
            first = len(self._params)
            self._params.extend(a.reshape(len(a), -1).T)
            got = [X.param(first + k) for k in range(len(self._params) - first)]
            self._asked[name] = got[0] if len(got) == 1 else point(got) if len(got) == 3 else tuple(got)
        return self._asked[name]

    def __getattr__(self, name: str):
        if name.startswith("_"):
            raise AttributeError(name)
        if name in self._columns and name not in self._making:
            made = self._columns[name]
            if callable(made):
                self._making.add(name)
                try:
                    return made(self)
                finally:
                    self._making.discard(name)
            from palladion.rows import _array

            kind, a = _array(name, made)
            if len(a) != len(self._d.part) or kind != "number":
                raise _Live
            return self._put(name, a)
        if name == "depth" and self._filled is not None:
            return self._put(name, self._filled.depth(self._d))
        if name == "inside" and self._seed is None:
            return self._put(name, _inside(self._parts, self._d)) > .5
        if name == "inside_by" and self._seed is None:
            return self._put(name, _inside(self._parts, self._d, far=True))
        if name in self._arrays:
            return self._put(name, self._arrays[name])
        return self._none(name)

    def _none(self, name: str):
        raise _Live

    @property
    def image(self):
        """`Row.image`."""
        return self._image if "image" in self._making or "image" not in {*self._columns, *self._arrays} else self.__getattr__("image")

    def _image(self, picture, *, alpha: bool = False):
        if "uv" not in self._arrays:
            return self._none("uv")
        made = self.__dict__.setdefault("_images_read", {})
        if id(picture) not in made:
            made[id(picture)] = picture, _seen(picture, self._parts, self._d.part, _squared(self._parts, self._d, self._arrays["uv"]))
        got = made[id(picture)][1]
        return self._put(f" alpha {id(picture)}", got[:, 3:]) if alpha else LiveColor(self._put(f" image {id(picture)}", encoded(got[:, :3])))

    def random(self, name: str = ""):
        return self._put(f" {name}", chances(len(self._d.part), self._seed, name))

    @property
    def row(self):
        return self._put(" row", np.arange(len(self._d.part)))

    number = row

    @property
    def count(self) -> int:
        return len(self._d.part)


class _Candidate(_Still):
    """What `where=` is asked with: one that is not chosen yet."""

    def _none(self, name: str):
        _refuse("ROWS_ON_INVALID", f"{self._who}(..., where=...): a row that is not chosen yet has "
                f"{', '.join([*self._arrays, *(('inside', 'inside_by') if self._filled is None else ('depth',))])}, and no {name!r}.")

    def random(self, name: str = ""):
        _refuse("ROWS_ON_INVALID", f"{self._who}(..., where=...): a row that is not chosen yet has no random numbers but r.chance, as no row has a number yet.",
                "Give the share itself, from 0 to 1: where=lambda r: .3 leaves three in ten.")

    row = number = count = property(lambda self: self._none("number"))


def _wanted(thing, parts: list[_Part], d: _Dealt, where, filled: _Fill | None = None, extra=None) -> np.ndarray:
    """Whom `where` leaves."""
    if not len(d.part):
        return np.zeros(0, bool)
    asked = _Candidate(thing, parts, d, {}, None)
    asked._who = "Rows.along" if extra else "Rows.inside" if filled is not None else "Rows.on"
    if filled is not None:
        asked._filled = filled
        del asked._arrays["normal"]
    names = asked._arrays
    if extra:
        names.update({k: v for k, v in extra.items() if " " not in k})
    if filled is None and len(parts) == 1 and parts[0].numbers is not None:  # a simulation's
        at = np.einsum("ni,nij->nj", d.shares, parts[0].numbers[d.triangle])
        names |= {n: at[:, i: i + 1] for i, n in enumerate(parts[0].node.shape.names)}
        names |= {"value": names[k]} if (k := parts[0].node.shape_value) in parts[0].node.shape.names else {}
    share = where(asked)
    if isinstance(share, (tuple, list, np.ndarray)):
        _refuse("ROWS_ON_INVALID", f"{asked._who}(..., where=...): one condition for a row, or a share from 0 to 1; two conditions are (a) & (b), or P.expr.where(a, b, 0).")
    share = X.lift(share)
    share = X.where(share, 1.0, 0.0) if share.type == X.Type.Bool else share
    got = _over([share], asked._params)
    if got is None:
        _refuse("ROWS_ON_INVALID", f"{asked._who}(..., where=...) reads what is known only as the film plays. Who is there from moment to moment is a "
                "column of its own, shown=lambda r: ...")
    return got[:, 0] > np.modf(d.chance[:, 0] * 7919.0)[0]


def _squared(parts: list[_Part], d: _Dealt, uv: np.ndarray | None) -> np.ndarray | None:
    """`uv` on the square from 0 to 1 that a picture fills: a formula's run over a domain of their own."""
    if uv is None:
        return None
    out = uv.copy()
    for k, p in enumerate(parts):
        if p.formula:
            (u0, u1), (v0, v1) = p.node.u_range, p.node.v_range
            out[d.part == k] = (uv[d.part == k] - (u0, v0)) / ((u1 - u0) or 1, (v1 - v0) or 1)
    return out


def _seen(picture, parts: list[_Part], part: np.ndarray, uv: np.ndarray) -> np.ndarray:
    """What a picture shows at places on that square, laid on each part as it would lie on it."""
    out = np.zeros((len(uv), 4))
    for closes in dict.fromkeys(p.closes for p in parts):
        mine = np.array([p.closes == closes for p in parts])[part]
        out[mine] = picture_at(picture, uv[mine], "r.image", closes)
    return out


def _of_parts(parts: list[_Part], d: _Dealt) -> dict:
    """Which of a group's things each lies on, and where in the own space of the surface there."""
    if len(d.part) and d.triangle[0] < 0:  # within them
        own = np.zeros((len(d.part), 3))
        for k, p in enumerate(parts):
            mine = d.part == k
            own[mine] = (d.place[mine] - p.stands[:3, 3]) @ np.linalg.inv(p.stands[:3, :3]).T
    else:
        own = _own_places(parts, d.part, d.triangle, d.shares)
    return {"part": np.array([p.member for p in parts], float)[d.part][:, None], "own": own}


def _laid(parts: list[_Part], d: _Dealt) -> tuple[dict, dict]:
    """What lies on the thing at each place: `uv`, `value` and `color`, sRGB. And why what is not there is not, by name."""
    first = np.cumsum([0] + [len(p.corners) for p in parts])
    out, why = {}, {}
    if len(d.part) and d.triangle[0] < 0:
        return out, {n: "that is said of what lies on a thing, by Rows.on, and these are inside it" for n in ("uv", "value", "color", "inside", "inside_by")}
    for name in ("uvs", "values", "colors"):
        without = [p for p in parts if getattr(p, name) is None]
        if without:
            what = {"uvs": "no u and v", "values": "no number for each of its vertices"}[name]
            why[{"uvs": "uv", "values": "value"}[name]] = f"it has {what}" if len(without) == len(parts) else f"its part {without[0].member}, a {without[0].node.type_name}, has {what}"
        else:
            width = {"uvs": 2, "values": 1, "colors": 3}[name]
            a = np.zeros((len(d.part), width))
            for k, p in enumerate(parts):
                of = getattr(p, name)
                if of is not None and (mine := d.part == k).any():
                    t = d.triangle[mine] - first[k]
                    a[mine] = np.einsum("ni,nij->nj", d.shares[mine], of.reshape(-1, 3, width)[t])
                    if name == "colors" and p.lay is not None and (seen := seen_at(p.worn.paint, np.einsum("ni,nij->nj", d.shares[mine], p.lay[t]))) is not None:
                        a[mine] *= seen[:, :3]
            out[name] = a
    if "colors" in out:
        out["colors"] = encoded(out["colors"])
    return {{"uvs": "uv", "values": "value", "colors": "color"}[n]: a for n, a in out.items()}, why


# -- where they are at each moment -----------------------------------------------------------------------
def _world(node) -> tuple:
    """Its place in the scene at each moment, three rows of four."""
    return tuple(tuple(node.read_world(4 * j + i) for j in range(4)) for i in range(3))


def _chosen(of, values: list):
    """The one of `values` whose number `of` is."""
    if len(values) == 1 or all(v is values[0] or not is_expr(v) and not is_expr(values[0]) and v == values[0] for v in values):
        return values[0]
    half = len(values) // 2
    return X.where(of < half - .5, _chosen(of, values[:half]), _chosen(of - half, values[half:]))


def _unit(v, otherwise=None, least: float = 1e-30) -> tuple:
    """`v` at a length of 1, however small it is; `otherwise` where it is no longer than `least`."""
    if otherwise is not None:
        most = X.maximum(X.maximum(abs(X.lift(v[0])), abs(X.lift(v[1]))), abs(X.lift(v[2])))
        v = [c / X.maximum(most, least) for c in v]
    long = X.sqrt(sum((X.lift(c) * c for c in v[1:]), X.lift(v[0]) * v[0]))
    if otherwise is None:
        return tuple(fold(X.lift(c) / long) for c in v)
    return tuple(X.where(most > least, c / X.maximum(long, .5), o) for c, o in zip(v, otherwise, strict=True))


def _linear(A, v) -> tuple:
    return tuple(_dot(r[:3], v) for r in A)


def _with_normals(A, n) -> tuple:
    """A normal taken along by `A`: by its cofactors, on the side it was."""
    c = [tuple(A[i][j] for i in range(3)) for j in range(3)]
    k = [_cross(c[(j + 1) % 3], c[(j + 2) % 3]) for j in range(3)]
    side = X.where(X.lift(_dot(k[0], c[0])) < 0, -1.0, 1.0)
    return tuple(mul(side, add(add(mul(k[0][i], n[0]), mul(k[1][i], n[1])), mul(k[2][i], n[2]))) for i in range(3))


def quaternion_of(x, y, z) -> tuple:
    """The turn whose columns are three directions square to each other: by the largest of its four numbers."""
    m = [[c[i] for c in (x, y, z)] for i in range(3)]
    minus = lambda a, b: add(a, mul(-1.0, b))  # noqa: E731
    trace = add(add(m[0][0], m[1][1]), m[2][2])
    size = [add(1.0, minus(minus(m[i][i], m[(i + 1) % 3][(i + 1) % 3]), m[(i + 2) % 3][(i + 2) % 3])) for i in range(3)] + [add(1.0, trace)]
    ways = [(size[0], add(m[1][0], m[0][1]), add(m[0][2], m[2][0]), minus(m[2][1], m[1][2])),
            (add(m[1][0], m[0][1]), size[1], add(m[2][1], m[1][2]), minus(m[0][2], m[2][0])),
            (add(m[0][2], m[2][0]), add(m[2][1], m[1][2]), size[2], minus(m[1][0], m[0][1])),
            (minus(m[2][1], m[1][2]), minus(m[0][2], m[2][0]), minus(m[1][0], m[0][1]), size[3])]
    best, most = ways[3], X.lift(size[3])
    for k in range(3):
        more = X.lift(size[k]) > most
        best = tuple(X.where(more, a, b) for a, b in zip(ways[k], best, strict=True))
        most = X.where(more, size[k], most)
    return _unit(best)


def _by_samples(part: _Part, triangle: np.ndarray, shares: np.ndarray, way: np.ndarray, other=None) -> tuple:
    """Of places on a mesh whose points are data over time, in its own space, moments by rows by 3: where they are, how fast they
    go there (None where it goes straight from one moment to the next), the normals, the way across, laid by the triangle, and the
    values of its points. With `other`, the face across an edge (itself on a rim), the sides of the two triangles and their speeds
    replace the normals: they give a normal to each face between samples too."""
    shape = part.node.shape
    c = shape.constant
    mine = c.vertices[c.indices[triangle]]  # which points
    mixed = lambda a: np.einsum("ni,nij->nj", shares, a[mine])  # noqa: E731
    out: tuple = [], [], [], [], []
    sides = {}
    second = c.vertices[c.indices[other]] if other is not None and np.any(other != triangle) else None

    def vectors(name, points):
        # Interpolate the sides, not the unit axes. A carried side curves by the difference of its ends' speeds.
        q = points[mine]
        u, v = q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]
        sides.setdefault("side a" + name, []).append(u)
        sides.setdefault("side b" + name, []).append(v)
        if second is not None:
            q = points[second]
            sides.setdefault("side c" + name, []).append(q[:, 1] - q[:, 0])
            sides.setdefault("side d" + name, []).append(q[:, 2] - q[:, 0])
        return by[0] * u + by[1] * v

    a, b = (part.corners[triangle, k] - part.corners[triangle, 0] for k in (1, 2))
    aa, ab, bb, aw, bw = ((x * y).sum(1) for x, y in ((a, a), (a, b), (b, b), (a, way), (b, way)))
    det = np.maximum(aa * bb - ab * ab, 1e-300)
    by = ((aw * bb - bw * ab) / det)[:, None], ((bw * aa - aw * ab) / det)[:, None]
    for sample in shape.samples:
        m = shapes.moment(sample)
        p = m["place"].astype(np.float64)
        out[0].append(mixed(p))
        if shape.carried and "speed" in m:
            out[1].append(mixed(m["speed"]))
        if "values" in m:
            out[4].append(mixed(m["values"]))
        if other is None:
            out[2].append(np.einsum("ni,nij->nj", shares, _corner_normals(c, m)[triangle]))
            q = p[mine]
            w = by[0] * (q[:, 1] - q[:, 0]) + by[1] * (q[:, 2] - q[:, 0])
            out[3].append(w / np.maximum(np.linalg.norm(w, axis=1, keepdims=True), 1e-300))
        else:
            out[3].append(vectors("", p))
            if shape.carried and "speed" in m:
                sides.setdefault("its way speed", []).append(vectors(" speed", m["speed"]))
    if len(out[1]) != len(out[0]):
        out[1].clear()
    extra = {name: np.asarray(a, np.float32) for name, a in sides.items() if len(a) == len(out[0])}
    return *(np.array(a, np.float32) if a else None for a in out), extra


class _Bare(Row):
    """The row that `offset=` is asked with: its place is the one on the thing."""

    @property
    def place(self):
        return point(self._rows._own()[0])


class OnRows(Rows):
    """What `Rows.on` gives."""

    _rates = {"its speed": "its place"}
    _sample_places = staticmethod(_by_samples)
    _line_columns = ()
    _straight: tuple = ()  # the parts by samples that go straight from one moment to the next, beside others that don't

    def __init__(self, thing, count, *, gap, where, at, up, along, offset, side, seed, source, unit, columns: dict, within: bool = False, clear_of=None):
        self._thing, self._seed, self._who = repr(thing), seed, "Rows.inside" if within else "Rows.on"
        uv = columns.pop("uv") if not within and "uv" in columns and not callable(columns["uv"]) else None
        self._up, self._along, self._offset, self._side, self._stated = up, along, offset, _seen_from(side), set(columns)
        parts = self._parts = parts_of(thing, f"{self._who}({thing!r})")
        filled = None
        if within:
            parts = self._parts = _whole(thing, parts)
            filled = _Fill(thing, parts, seed)
        if at is not None or uv is not None:
            if at is not None and uv is not None or gap is not None or where is not None:
                _refuse("ROWS_ON_INVALID", f"{self._who}({thing!r}): the places are given by {'at=' if uv is None else 'uv='}, so nothing is left for "
                        f"{'at=' if at is not None and uv is not None else 'gap=' if gap is not None else 'where='}.")
            d = _stated(thing, parts, count, at, uv, seed) if filled is None else filled.stated(count, at)
        else:
            d = _dealt(thing, parts, count, gap, where, filled or _Deal(parts, seed), clear_of)
            for name, v in columns.items() if count is None else ():
                if not callable(v) and np.ndim(v) and len(v) > 4 and len(v) != len(d.part):
                    _refuse("ROWS_ON_INVALID", f"{self._who}({thing!r}, gap={gap:g}, {name}=...): {name}= has {len(v)} values, and a gap alone gives as "
                            f"many rows as fit, here {len(d.part)}.", f"Say the count too, or give {name}= as a function of the row: "
                            f'{name}=lambda r: r.random("{name}").')
        self._attach(thing, parts, d, columns, source, unit, filled=filled, uv=uv)

    def _attach(self, thing, parts, d, columns, source, unit, *, filled=None, uv=None, direction=None, extra=None):
        """Keep the chosen places with their parts. A line gives its own way across and a few columns more."""
        self.lies_on, self.stood, self._on_part = tuple(p.node for p in parts), d.place, d.part
        self._triangle, self._shares = d.triangle, d.shares  # for the curvature, only asked for by r.on
        (ours, self._lacks), first = _laid(parts, d), np.cumsum([0] + [len(p.corners) for p in parts])
        # A formula is worked out at the very u and v that are asked for, a mesh has those of the place on its triangle.
        self._images_read, self._uv = {}, _squared(parts, d, np.asarray(uv, float) if uv is not None and parts[0].formula else ours.get("uv"))
        ours |= _of_parts(parts, d)
        if extra:
            ours.update(extra)
        ours = {n: a[:, 0] if a.shape[1] == 1 else a for n, a in ours.items()}
        ours["chance"] = d.chance[:, 0]
        if filled is not None and builder.compiled("body_depth") is not None:
            ours["depth"] = filled.depth(d)
        elif filled is not None:
            self._lacks["depth"] = "the SDK's compiled part works it out, and this tree has none that fits (build the release preset)"
        if uv is not None:
            ours["uv"] = uv = np.asarray(uv, float)
        # In the space of its part: where it is, the normal, and a way that lies across, by which its turn about its own up holds.
        way = _across(d.normal, d.chance[:, 1] * 2 * math.pi) if direction is None else direction
        places, (normals, ways, own_uv) = ours["own"], (np.zeros((len(d.part), k)) for k in (3, 3, 2))
        for k, p in enumerate(parts):
            if p.formula:
                mine = d.part == k
                own_uv[mine] = np.einsum("ni,nij->nj", d.shares[mine], p.uvs[d.triangle[mine] - first[k]]) if uv is None else uv
        if (combed := _combed(thing, parts, d, first, self._along, columns, self._seed, own_uv, extra)) is not None:
            way, self._along = combed, None
        for k, p in enumerate(parts):
            mine = d.part == k
            normals[mine] = np.einsum("ni,nij->nj", d.shares[mine], p.normals[d.triangle[mine] - first[k]]) if filled is None and direction is None else d.normal[mine] @ p.stands[:3, :3]
            ways[mine] = way[mine] @ np.linalg.inv(p.stands[:3, :3]).T
        long = np.linalg.norm(normals, axis=1, keepdims=True)
        normals /= np.where(long > 0, long, 1)
        if len(parts) > 1:
            ours["its part"] = d.part.astype(np.int32)
        sampled = None
        if any(not p.keeps and p.node.shape is not None for p in parts):
            sampled = self._over_samples(thing, parts, d, first, places, normals, ways)
        elif any(not p.formula for p in parts):
            ours |= {"its place": places, "its normal": normals, "its way": ways}
        if any(p.formula for p in parts):
            a, b = self._along_slopes(parts, d, own_uv, ways)
            ours |= {"its u and v": own_uv, "its slopes": np.stack([a, b], 1)}
        made = {_OURS[n]: f for n, f in (("place", self._place), ("normal", self._normal), ("turn", self._turn))}
        # How large one is said to be is how large it is on the thing as it stands now; it grows with the thing.
        said = columns.pop("size", None)
        made |= {"grown": self._grown, "size": lambda r: r.grown if said is None else _times(self._read("size on it"), r.grown)}
        if said is not None:
            columns["size on it"] = said
        # A name that the author states is theirs; ours of that name is what theirs may read.
        given = {n if n not in columns else f"{n} of the thing": a for n, a in ours.items()}
        self._make(len(d.part), None, {**given, **made, **{n: (lambda r, n=n: getattr(r, f" {n}")) for n in _OURS if n not in columns}, **columns},
                   sampled, source, unit)

    def _over_samples(self, thing, parts, d: _Dealt, first, *still) -> tuple:
        """The places, the speeds, the normals and the ways across at each moment of the samples, for `Rows._make`."""
        moving = [k for k, p in enumerate(parts) if not p.keeps and p.node.shape is not None]
        node = parts[moving[0]].node
        step, count = node.shape.step, len(node.shape.samples)
        time = node.base("sample_time")
        for k in moving[1:]:
            n = parts[k].node
            if (n.shape.step, len(n.shape.samples)) != (step, count) or n.base("sample_time") is not time and n.base("sample_time") != time:
                _refuse("NOT_DRAWN_YET", f"Rows.on({thing!r}): its parts are data over time with moments of their own each: make rows on each by itself.")
        place, normal, way = (np.broadcast_to(a.astype(np.float32), (count, *a.shape)).copy() for a in still)
        speed, carried, straight = None, {}, []
        for k in moving:
            mine = np.flatnonzero(d.part == k)
            if len(mine):
                p, v, n, w, values, extra = self._sample_places(parts[k], d.triangle[mine] - first[k], d.shares[mine], still[2][mine])
                place[:, mine], way[:, mine] = p, w
                if n is not None:
                    normal[:, mine] = n
                for name, a in extra.items():
                    if name not in carried:
                        carried[name] = np.zeros_like(place)
                    carried[name][:, mine] = a
                if v is None:
                    straight.append(k)
                else:
                    speed = np.zeros_like(place) if speed is None else speed
                    speed[:, mine] = v
                for i, name in enumerate(node.shape.names if len(moving) == 1 else ()):
                    if name.isidentifier() and name not in (*_OURS, *_GIVEN, *self._stated, *self._line_columns):
                        carried[name] = np.zeros((count, len(d.part), 1), np.float32)
                        carried[name][:, mine] = values[..., i: i + 1]
                if len(parts) == 1 and node.shape_value in node.shape.names and "value" not in self._stated:  # the number that it is coloured by
                    i = node.shape.names.index(node.shape_value)
                    carried["value"] = values[..., i: i + 1].astype(np.float32)
        out = {"its place": place, "its normal": normal, "its way": way, **({} if speed is None else {"its speed": speed}), **carried}
        if speed is not None and straight:
            self._straight = tuple(straight)
            for rate, name in self._rates.items():
                if rate in out:
                    out[f"{name} straight"] = out[name]
        return Fraction(FLICKS_PER_SECOND, step), out, None, node.read("sample_time")

    @staticmethod
    def _along_slopes(parts, d: _Dealt, uv, ways) -> tuple:
        """The two numbers by which the way across is made of a formula's two slopes."""
        a, b = np.ones(len(d.part)), np.zeros(len(d.part))
        for k, p in enumerate(parts):
            mine = d.part == k
            if p.formula and mine.any():
                du, dv = (_over(s, [uv[mine, 0], uv[mine, 1]]) for s in _slopes(p.node.components))
                w = ways[mine]
                uu, uv_, vv, uw, vw = ((x * y).sum(1) for x, y in ((du, du), (du, dv), (dv, dv), (du, w), (dv, w)))
                det = uu * vv - uv_ * uv_
                with np.errstate(all="ignore"):
                    found = (uw * vv - vw * uv_) / det, (vw * uu - uw * uv_) / det
                good = np.isfinite(found).all(0)
                a[mine], b[mine] = np.where(good, found[0], 1.0), np.where(good, found[1], 0.0)
        return a, b

    # What a row reads: ours, by a name with a space before it or where theirs is being made.
    def _by_name(self, name: str) -> str:
        if name in _OURS and (name in self._making or name not in self._stated):
            return _OURS[name]
        if name.startswith(" "):
            return _OURS[name[1:]]
        return f"{name} of the thing" if name in self._making and name in self._stated and any(c.name == f"{name} of the thing" for c in self.table.columns) else name

    def _column(self, name: str) -> tuple[str, int]:
        if name in self._lacks and name not in self._making and name not in self._stated and all(c.name != name for c in self.table.columns):
            _refuse("ROWS_ON_INVALID", f"r.{name} of {self._who}({self._thing}): {self._lacks[name]}.", None if self._who != "Rows.on" else
                    "Give the mesh its uvs=, a pair for each vertex." if name == "uv" else "Give the mesh its values=, a number for each vertex, and a color=.")
        return super()._column(name)

    def _word(self, name: str) -> str:
        return name.removesuffix(" on it")

    def _pictured(self, picture, alpha: bool) -> str:
        """The column of a picture's colours at the rows' u and v, or of how opaque it is there, made where it is first read."""
        if self._uv is None:
            _refuse("ROWS_ON_INVALID", f"r.image(...) of {self._who}({self._thing}): {self._lacks['uv']}.")
        if id(picture) not in self._images_read:
            self._images_read[id(picture)] = len(self._images_read), picture
            got = _seen(picture, self._parts, self._on_part, self._uv)
            k = self._images_read[id(picture)][0]
            self.table.constant(f"image {k}", encoded(got[:, :3]), "color")
            self.table.constant(f"image {k} alpha", got[:, 3:], "number")
        return f"image {self._images_read[id(picture)][0]}{' alpha' if alpha else ''}"

    def _read(self, name: str) -> tuple:
        kind, width = self._column(name)
        return tuple(self.table.cell(name, k) for k in range(width))

    def _vector(self, name, part, order):
        v = self._read(name)
        if self._straight and any(c.name == f"{name} straight" for c in self.table.columns):
            return tuple(_by_part(part, order, [b if k in self._straight else a for k in order]) for a, b in
                         zip(v, self._read(f"{name} straight"), strict=True))
        return v

    def _local(self, part, order, place, normal, way):
        return place, normal, way

    def _own(self) -> tuple:
        """Place, normal and the way across, in the scene."""
        if "_owned" in self.__dict__:
            return self._owned
        part = self.table.cell("its part") if len(self._parts) > 1 else None
        out, rigid = [], [p for p in self._parts if not p.formula]
        if rigid:
            worlds = [_world(p.node) for p in rigid]
            order = [k for k, p in enumerate(self._parts) if not p.formula]
            A = tuple(tuple(_by_part(part, order, [w[i][j] for w in worlds]) for j in range(4)) for i in range(3))
            place, normal, way = (self._vector(n, part, order) for n in ("its place", "its normal", "its way"))
            place, normal, way = self._local(part, order, place, normal, way)
            out.append((order, (tuple(add(_dot(r[:3], place), r[3]) for r in A), _with_normals(A, normal), _linear(A, way))))
        for k, p in enumerate(self._parts):
            if p.formula:
                A, (u, v), (a, b) = _world(p.node), self._read("its u and v"), self._read("its slopes")
                c, (du, dv) = p.node.components[:3], _slopes(p.node.components)
                at = lambda of: tuple(X.substitute(tuple(map(X.lift, of)), {0: u, 1: v}))  # noqa: E731, B023
                du, dv = at(du), at(dv)
                out.append(([k], (tuple(add(_dot(r[:3], c), r[3]) for c in [at(c)] for r in A), _with_normals(A, _cross(du, dv)),
                                  _linear(A, tuple(add(mul(a, x), mul(b, y)) for x, y in zip(du, dv, strict=True))))))
        if len(out) == 1:
            got = out[0][1]
        else:
            which = {k: i for i, (order, _) in enumerate(out) for k in order}
            got = tuple(tuple(_chosen(part, [out[which[k]][1][q][i] for k in range(len(self._parts))]) for i in range(3)) for q in range(3))
        self._owned = got
        return got

    def _place(self, r) -> tuple:
        place = self._own()[0]
        off = self._offset(_Bare(self)) if callable(self._offset) else self._offset
        if not is_expr(off) and off == 0:
            return place
        return tuple(add(p, mul(mul(off, r.grown), n)) for p, n in zip(place, self._read(_OURS["normal"]), strict=True))

    def _normal(self, r) -> tuple:
        n = _unit(self._own()[1], (0.0, 0.0, 1.0))
        if self._side is None:
            return n
        there = X.lift(_dot(n, tuple(add(c, mul(-1.0, p)) for c, p in zip(self._side, self._own()[0], strict=True)))) < 0
        return tuple(X.where(there, mul(-1.0, c), c) for c in n)

    def _way_said(self, said, r, what: str) -> tuple:
        if callable(said):
            said = said(r)
        v = tuple(as_point(said, f"Rows.on({what}=...)"))
        if not any(map(is_expr, v)):
            v = np.array(v, float)
            if not np.linalg.norm(v) > 0:
                _refuse("ROWS_ON_INVALID", f"Rows.on({what}=...): a direction, not a point without one.")
            return tuple((v / np.linalg.norm(v)).tolist())
        return _unit(v, (0.0, 0.0, 1.0))

    def _turn(self, r) -> tuple:
        normal, way = self._read(_OURS["normal"]), _unit(self._own()[2], (1.0, 0.0, 0.0))
        z = normal if self._up is None else self._way_said(self._up, r, "up")
        level = lambda v: tuple(add(c, mul(mul(-1.0, _dot(z, v)), k)) for c, k in zip(v, z, strict=True))  # noqa: E731
        # Of a way that goes straight along the up nothing lies across: some other does.
        x = _unit(level(way), _unit(level(_beside(z)), (1.0, 0.0, 0.0)), 1e-6)
        if self._along is not None:
            x = _unit(level(self._way_said(self._along, r, "along")), x, 1e-6)
        return quaternion_of(x, _cross(z, x), z)

    def _grown(self, r):
        """How much its part has grown since that line."""
        part = self.table.cell("its part") if len(self._parts) > 1 else None
        grown = []
        for p in self._parts:
            A = _world(p.node)
            c = [tuple(A[i][j] for i in range(3)) for j in range(3)]
            grown.append(abs(_dot(_cross(c[0], c[1]), c[2])) / float(abs(np.linalg.det(p.stands[:3, :3]))))
        return _by_part(part, list(range(len(grown))), grown) ** (1 / 3)


def _whole(thing, parts: list[_Part]) -> list[_Part]:
    """The parts as bodies that keep their form; one that doesn't is refused."""
    for p in parts:
        if p.node.shape is not None or p.node.mesh is None and any(_follows(X.lift(c)) for c in p.node.components[:3]):
            _refuse("NOT_DRAWN_YET", f"Rows.inside({thing!r}): the form of its {p.node.type_name} changes by itself as the film plays, and what is inside a "
                    "thing goes along only with one that is moved, turned, grown or bent yet.", "Rows.on lies on the skin of such a thing and stays there.")
    return [p._replace(keeps=True) for p in parts]


def _follows(e: X.Expr) -> bool:
    """Whether it reads the time, or what a node or a table has."""
    seen, stack = set(), [e]
    while stack:
        if id(x := stack.pop()) not in seen:
            if x.op in (X.Op.Time, X.Op.Read, X.Op.Column):
                return True
            seen.add(id(x))
            stack.extend(x.args)
    return False


def _seen_from(side) -> tuple | None:
    """The point of the scene towards which `side=` has the normals look: a camera's, a thing's, or itself."""
    from .camera import Camera, _seen_point

    if side is None:
        return None
    return tuple(side.node.read_world(12 + k) for k in range(3)) if isinstance(side, Camera) else tuple(_seen_point(side))


def _combed(thing, parts: list[_Part], d: _Dealt, first, along, columns: dict, seed: int, uv, extra=None) -> np.ndarray | None:
    """The way that each lies, in the scene at this line, which then goes with the thing: a direction, one a row, or the way in
    which its own `u` or `v` grows there. None for what the scene says at each moment."""
    if along is None:
        return None
    if callable(along):
        row = _Still(thing, parts, d, columns, seed)
        if extra:
            row._arrays.update(extra)
        try:
            v = [X.lift(c) for c in as_point(along(row), "Rows.on(along=...)")]
        except _Live:
            return None
        got = None if any(_follows(c) for c in v) else _over(v, row._params)
        return got if got is None or np.isfinite(got).all() else None
    if not isinstance(along, str) and np.ndim(along) == 2:
        v = np.asarray(along, float)
        if v.shape != (len(d.part), 3):
            _refuse("ROWS_ON_INVALID", f"Rows.on(along=...): {v.shape} numbers for {len(d.part)} rows; a direction of three for each, or one for all.")
        return v
    if not isinstance(along, str):
        v = as_point(along, "Rows.on(along=...)")
        if any(map(is_expr, v)):
            return None
        if not any(map(float, v)):
            _refuse("ROWS_ON_INVALID", "Rows.on(along=...): a direction, not a point without one.")
        return np.broadcast_to(np.array(v, float), (len(d.part), 3))
    if along not in ("u", "v"):
        _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, along={along!r}): a direction, 'u' or 'v', along which the surface's own u or v grows, or a "
                "function of the row.")
    if len(d.part) and d.triangle[0] < 0:
        _refuse("ROWS_ON_INVALID", f"Rows.inside({thing!r}, along={along!r}): u and v are of what lies on a thing, by Rows.on, and these are inside it.",
                "Give a direction, along=P.IN, or a function of the row.")
    if any(p.uvs is None for p in parts):
        _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, along={along!r}): it has no u and v.", "Give a direction, along=P.IN, or the mesh its uvs=.")
    out = np.zeros((len(d.part), 3))
    for k, p in enumerate(parts):
        mine = d.part == k
        if p.formula:
            if (way := _over(_slopes(p.node.components)[along == "v"], [uv[mine, 0], uv[mine, 1]])) is not None:
                out[mine] = np.where(np.isfinite(way), way, 0) @ p.stands[:3, :3].T
            continue
        t = d.triangle[mine] - first[k]
        q, w = p.corners[t] @ p.stands[:3, :3].T, p.uvs[t]
        a, b = q[:, 1] - q[:, 0], q[:, 2] - q[:, 0]
        (x, z), (y, u) = ((w[:, i] - w[:, 0]).T for i in (1, 2))
        # The way in which this one grows and the other does not; a mirrored triangle's goes with its own.
        out[mine] = ((u * np.sign(x * u - y * z))[:, None] * a - (z * np.sign(x * u - y * z))[:, None] * b if along == "u" else
                     (x * np.sign(x * u - y * z))[:, None] * b - (y * np.sign(x * u - y * z))[:, None] * a)
    long = np.linalg.norm(out, axis=1, keepdims=True)
    return np.where(long > 0, out / np.where(long > 0, long, 1), _across(d.normal, d.chance[:, 1] * 2 * math.pi))


def _times(v: tuple, by) -> tuple:
    return tuple(mul(c, by) for c in v)


def _beside(z) -> tuple:
    """A direction that is not that of `z`."""
    flat = abs(X.lift(z[0])) < .8
    return X.where(flat, 1.0, 0.0), X.where(flat, 0.0, 1.0), 0.0


def _by_part(part, order: list, values: list):
    """`values` of the parts `order` by the row's part; what others have there is never read."""
    if part is None or len(values) == 1:
        return values[0]
    known = dict(zip(order, values, strict=True))
    return _chosen(part, [known.get(k, values[0]) for k in range(max(order) + 1)])


def _across(n: np.ndarray, turn: np.ndarray) -> np.ndarray:
    """A direction square to each of `n`, turned about it."""
    a = np.where(np.abs(n[:, :1]) < .8, [[1.0, 0, 0]], [[0, 1.0, 0]])
    a = a - n * (a * n).sum(1, keepdims=True)
    a /= np.linalg.norm(a, axis=1, keepdims=True)
    return a * np.cos(turn)[:, None] + np.cross(n, a) * np.sin(turn)[:, None]


def stand(compiler) -> None:
    """Has the copies that lie on things stand in the scene itself, whatever holds them and whatever moves them: their rows say where
    they are there, and one turn and size a row could not undo a group that is mirrored or stretched."""
    stack, seen = [compiler.core.root], set()
    while stack:
        n = stack.pop()
        if id(n) in seen:
            continue
        seen.add(id(n))
        stack.extend((*n.children, *n.named()))
        if getattr(n, "lies_on", None):
            if outlines := getattr(getattr(n, "table", n), "row_outlines", ()):
                from .along import check_outlines

                check_outlines(compiler, n, outlines)
            _undo(n)


def _undo(node) -> None:
    """Has `node` undo what holds it."""
    for c in node.clips():
        if c.prop.name in PLACING:
            node.drop_clip(c)
    node.replace_stated_properties({k: v for k, v in node.stated_properties().items() if k not in PLACING})
    frame = up = node.parent
    while frame is not None and not isinstance(frame, Copies):
        frame = frame.parent
    while up is not frame and not any(up.clips(p) or p in up.stated_properties() for p in PLACING):
        up = up.parent
    if up is frame:
        return
    A = world_linear(up, frame=frame)
    there = abs(_dot(_cross(A[:, 0], A[:, 1]), A[:, 2])) > 0  # what is pressed flat is not undone: the copies are then as small as nothing
    back = inverse(np.array([[X.where(there, A[i, j], float(i == j)) for j in range(3)] for i in range(3)], dtype=object))
    node.rotation, node.angle, node.skew, size = standing(back)
    node.scale = tuple(X.where(there, v, 0.0) for v in size)
    node.translation = tuple(mul(-1.0, _dot(r, [up.read_world(12 + k, frame=frame) for k in range(3)])) for r in back)


def on(thing, count=None, *, gap=None, clear_of=None, where=None, at=None, up=None, along=None, offset=0.0, side=None, seed: int = 0, source=None, unit=None, **columns) -> OnRows:
    if columns.get("uv", 0) is None:
        del columns["uv"]
    if clear_of is not None and gap is None:
        _refuse("ROWS_ON_INVALID", "Rows.on(clear_of=...): say how far the others have to stay away, gap=.1.")
    count, gap = _asked("on", thing, count, gap, where, at if callable(columns.get("uv", len)) else 0)
    return OnRows(thing, count, gap=gap, clear_of=clear_of, where=where, at=at, up=up, along=along, offset=offset, side=side, seed=int(seed), source=source, unit=unit, columns=columns)


def inside(thing, count=None, *, gap=None, where=None, at=None, up=None, along=None, seed: int = 0, source=None, unit=None, **columns) -> OnRows:
    for name in ("offset", "side", "uv"):
        if name in columns and not (name == "uv" and callable(columns[name])):
            raise TypeError(f"Rows.inside({name}=...): that is said of rows on a surface, Rows.on")
    count, gap = _asked("inside", thing, count, gap, where, at)
    return OnRows(thing, count, gap=gap, where=where, at=at, up=up, along=along, offset=0.0, side=None, seed=int(seed), source=source, unit=unit, columns=columns,
                  within=True)


def _asked(word: str, thing, count, gap, where, at) -> tuple[int | None, float | None]:
    from palladion.mobject.handle import Mobject

    who, places = f"Rows.{word}", "at=points or uv=pairs" if word == "on" else "at=points"
    if not isinstance(thing, Mobject):
        raise TypeError(f"{who}({thing!r}): a thing of the 3D scene for the rows to {'lie on' if word == 'on' else 'be in'}: a solid, a mesh, a model, a group")
    if count is None and gap is None and at is None:
        raise TypeError(f"{who}(thing): say how many, {who}(thing, 400), or how near two may come, gap=.1, which gives as many as fit, or which places, {places}")
    if count is not None and (isinstance(count, bool) or int(count) != count or count < 1):
        raise ValueError(f"{who}(thing, {count!r}): how many, a whole number of at least 1")
    if gap is not None and not (isinstance(gap, (int, float, np.floating)) and 0 < gap < math.inf):
        raise ValueError(f"{who}(gap={gap!r}): how near two may come, a number above 0")
    if where is not None and not callable(where):
        raise TypeError(f"{who}(where=...): a function of a row that gives a condition or a share, where=lambda r: r.{'normal[2] > .8' if word == 'on' else 'depth > .1'}")
    return None if count is None else int(count), None if gap is None else float(gap)


__all__ = ["OnRows", "inside", "on", "stand"]
