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
    values: np.ndarray | None  # n x 3
    colors: np.ndarray  # n x 3 x 3, linear
    member: int  # which of the thing's own it belongs to
    numbers: np.ndarray | None  # n x 3 x how many: a simulation's
    round: bool  # whether its triangles stand for a round thing, which more of them come nearer to (`roundness.py`)

    @property
    def formula(self) -> bool:
        return self.node.mesh is None


# -- the thing as it stands ------------------------------------------------------------------------------
def _parts(thing) -> list[_Part]:
    from .copies import Copies as Copied

    out, state = [], at_line.script()
    of = {id(h): k for k, m in enumerate(thing.submobjects) for h in m.get_family()}
    handled = {id(h.node) for h in thing.get_family()}
    for h in thing.get_family():
        if isinstance(h, Copied):
            _refuse("NOT_DRAWN_YET", f"Rows.on({thing!r}): it holds copies, and rows don't lie on copies yet.", "Name what else is in it.")
        node = (h if state is None else state.state(h)).node
        for n, real in _surfaces(node, h.node, handled):
            if (part := _part(thing, n, real, of.get(id(h), 0))) is not None:
                out.append(part)
    if not out:
        _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}): it has no surface to lie on: a solid, a mesh, a model, a formula's surface, or a "
                "group of them.")
    if len(out) > _MOST_PARTS:
        _refuse("NOT_DRAWN_YET", f"Rows.on({thing!r}): it has {len(out)} parts, each of which may move by itself, and rows lie on "
                f"{_MOST_PARTS} at the most yet.", "Name the part they are to lie on, or make one mesh of it.")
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


def _part(thing, node: Surface, real: Surface, member: int) -> _Part | None:
    from palladion.flow import start

    stands = np.vstack([start.stands(node), (0, 0, 0, 1)])
    if not np.isfinite(stands).all():
        _refuse("NOT_DRAWN_YET", f"Rows.on({thing!r}): where it stands at this line follows a value that is known only as the film plays, so its "
                "sizes are not known here.", "Make the rows before it is given that place: they stay on it.")
    colors = numbers = None
    if node.mesh is None:
        found = _of_formula(node)
        if found is None:
            _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}): the shape of {node.type_name} at this line is known only as the film plays.")
        corners, normals, uvs = found
        values = None
    else:
        points, tri = node.mesh[0].reshape(-1, 3), node.mesh[1].reshape(-1, 3)
        if node.shape is None:
            corners, normals = points[tri], node.mesh[2].reshape(-1, 3)[tri] if node.mesh[2].size else None
        elif (found := _then(node)) is None:
            _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}): how far along its samples it is at this line is known only as the film plays.")
        else:
            corners, normals, numbers = found
        uvs = None if node.uvs is None else node.uvs.reshape(-1, 2)[tri]
        values = None if node.values is None else node.values.reshape(-1)[tri]
        colors = None if node.colors is None else node.colors.reshape(len(points), -1)[tri][..., :3]
    if not len(corners):
        return None
    flat = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0])
    if normals is None:
        normals = np.repeat(flat[:, None], 3, 1)
    if colors is None:
        base = start.starts(node.base("base_color"))
        colors = np.broadcast_to(np.ones(3) if base is None else np.array(base), (len(corners), 3, 3))
    return _Part(real, stands, corners, normals, uvs, values, colors, member, numbers,
                 node.rounder is not None and node.values is None and node.colors is None)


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


# -- the deal --------------------------------------------------------------------------------------------
class _Dealt(NamedTuple):
    part: np.ndarray
    triangle: np.ndarray  # among all of them
    shares: np.ndarray  # n x 3
    place: np.ndarray  # in the scene at this line
    normal: np.ndarray
    chance: np.ndarray  # n x 2: the row's own number, and its turn


