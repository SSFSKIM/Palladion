"""Forms worked out from other forms when the scene is built (docs/doperpowers/specs/2026-12-28-modelling-by-script.md): a
solid as a distance, what is made of such by arithmetic, and the mesh of one.

A `Form` answers for places how far outside of it they lie, below 0 inside, and which way is out there. The ready-made solids
answer by a formula (`depth.py`), what consists of triangles by those and by the normals that it is drawn with
(cpp/eval/forms.cpp), so that a round thing given by triangles leaves none of their facets on what is made of it."""

from __future__ import annotations

import math
from typing import Callable, NamedTuple

import numpy as np

from palladion.core import Surface
from palladion.expr import call_site
from palladion.ir import builder
from palladion.mobject import bending, frame, membership

_MOST = 600_000  # cells of a mesh that nobody said the fineness of
_WIDE = 1.757  # how wide a seam is for each metre of its radius: so that where two walls meet squarely the hollow is as deep as the arc's


def refuse(message: str, fix: str | None = None):
    from palladion.ir.diagnostics import DiagnosticError

    raise DiagnosticError("SURFACE_MESH_INVALID", message, *call_site(), fix=fix)


def compiled(name: str) -> Callable:
    f = builder.compiled(name)
    if f is None:
        raise RuntimeError("forms are worked out by the SDK's compiled part, and this tree has none that fits: build the release preset")
    return f


def unit(v: np.ndarray) -> np.ndarray:
    return v / np.maximum(np.sqrt((v * v).sum(-1, keepdims=True)), 1e-300)


class Form(NamedTuple):
    at: Callable  # places (n x 3) -> how far outside of it (n) and the way out there (n x 3), or None with `way=False`
    low: np.ndarray
    high: np.ndarray
    fine: float | None = None  # the smallest radius that it has, if anybody said one

    @property
    def size(self) -> float:
        return float(np.linalg.norm(self.high - self.low))


# -- what stands in a scene, as a form -------------------------------------------------------------------------------------------
def _placed(m) -> np.ndarray:
    """From the space of the node of `m` to the scene, as `m` stands now."""
    groups = frame.Frame(m.node).map_groups([(membership._PROBE.copy(), (None, None, None))])
    (a, off), = membership.to_scene(m, groups)
    if a.dtype == object or any(c is not None for c in off):
        refuse(f"a {type(m).__name__} whose place, turn or size follows a value has no one form: make it with numbers, and move what comes out")
    out = np.eye(4)
    out[:3, :3], out[:3, 3] = (a[1:] - a[0]).T, a[0]
    return out


def of_triangles(points, normals, triangles, fine=None, straight: bool = False) -> Form:
    """`straight`: the way out is the straight one from the nearest point, for what lies at some distance round it."""
    points, normals = np.ascontiguousarray(points, np.float64), np.ascontiguousarray(normals, np.float64)
    made, ask = compiled("skin")(points, normals, np.ascontiguousarray(triangles, np.uint32)), compiled("skin_at")

    def at(p, way=True):
        away, out = ask(made, np.ascontiguousarray(p, np.float64), straight)
        return np.frombuffer(away), np.frombuffer(out).reshape(-1, 3)

    return Form(at, points.min(0), points.max(0), fine)


def _by_formula(deep, size: float) -> Callable:
    """The way out from how the depth changes, `size` being the thing's own."""
    h = 1e-5 * size

    def at(p, way=True):
        x, y, z = p.T
        if not way:
            return -deep(x, y, z), None
        out = np.stack([deep(x - h, y, z) - deep(x + h, y, z), deep(x, y - h, z) - deep(x, y + h, z), deep(x, y, z - h) - deep(x, y, z + h)], 1)
        return -deep(x, y, z), unit(out)

    return at


def _moved(form: Form, m: np.ndarray, k: float) -> Form:
    """`form` moved by `m`, which makes it `k` times as large and changes its shape in nothing else."""
    turn, back = m[:3, :3] / k, m[:3, 3]

    def at(p, way=True):
        away, out = form.at((p - back) @ turn / k, way)
        return away * k, out @ turn.T if way else None

    corners = np.array([[(form.low, form.high)[b >> c & 1][c] for c in range(3)] for b in range(8)]) @ m[:3, :3].T + back
    return Form(at, corners.min(0), corners.max(0), None if form.fine is None else form.fine * k)


def _alike(m: np.ndarray) -> float | None:
    """How many times as large the matrix makes a thing, where it changes nothing else of its shape."""
    a = m[:3, :3]
    k = float(np.cbrt(np.linalg.det(a)))
    return k if k > 0 and np.abs(a @ a.T - k * k * np.eye(3)).max() < 1e-9 * k * k else None


def form_of(thing, what: str) -> Form:
    """The solid `thing`, or all of a group or a model together, as it stands now."""
    from .coloring import SurfaceHandle

    if isinstance(thing, Form):
        return thing
    if not hasattr(thing, "get_family"):
        raise TypeError(f"{what} is of solids, not {type(thing).__name__}")
    held = {id(m.node): m for m in thing.get_family() if isinstance(m, SurfaceHandle) and isinstance(m.node, Surface)}
    if not held:
        raise TypeError(f"{what} is of solids, and this {type(thing).__name__} has none")
    for m in held.values():
        if bending.within(m):
            refuse(f"{what}: this {type(m).__name__} bends (bent_by), and what is made of it would be of the straight one", "make it "
                   "first, and bend what comes out")
        if getattr(m.node, "bent", None) is not None:
            refuse(f"{what}: a {type(m).__name__} whose shape its bones or a simulation change has no one form", "give the solids that it "
                   "stands with, or lay a look on it as it is: `P.shader(...)`, `P.Mark(...)`")
    parts, loose = [], []
    for m in held.values():
        placed = _placed(m)
        if (own := m.__dict__.get("_form")) is not None and (k := _alike(placed)):
            parts.append(_moved(own, placed, k))
        elif getattr(m, "_deep", None) is not None and not frame.is_live(*m._made[2]) and (k := _alike(_unmade(m, placed))):
            low, high = m._box()
            parts.append(_moved(Form(_by_formula(m._deep, float(np.linalg.norm(high - low))), low, high, getattr(m, "_fine", None)), _unmade(m, placed), k))
        else:
            loose.append((m, placed))
    if loose:
        points, normals, triangles, count = [], [], [], 0
        for m, placed in loose:
            p, n, t = _drawn(m, what)
            points.append(p @ placed[:3, :3].T + placed[:3, 3])
            normals.append(unit(n @ np.linalg.inv(placed[:3, :3])))
            triangles.append((t if np.linalg.det(placed[:3, :3]) > 0 else t[:, ::-1]) + count)
            count += len(p)
        parts.append(of_triangles(np.concatenate(points), np.concatenate(normals), np.concatenate(triangles)))
        for m, _ in loose:
            if len(loose) == 1 and m.closed is False:
                refuse(f"{what}: this {type(m).__name__} is an open sheet, with no inside", "close it, or give a solid; `closed = True` says that it is one all the same")
    return joined(parts)


def _unmade(m, placed: np.ndarray) -> np.ndarray:
    """From the solid as it was made, in metres, to the scene: its node's space is one of a thing of size 1."""
    size = np.eye(4)
    size[:3, :3] = np.diag(1 / np.array(m._made[2], float))
    return placed @ size


def _drawn(m, what: str) -> tuple:
    """Points, normals and triangles of `m`, in the space of its node."""
    from .depth import _mesh

    p, t = _mesh(m)
    p, t = np.asarray(p, float).reshape(-1, 3), np.asarray(t, np.int64).reshape(-1, 3)
    n = m.node.mesh[2] if m.node.mesh is not None else None
    if n is not None and np.size(n) == p.size:
        return p, np.asarray(n, float).reshape(-1, 3), t
    return p, normals_of(p, t), t


def normals_of(points, triangles) -> np.ndarray:
    """Of a mesh that is smooth all over: at each point the mean of its triangles', by their angle there."""
    a, b, c = (points[triangles[:, k]] for k in range(3))
    flat = unit(np.cross(b - a, c - a))
    out = np.zeros((len(points), 3))
    for k, (o, p, q) in enumerate(((a, b, c), (b, c, a), (c, a, b))):
        angle = np.arccos(np.clip((unit(p - o) * unit(q - o)).sum(1), -1, 1))
        for x in range(3):
            out[:, x] += np.bincount(triangles[:, k], flat[:, x] * angle, len(points))
    return unit(out)