class _Deal:
    """Candidates one after another, each from the seed and its number alone."""

    def __init__(self, parts: list[_Part], seed: int):
        self.random, self.parts = np.random.Generator(np.random.PCG64(seed)), parts
        corners, normals, part = [], [], []
        for k, p in enumerate(parts):
            M = p.stands[:3, :3]
            corners.append(p.corners @ M.T + p.stands[:3, 3])
            normals.append(p.normals @ np.array(_cofactors(M)))
            part.append(np.full(len(p.corners), k))
        self.corners, self.normals, self.part = np.concatenate(corners), np.concatenate(normals), np.concatenate(part)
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


def _dealt(thing, parts: list[_Part], count: int | None, gap: float | None, where, seed: int) -> _Dealt:
    deal = _Deal(parts, seed)
    if not deal.area > 0:
        _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}): it has no area as it stands at this line.")
    apart, got, tried = None if gap is None else _Apart(gap), [], 0
    have = 0
    while count is None or have < count:
        n = 4096 if count is None else max(1024, 2 * (count - have))
        n = max(n, min(tried, 1 << 20))
        d = deal.more(n)
        tried += n
        if where is not None:
            d = _kept(d, _wanted(thing, parts, d, where))
        if apart is not None:
            d = _kept(d, apart.take(d))
        got.append(d)
        have += len(d.part)
        if count is None and len(d.part) < .01 * have and tried >= 24 * have or count is not None and have < count and tried > _TRIES * max(count, 1024):
            break
        if count is None and tried > 4096 and have == 0:
            break
    out = _joined(*got)
    if count is not None and have < count or have == 0:
        why = " with ".join(w for w in ("" if where is None else "that where=", "" if gap is None else f"the gap of {gap:g}") if w) or "it"
        _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, {'' if count is None else count}): {have} fit {why}.",
                "Ask for fewer, a smaller gap=, or no count, which gives as many as fit.")
    return out if count is None else _kept(out, slice(count))


def _nearest(points: np.ndarray, corners: np.ndarray) -> tuple:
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


def _stated(thing, parts: list[_Part], count: int | None, at, uv, seed: int) -> _Dealt:
    """Rows at places that the author has: the nearest on the thing to points of the scene, or by a surface's own u and v."""
    name, width = ("at", 3) if uv is None else ("uv", 2)
    try:
        given = np.array(at if uv is None else uv, float)
    except (TypeError, ValueError):
        given = np.zeros(0)
    if given.ndim != 2 or given.shape[1] != width or not len(given) or not np.isfinite(given).all():
        _refuse("ROWS_ON_INVALID", f"Rows.on({name}=...): {'points of the scene, a row of x, y, z' if uv is None else 'places as rows of u and v'} "
                f"for each{'' if uv is None else ', or a function of the row, which is a column'}.")
    if count not in (None, len(given)):
        _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, {count}, {name}=...): {name}= has {len(given)} places, and so many rows there are.", "Leave the count out.")
    deal = _Deal(parts, seed)
    if uv is None:
        t, shares, _ = _nearest(given, deal.corners)
    else:
        if len(parts) > 1 or parts[0].uvs is None:
            _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, uv=...): " + (f"it has {len(parts)} parts, each with a u and v of its own." if len(parts) > 1 else "it has no u and v."),
                    "Name the part that they are on." if len(parts) > 1 else "Give the places by at=points.")
        flat = np.pad(parts[0].uvs, ((0, 0), (0, 0), (0, 1)))
        t, shares, far = _nearest(np.pad(given, ((0, 0), (0, 1))), flat)
        low, high = parts[0].uvs.min((0, 1)), parts[0].uvs.max((0, 1))
        # Beside a pole its triangles leave gaps in u and v; a place far from any is on no part of the surface.
        off = np.flatnonzero((far > .05 * (high - low).max()) | (np.maximum(low - given, given - high) > 1e-6 * (high - low)).any(1))
        if len(off):
            k = off[0]
            _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, uv=...): row {k}, at ({given[k, 0]:g}, {given[k, 1]:g}), is not on it: its u goes from "
                    f"{low[0]:g} to {high[0]:g} and its v from {low[1]:g} to {high[1]:g}.")
    return deal.laid(t, shares, deal.random.random((len(t), 5))[:, 3:])