# -- arithmetic ------------------------------------------------------------------------------------------------------------------
def _melted(a, b, wide):
    """The nearer of two, gone over into one another where both are about as far (I. Quilez, "Smooth Minimum", the cubic one)."""
    (d, n), (e, o) = a, b
    if not wide:
        first = d <= e
        return np.where(first, d, e), None if n is None else np.where(first[:, None], n, o)
    h = np.maximum(wide - np.abs(d - e), 0) / wide
    if n is None:
        return np.minimum(d, e) - h * h * h * wide / 6, None
    of_other = (h * h / 2)[:, None]
    first = (d <= e)[:, None]
    of_b = np.where(first, of_other, 1 - of_other)
    return np.minimum(d, e) - h * h * h * wide / 6, unit(n * (1 - of_b) + o * of_b)


def _least(values) -> float | None:
    return min((v for v in values if v), default=None)


def joined(parts: list[Form], radius: float = 0.0) -> Form:
    if len(parts) == 1:
        return parts[0]
    wide = _WIDE * radius
    boxes = np.array([(q.low, q.high) for q in parts])

    def at(p, way=True):
        # What is far from a part doesn't ask it: it is no nearer than the box about it, and no further than that box's far corner.
        off = np.stack([np.sqrt((np.maximum(np.maximum(low - p, p - high), 0) ** 2).sum(1)) for low, high in boxes])
        away, out = (off + np.linalg.norm(boxes[:, 1] - boxes[:, 0], axis=1)[:, None]).min(0) + wide, np.zeros((len(p), 3)) if way else None
        first = np.ones(len(p), bool)
        for part, near in zip(parts, off):
            some = np.flatnonzero(near <= away + wide)
            if not len(some):
                continue
            d, n = part.at(p[some], way)
            old = ~first[some]
            if old.any():
                here = some[old]
                m, o = _melted((away[here], out[here] if way else None), (d[old], n[old] if way else None), wide)
                away[here] = m
                if way:
                    out[here] = o
            here = some[~old]
            away[here], first[here] = d[~old], False
            if way:
                out[here] = n[~old]
        return away, out

    more = wide / 6  # a seam may stand out as far
    return Form(at, np.min([p.low for p in parts], 0) - more, np.max([p.high for p in parts], 0) + more, _least([radius, *(p.fine for p in parts)]))


def _inside_out(of: tuple) -> tuple:
    away, out = of
    return -away, None if out is None else -out


def shared(parts: list[Form], radius: float = 0.0) -> Form:
    wide = _WIDE * radius

    def at(p, way=True):
        out = _inside_out(parts[0].at(p, way))
        for part in parts[1:]:
            out = _melted(out, _inside_out(part.at(p, way)), wide)
        return _inside_out(out)

    return Form(at, np.max([p.low for p in parts], 0), np.min([p.high for p in parts], 0), _least([radius, *(p.fine for p in parts)]))


def without(body: Form, tools: list[Form], radius: float = 0.0) -> Form:
    turned = [Form((lambda t: lambda p, way=True: _inside_out(t.at(p, way)))(t), body.low, body.high, t.fine) for t in tools]
    return shared([body, *turned], radius)


def through(points: np.ndarray, times: int = 8) -> np.ndarray:
    """A smooth way through points of any number of columns, `times` steps between two of them (Catmull and Rom's, 1974, by the
    root of the distance, so that it makes no loops)."""
    if len(points) < 3:
        return points
    p = np.concatenate([2 * points[:1] - points[1:2], points, 2 * points[-1:] - points[-2:-1]])
    t = np.concatenate([[0], np.cumsum(np.maximum(np.linalg.norm(np.diff(p[:, :3], axis=0), axis=1), 1e-12) ** .5)])
    out = []
    for k in range(1, len(points)):
        a, b, c, d = p[k - 1:k + 3]
        s, u, v, w = t[k - 1:k + 3]
        x = np.linspace(u, v, times, endpoint=False)[:, None]
        ab, bc, cd = ((u - x) * a + (x - s) * b) / (u - s), ((v - x) * b + (x - u) * c) / (v - u), ((w - x) * c + (x - v) * d) / (w - v)
        l, r = ((v - x) * ab + (x - s) * bc) / (v - s), ((w - x) * bc + (x - u) * cd) / (w - u)
        out.append(((v - x) * l + (x - u) * r) / (v - u))
    return np.concatenate([*out, points[-1:]])