def _below(skin: np.ndarray, at: np.ndarray, asked: str = "r.inside_by") -> np.ndarray:
    """How far each place is from a skin, whichever way its triangles run."""
    make, ask = (builder.compiled(name) for name in ("body_depth", "depths"))
    if make is None:
        raise RuntimeError(f"{asked} is worked out by the SDK's compiled part, and this tree has none that fits: build the release preset")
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
    """Whether each place lies within another of the thing's own: how often a line from there goes through its skin. `far`: how
    far below that it lies, below the furthest of several, and 0 outside."""
    way = np.linalg.qr(np.array([(.3713, .5571, .7429), (.1, 1, .2), (1, .1, .3)]).T)[0].T  # its first is the line's, along no axis
    at = d.place @ way.T
    member, through = np.array([p.member for p in parts])[d.part], np.zeros(len(at), float if far else bool)
    for m in sorted({p.member for p in parts}):
        mine = np.flatnonzero(member != m)
        q = np.concatenate([(p.corners @ p.stands[:3, :3].T + p.stands[:3, 3]) @ way.T for p in parts if p.member == m])
        low, high = q.min((0, 1)), q.max((0, 1))
        mine = mine[((at[mine] >= low) & (at[mine] <= high)).all(1)]
        if not len(mine):
            continue
        n = max(1, min(256, int(math.sqrt(len(q)))))  # cells across the line, each with the triangles over it
        size = np.maximum(high[1:] - low[1:], 1e-300) / n
        cell = lambda p: np.clip(((p - low[1:]) / size).astype(int), 0, n - 1)  # noqa: E731
        first, last = cell(q[:, :, 1:].min(1)), cell(q[:, :, 1:].max(1))
        wide = last - first + 1
        many = wide.prod(1)
        t = np.repeat(np.arange(len(q)), many)
        k = np.arange(len(t)) - np.repeat(np.cumsum(many) - many, many)
        key = (first[t, 0] + k // wide[t, 1]) * n + first[t, 1] + k % wide[t, 1]
        order = np.argsort(key, kind="stable")
        t, key = t[order], key[order]
        own = cell(at[mine, 1:]) @ (n, 1)
        a, b = np.searchsorted(key, own, "left"), np.searchsorted(key, own, "right")
        i = np.repeat(np.arange(len(mine)), b - a)
        t = t[np.arange(len(i)) - np.repeat(np.cumsum(b - a) - (b - a), b - a) + np.repeat(a, b - a)]
        p, c = at[mine[i]], q[t]
        side = np.stack([_turning(c[:, j, 1:], c[:, (j + 1) % 3, 1:], p[:, 1:]) for j in range(3)], 1)  # the shares of the corner opposite
        hit = (side > 0).all(1) | (side < 0).all(1)
        whole = np.where(hit, side.sum(1), 1)
        beyond = hit & ((side[:, 1] * c[:, 0, 0] + side[:, 2] * c[:, 1, 0] + side[:, 0] * c[:, 2, 0]) / whole > p[:, 0])
        within = np.bincount(i[beyond], minlength=len(mine)) % 2 == 1
        if not far:
            through[mine] |= within
        elif len(mine := mine[within]):
            through[mine] = np.maximum(through[mine], _below(q, at[mine]))
    return through


def _turning(a: np.ndarray, b: np.ndarray, p: np.ndarray) -> np.ndarray:
    """Twice the area of a, b and p on the plane, below 0 where they go round clockwise."""
    return (b[:, 0] - a[:, 0]) * (p[:, 1] - a[:, 1]) - (b[:, 1] - a[:, 1]) * (p[:, 0] - a[:, 0])


class _Live(Exception):
    """What is asked of a row is known only as the film plays."""


class _Still:
    """A row as it stands at that line, before there is a table: its columns stand for `params`, an array each."""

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
        if name == "inside" and self._seed is None:
            return self._put(name, _inside(self._parts, self._d)) > .5
        if name == "inside_by" and self._seed is None:
            return self._put(name, _inside(self._parts, self._d, far=True))
        if name in self._arrays:
            return self._put(name, self._arrays[name])
        return self._none(name)

    def _none(self, name: str):
        raise _Live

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
        _refuse("ROWS_ON_INVALID", f"Rows.on(..., where=...): a row that is not chosen yet has {', '.join([*self._arrays, 'inside', 'inside_by'])}, and no {name!r}.")

    def random(self, name: str = ""):
        _refuse("ROWS_ON_INVALID", "Rows.on(..., where=...): a row that is not chosen yet has no random numbers but r.chance, as no row has a number yet.",
                "Give the share itself, from 0 to 1: where=lambda r: .3 leaves three in ten.")

    row = number = count = property(lambda self: self._none("number"))


def _wanted(thing, parts: list[_Part], d: _Dealt, where) -> np.ndarray:
    """Whom `where` leaves."""
    asked = _Candidate(thing, parts, d, {}, None)
    names = asked._arrays
    if len(parts) == 1 and parts[0].numbers is not None:  # a simulation's
        at = np.einsum("ni,nij->nj", d.shares, parts[0].numbers[d.triangle])
        names |= {n: at[:, i: i + 1] for i, n in enumerate(parts[0].node.shape.names)}
    share = where(asked)
    if isinstance(share, (tuple, list, np.ndarray)):
        _refuse("ROWS_ON_INVALID", "Rows.on(..., where=...): one condition for a row, or a share from 0 to 1; two conditions are (a) & (b), or P.expr.where(a, b, 0).")
    share = X.lift(share)
    share = X.where(share, 1.0, 0.0) if share.type == X.Type.Bool else share
    got = _over([share], asked._params)
    if got is None:
        _refuse("ROWS_ON_INVALID", "Rows.on(..., where=...) reads what is known only as the film plays. Who is there from moment to moment is a "
                "column of its own, shown=lambda r: ...")
    return got[:, 0] > np.modf(d.chance[:, 0] * 7919.0)[0]


def _of_parts(parts: list[_Part], d: _Dealt) -> dict:
    """Which of a group's things each lies on, and where in the own space of the surface there."""
    return {"part": np.array([p.member for p in parts], float)[d.part][:, None], "own": _own_places(parts, d.part, d.triangle, d.shares)}


def _laid(parts: list[_Part], d: _Dealt) -> tuple[dict, dict]:
    """What lies on the thing at each place: `uv`, `value` and `color`, sRGB. And why what is not there is not, by name."""
    first = np.cumsum([0] + [len(p.corners) for p in parts])
    out, why = {}, {}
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
                    a[mine] = np.einsum("ni,nij->nj", d.shares[mine], of.reshape(-1, 3, width)[d.triangle[mine] - first[k]])
            out[name] = a
    if "colors" in out:
        c = np.maximum(out["colors"], 0)
        out["colors"] = np.where(c <= 0.0031308, 12.92 * c, 1.055 * c ** (1 / 2.4) - 0.055)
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


def _by_samples(part: _Part, triangle: np.ndarray, shares: np.ndarray, way: np.ndarray) -> tuple:
    """Of places on a mesh whose points are data over time, in its own space, moments by rows by 3: where they are, how fast they
    go there (None where it goes straight from one moment to the next), the normals, the way across, laid by the triangle, and the
    values of its points."""
    shape, node = part.node.shape, part.node
    c = shape.constant
    mine = c.vertices[c.indices[triangle]]  # which points
    mixed = lambda a: np.einsum("ni,nij->nj", shares, a[mine])  # noqa: E731
    out: tuple = [], [], [], [], []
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
        out[2].append(np.einsum("ni,nij->nj", shares, _corner_normals(c, m)[triangle]))
        if "values" in m:
            out[4].append(mixed(m["values"]))
        q = p[mine]
        w = by[0] * (q[:, 1] - q[:, 0]) + by[1] * (q[:, 2] - q[:, 0])
        out[3].append(w / np.maximum(np.linalg.norm(w, axis=1, keepdims=True), 1e-300))
    if len(out[1]) != len(out[0]):
        out[1].clear()
    return tuple(np.array(a, np.float32) if a else None for a in out)


class _Bare(Row):
    """The row that `offset=` is asked with: its place is the one on the thing."""

    @property
    def place(self):
        return point(self._rows._own()[0])


class OnRows(Rows):
    """What `Rows.on` gives."""

    _rates = {"its speed": "its place"}
    _straight: tuple = ()  # the parts by samples that go straight from one moment to the next, beside others that don't

    def __init__(self, thing, count, *, gap, where, at, up, along, offset, side, seed, source, unit, columns: dict):
        self._thing, self._seed = repr(thing), seed
        uv = columns.pop("uv") if "uv" in columns and not callable(columns["uv"]) else None
        self._up, self._along, self._offset, self._side, self._stated = up, along, offset, _seen_from(side), set(columns)
        parts = self._parts = _parts(thing)
        if at is not None or uv is not None:
            if at is not None and uv is not None or gap is not None or where is not None:
                _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}): the places are given by {'at=' if uv is None else 'uv='}, so nothing is left for "
                        f"{'at=' if at is not None and uv is not None else 'gap=' if gap is not None else 'where='}.")
            d = _stated(thing, parts, count, at, uv, seed)
        else:
            d = _dealt(thing, parts, count, gap, where, seed)
            for name, v in columns.items() if count is None else ():
                if not callable(v) and np.ndim(v) and len(v) > 4 and len(v) != len(d.part):
                    _refuse("ROWS_ON_INVALID", f"Rows.on({thing!r}, gap={gap:g}, {name}=...): {name}= has {len(v)} values, and a gap alone gives as "
                            f"many rows as fit, here {len(d.part)}.", f"Say the count too, or give {name}= as a function of the row: "
                            f'{name}=lambda r: r.random("{name}").')
        self.lies_on, self.stood = tuple(p.node for p in parts), d.place
        (ours, self._lacks), first = _laid(parts, d), np.cumsum([0] + [len(p.corners) for p in parts])
        ours |= _of_parts(parts, d)
        ours = {n: a[:, 0] if a.shape[1] == 1 else a for n, a in ours.items()}
        ours["chance"] = d.chance[:, 0]
        if uv is not None:
            ours["uv"] = uv = np.asarray(uv, float)
        # In the space of its part: where it is, the normal, and a way that lies across, by which its turn about its own up holds.
        way = _across(d.normal, d.chance[:, 1] * 2 * math.pi)
        places, (normals, ways, own_uv) = ours["own"], (np.zeros((len(d.part), k)) for k in (3, 3, 2))
        for k, p in enumerate(parts):
            if p.formula:
                mine = d.part == k
                own_uv[mine] = np.einsum("ni,nij->nj", d.shares[mine], p.uvs[d.triangle[mine] - first[k]]) if uv is None else uv
        if (combed := _combed(thing, parts, d, first, along, columns, seed, own_uv)) is not None:
            way, self._along = combed, None
        for k, p in enumerate(parts):
            mine = d.part == k
            normals[mine] = np.einsum("ni,nij->nj", d.shares[mine], p.normals[d.triangle[mine] - first[k]])
            ways[mine] = way[mine] @ np.linalg.inv(p.stands[:3, :3]).T
        long = np.linalg.norm(normals, axis=1, keepdims=True)
        normals /= np.where(long > 0, long, 1)
        if len(parts) > 1:
            ours["its part"] = d.part.astype(np.int32)
        sampled = None
        if any(p.node.shape is not None for p in parts):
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
        moving = [k for k, p in enumerate(parts) if p.node.shape is not None]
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
                p, v, n, w, values = _by_samples(parts[k], d.triangle[mine] - first[k], d.shares[mine], still[2][mine])
                place[:, mine], normal[:, mine], way[:, mine] = p, n, w
                if v is None:
                    straight.append(k)
                else:
                    speed = np.zeros_like(place) if speed is None else speed
                    speed[:, mine] = v
                for i, name in enumerate(node.shape.names if len(moving) == 1 else ()):
                    if name.isidentifier() and name not in (*_OURS, *_GIVEN, *self._stated):
                        carried[name] = np.zeros((count, len(d.part), 1), np.float32)
                        carried[name][:, mine] = values[..., i: i + 1]
        out = {"its place": place, "its normal": normal, "its way": way, **({} if speed is None else {"its speed": speed}), **carried}
        if speed is not None and straight:
            self._straight, out["its place straight"] = tuple(straight), place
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
            _refuse("ROWS_ON_INVALID", f"r.{name} of Rows.on({self._thing}): {self._lacks[name]}.",
                    "Give the mesh its uvs=, a pair for each vertex." if name == "uv" else "Give the mesh its values=, a number for each vertex, and a color=.")
        return super()._column(name)

    def _word(self, name: str) -> str:
        return name.removesuffix(" on it")

    def _read(self, name: str) -> tuple:
        kind, width = self._column(name)
        return tuple(self.table.cell(name, k) for k in range(width))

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
            place, normal, way = (self._read(n) for n in ("its place", "its normal", "its way"))
            if self._straight:
                place = tuple(_by_part(part, order, [b if k in self._straight else a for k in order]) for a, b in
                              zip(place, self._read("its place straight"), strict=True))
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