def tube(points: np.ndarray, radii: np.ndarray) -> Form:
    way = through(np.column_stack([points, radii]))
    way[:, 3] = np.maximum(way[:, 3], .25 * radii.min())
    way, ask = np.ascontiguousarray(way), compiled("tube_at")
    c, r = way[:, :3], way[:, 3:]

    def at(p, wanted=True):
        away, out = ask(way, np.ascontiguousarray(p, np.float64), wanted)
        return np.frombuffer(away), np.frombuffer(out).reshape(-1, 3) if wanted else None

    return Form(at, (c - r).min(0), (c + r).max(0), float(r.min()))


def grown(form: Form, by: float) -> Form:
    def at(p, way=True):
        away, out = form.at(p, way)
        return away - by, out

    return Form(at, form.low - by, form.high + by, form.fine)


def rounded(form: Form, radius: float, step: float) -> Form:
    """Its outer edges rounded: what a ball of that radius reaches that stays inside of it."""
    core = meshed(grown(form, -radius), step)
    if not len(core.triangles):
        refuse(f"P.Rounded(..., {radius:g}): the solid is nowhere as thick as a ball of this radius, so nothing would be left", "a smaller radius")
    return grown(of_triangles(core.points, core.normals, core.triangles, straight=True), radius)._replace(fine=_least([radius, form.fine]))


def sharp(form: Form) -> bool:
    """Whether it has sharp outer edges, as a coarse mesh of it shows."""
    skin = meshed(form, step_of(form, None, "", form.size / 60))
    return len(np.unique(skin.same)) < len(skin.same)


# -- the mesh of one -------------------------------------------------------------------------------------------------------------
def step_of(form: Form, finest, what: str, least: float | None = None) -> float:
    """How wide the cells of its mesh are: as `finest` says, or as its size and its smallest radius ask for."""
    wide = form.high - form.low
    if not (wide > 0).all():
        refuse(f"{what}: nothing is left of it")
    if finest is not None:
        if not finest > 0:
            raise ValueError(f"{what}(finest={finest!r}): a size in metres, above 0")
        return float(finest)
    ask = _least([form.size / 160, form.fine and form.fine / 1.6, least])
    x, y, z = wide
    return max(ask, math.sqrt(2 * (x * y + y * z + z * x) / _MOST))


_AROUND = np.array([(0, 0), (-1, 0), (-1, -1), (0, -1)])  # the cells about an edge, counter-clockwise seen from its end


def _asked(form: Form, places: np.ndarray, way: bool = True):
    """`form.at`, a part at a time, so that a large mesh doesn't take all the memory."""
    if len(places) <= 1_000_000:
        return form.at(places, way)
    away, out = zip(*(form.at(places[k:k + 1_000_000], way) for k in range(0, len(places), 1_000_000)))
    return np.concatenate(away), np.concatenate(out) if way else None


class Skin(NamedTuple):
    points: np.ndarray
    triangles: np.ndarray
    normals: np.ndarray
    same: np.ndarray  # for each point a number that those have in common which stand in one place, on either side of a sharp edge