def _combed(thing, parts: list[_Part], d: _Dealt, first, along, columns: dict, seed: int, uv) -> np.ndarray | None:
    """The way that each lies, in the scene at this line, which then goes with the thing: a direction, one a row, or the way in
    which its own `u` or `v` grows there. None for what the scene says at each moment."""
    if along is None:
        return None
    if callable(along):
        row = _Still(thing, parts, d, columns, seed)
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
        if isinstance(n, Copies) and n.lies_on:
            _undo(n)


def _undo(node: Copies) -> None:
    """Has `node` undo what holds it."""
    for c in node.clips():
        if c.prop.name in PLACING:
            node.drop_clip(c)
    node.replace_stated_properties({k: v for k, v in node.stated_properties().items() if k not in PLACING})
    up = node.parent
    while up is not None and not any(up.clips(p) or p in up.stated_properties() for p in PLACING):
        up = up.parent
    if up is None:
        return
    A = world_linear(up)
    there = abs(_dot(_cross(A[:, 0], A[:, 1]), A[:, 2])) > 0  # what is pressed flat is not undone: the copies are then as small as nothing
    back = inverse(np.array([[X.where(there, A[i, j], float(i == j)) for j in range(3)] for i in range(3)], dtype=object))
    node.rotation, node.angle, node.skew, size = standing(back)
    node.scale = tuple(X.where(there, v, 0.0) for v in size)
    node.translation = tuple(mul(-1.0, _dot(r, [up.read_world(12 + k) for k in range(3)])) for r in back)


def on(thing, count=None, *, gap=None, where=None, at=None, up=None, along=None, offset=0.0, side=None, seed: int = 0, source=None, unit=None, **columns) -> OnRows:
    from palladion.mobject.handle import Mobject

    if not isinstance(thing, Mobject):
        raise TypeError(f"Rows.on({thing!r}): a thing of the 3D scene for the rows to lie on: a solid, a mesh, a model, a group")
    if count is None and gap is None and at is None and callable(columns.get("uv", len)):
        raise TypeError("Rows.on(thing): say how many, Rows.on(thing, 400), or how near two may come, gap=.1, which gives as many as fit, or "
                        "which places, at=points or uv=pairs")
    if count is not None and (isinstance(count, bool) or int(count) != count or count < 1):
        raise ValueError(f"Rows.on(thing, {count!r}): how many, a whole number of at least 1")
    if gap is not None and not (isinstance(gap, (int, float, np.floating)) and 0 < gap < math.inf):
        raise ValueError(f"Rows.on(gap={gap!r}): how near two may come, a number above 0")
    if where is not None and not callable(where):
        raise TypeError("Rows.on(where=...): a function of a row that gives a condition or a share, where=lambda r: r.normal[2] > .8")
    return OnRows(thing, None if count is None else int(count), gap=None if gap is None else float(gap), where=where, at=at, up=up, along=along,
                  offset=offset, side=side, seed=int(seed), source=source, unit=unit, columns=columns)


__all__ = ["OnRows", "on", "stand"]