def meshed(form: Form, step: float) -> Skin:
    """Its skin, in cells `step` wide: one point in each cell that the skin goes through, where the
    planes of the skin about it meet, so that a sharp edge is one (Ju and others, "Dual Contouring of Hermite Data", 2002)."""
    none = Skin(np.zeros((0, 3)), np.zeros((0, 3), np.int64), np.zeros((0, 3)), np.zeros(0, np.int64))
    low = form.low - 1.37 * step  # so that a flat side doesn't lie in a plane of the cells
    cells = np.ceil((form.high + 1.37 * step - low) / step).astype(np.int64)
    if not (cells > 0).all():
        return none
    level = max(0, int(math.ceil(math.log2(max(1.0, cells.max() / 48)))))
    wide = 4 << level
    blocks = np.stack(np.meshgrid(*(np.arange(-(-c // wide)) for c in cells), indexing="ij"), -1).reshape(-1, 3)
    half = np.stack(np.meshgrid((0, 1), (0, 1), (0, 1), indexing="ij"), -1).reshape(-1, 3)
    while True:  # what the skin can't go through is left out, and the rest is divided
        away = _asked(form, low + step * wide * (blocks + .5), False)[0]
        blocks = blocks[np.abs(away) <= step * wide * .8661]
        if wide == 4:
            break
        blocks, wide = (2 * blocks[:, None] + half).reshape(-1, 3), wide // 2
    if not len(blocks):
        return none
    g = np.arange(5)
    corner = np.stack(np.meshgrid(g, g, g, indexing="ij"), -1).reshape(-1, 3)
    away = _asked(form, (low + step * (4 * blocks[:, None] + corner)).reshape(-1, 3), False)[0].reshape(-1, 5, 5, 5)
    inside = away < 0
    # The edges of the cells that the skin crosses, and where.
    at, sides, along = [], [], []
    for axis in range(3):
        a = [slice(None), *(slice(0, 4),) * 3]
        b = list(a)
        b[1 + axis] = slice(1, 5)
        a, b = tuple(a), tuple(b)
        which, i, j, k = np.nonzero(inside[a] != inside[b])
        v, w = away[a][which, i, j, k], away[b][which, i, j, k]
        at.append((4 * blocks[which] + np.stack([i, j, k], 1), v / (v - w)))
        sides.append(v < 0)
        along.append(np.full(len(v), axis))
    first, share, out, axis = np.concatenate([a for a, _ in at]), np.concatenate([s for _, s in at]), np.concatenate(sides), np.concatenate(along)
    if not len(first):
        return none
    here = np.arange(len(first))
    place = first.astype(float)
    place[here, axis] += share
    off, normal = _asked(form, low + step * place)
    lean = normal[here, axis]
    place[here, axis] += np.clip(np.where(np.abs(lean) > .3, -off / np.where(lean == 0, 1, lean) / step, 0), -share, 1 - share)
    # The four cells about each, by number, and what the edges say of each cell's point.
    around = np.repeat(first[:, None], 4, 1)
    for k in (1, 2):
        around[here[:, None], np.arange(4), ((axis + k) % 3)[:, None]] += _AROUND[:, k - 1]
    n = cells + 3
    number = (around[..., 0] + 1) + n[0] * ((around[..., 1] + 1) + n[1] * (around[..., 2] + 1))
    cell, corners = np.unique(number, return_inverse=True)
    corners = corners.reshape(-1, 4)
    middle = np.stack([cell % n[0], cell // n[0] % n[1], cell // (n[0] * n[1])], 1) - .5
    of, count = corners.ravel(), len(cell)
    rel, nor = (place[:, None] - middle[corners]).reshape(-1, 3), np.repeat(normal, 4, 0)
    total = lambda v: np.bincount(of, v, count)  # noqa: E731
    times = total(None)
    mass = np.stack([total(rel[:, c]) for c in range(3)], 1) / times[:, None]
    mean = np.stack([total(nor[:, c]) for c in range(3)], 1) / times[:, None]
    point = mass.copy()
    sharp = (mean * mean).sum(1) < .93  # some 15 degrees to either side of the mean
    if sharp.any():
        some = np.flatnonzero(sharp)
        new = np.full(count, -1)
        new[some] = np.arange(len(some))
        take = new[of] >= 0
        o, r, m = new[of[take]], rel[take], nor[take]
        r = r - mass[of[take]]
        dist = (r * m).sum(1)
        left = np.zeros((len(some), 3, 3))
        right = np.zeros((len(some), 3))
        for c in range(3):
            right[:, c] = np.bincount(o, m[:, c] * dist, len(some))
            for d in range(c, 3):
                left[:, c, d] = left[:, d, c] = np.bincount(o, m[:, c] * m[:, d], len(some))
        size, ways = np.linalg.eigh(left)
        held = size > .08 * size[:, -1:]
        moved = np.einsum("kij,kj->ki", ways, np.where(held, np.einsum("kji,kj->ki", ways, right) / np.where(held, size, 1), 0))
        point[some] = np.clip(mass[some] + moved, -.5, .5)
    point = low + step * (middle + point)
    if sharp.any():  # where the planes meet nowhere near the skin, as in a cell that two of its parts go through
        lost = some[np.abs(form.at(point[some])[0]) > .1 * step]
        point[lost] = low + step * (middle[lost] + mass[lost])
        for _ in range(2):
            off, out_there = form.at(point[lost])
            point[lost] -= np.clip(off, -.5 * step, .5 * step)[:, None] * out_there
    even = np.flatnonzero(~sharp)
    normals = unit(mean)
    if len(even):  # onto the skin itself, whose own way out is what light goes by
        off, out_there = _asked(form, point[even])
        point[even] -= np.clip(off, -.5 * step, .5 * step)[:, None] * out_there
        normals[even] = out_there
    quads = np.where(out[:, None], corners, corners[:, ::-1])
    a, b, c, d = (point[quads[:, k]] for k in range(4))
    flat = lambda x, y, z: unit(np.cross(y - x, z - x))  # noqa: E731
    one = (flat(a, b, c) * flat(a, c, d)).sum(1) >= (flat(b, c, d) * flat(b, d, a)).sum(1)
    q = quads
    triangles = np.concatenate([np.where(one[:, None], q[:, [0, 1, 2]], q[:, [1, 2, 3]]), np.where(one[:, None], q[:, [0, 2, 3]], q[:, [1, 3, 0]])])
    return _split(form, point, triangles, normals, sharp)


def _split(form: Form, point, triangles, normals, sharp) -> Skin:
    """Points on a sharp edge stand there once for each side of it, with that side's normal."""
    if not sharp.any():
        return Skin(point, triangles, normals, np.arange(len(point)))
    row, col = np.nonzero(sharp[triangles])
    v = triangles[row, col]
    middle = point[triangles[row]].mean(1)
    out = form.at(point[v] + .4 * (middle - point[v]))[1]
    key = np.column_stack([v, np.round(out * 3).astype(np.int64)])
    _, first, back = np.unique(key, axis=0, return_index=True, return_inverse=True)
    back = back.reshape(-1)
    many = np.bincount(back)
    mean = unit(np.stack([np.bincount(back, out[:, c]) for c in range(3)], 1) / many[:, None])
    same = np.concatenate([np.arange(len(point)), v[first]])
    triangles = triangles.copy()
    triangles[row, col] = len(point) + back
    point, normals = np.concatenate([point, point[v[first]]]), np.concatenate([normals, mean])
    used, back = np.unique(triangles, return_inverse=True)
    return Skin(point[used], back.reshape(-1, 3), normals[used], same[used])


# -- noise -----------------------------------------------------------------------------------------------------------------------
KINDS = ("soft", "ridges", "billows", "cells", "cracks", "pieces")  # as cpp/eval/forms.h counts them


def noise(places, size=1.0, kind: str = "soft", *, octaves: int = 4, roughness: float = .5, seed: int = 0) -> np.ndarray:
    """`P.noise(places, size)`: a number for each place, rows of x, y and z in metres, that goes up and down about once in `size`
    metres: for a relief of your own, a terrain, the lie of a coat. `size` as three numbers stretches it along the axes, for a
    grain. `octaves`, each twice as fine as the one before it and `roughness` times as strong, add what is smaller.

    The kinds: "soft", hills and hollows from about -1 to 1. "ridges", sharp crests, and "billows", round heads with clefts between
    them, from 0 to 1. "cells", how far it is to the nearest of points strewn about, 0 at one: dimples, scales. "cracks", how far
    to the border between two such cells, 0 on it. "pieces", one number for all of a cell, 0 to 1.

    A shader's `noise` is the soft one: `2.0 * noise(seed, at.own / size, 0.0, octaves) - 1.0` gives the same numbers, for a colour that follows a relief."""
    if kind not in KINDS:
        raise ValueError(f"P.noise(kind={kind!r}): one of {', '.join(map(repr, KINDS))}")
    p = np.asarray(places, float)
    if p.shape[-1:] != (3,):
        raise ValueError(f"P.noise(places, ...): places of x, y and z, n x 3, and not of the shape {p.shape}")
    s = np.broadcast_to(np.asarray(size, float), 3)
    if not (s > 0).all():
        raise ValueError(f"P.noise(size={size!r}): metres, above 0")
    if not 1 <= int(octaves) <= 16:
        raise ValueError(f"P.noise(octaves={octaves!r}): from 1 to 16")
    out = compiled("noise")(np.ascontiguousarray(p / s).reshape(-1, 3), KINDS.index(kind), int(seed) & 0xFFFFFFFF, int(octaves), float(roughness))
    return np.frombuffer(out).reshape(p.shape[:-1]).copy()
