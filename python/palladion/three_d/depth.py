"""How deep a place lies in a solid (docs/doperpowers/specs/2026-12-25-inside-a-body.md): how far below its skin, below 0
outside. The ready-made solids answer by a formula, so with values and in formulas too; anything else by a tree of its triangles.

Places are in the solid as it was made, in metres along its own axes, from its own place (`Surface.at_rest` there): what its
constructor says of its size is its shape, and what is done to it later, moving, turning, scaling, cutting, changes none of them."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import bodies
from palladion.ir import builder
from palladion.mobject import frame
from palladion.mobject.values import fold, is_expr

_LEAF = 4  # triangles
_FAR = 2.0  # times its radius: from there on what a group of triangles covers is worked out from its mean
_AT_ONCE = 1 << 14  # places


def _refuse(message: str):
    from .solids import _refuse as refuse

    refuse(message)


class Deep:
    """What every solid says of how deep a place lies in it."""

    def depth_at(self, x, y, z):
        """How far below its skin the place (x, y, z) lies, and below 0 how far outside. The place is in the solid as it was made, in
        metres along its own axes from its own place, the middle of most: moving, turning, scaling or cutting it changes nothing here.
        Numbers, or arrays of them, which give an array: `inside = rock.depth_at(xs, ys, zs) > 0`. Of a ball, a box, a cylinder, a
        cone and a ring they may follow values and stand in a formula too."""
        return depth_of(self, x, y, z)


# -- by a formula, about the solid's own place and along its axes, in metres -------------------------------------------------
def _length(*parts):
    out = parts[0] * parts[0]
    for p in parts[1:]:
        out = out + p * p
    return np.sqrt(out)


def _out_of(*over):
    """How far outside a thing with straight sides a place is, `over` being how far it is past each: below 0 inside."""
    most = over[0]
    for v in over[1:]:
        most = np.maximum(most, v)
    return _length(*(np.maximum(v, 0.0) for v in over)) + np.minimum(most, 0.0)


def ball(x, y, z, r):
    return r - _length(x, y, z)


def box(x, y, z, half, bevel=0.0):
    return bevel - _out_of(*(np.absolute(p) - (h - bevel) for p, h in zip((x, y, z), half, strict=True)))


def cylinder(x, y, z, r, low, high):
    middle, half = (low + high) / 2, (high - low) / 2
    return -_out_of(_length(x, y) - r, np.absolute(z - middle) - half)


def cone(x, y, z, r, low, high):
    """Its foot, of radius `r`, at `low` and its tip at `high`."""
    h, out, up = high - low, _length(x, y), z - low
    side = _length(r, h)
    # Along its side, from the rim to the tip, and how far off that line.
    along = np.minimum(np.maximum(((r - out) * r + up * h) / side, 0.0), side)
    to_side = _length(out - r + along * (r / side), up - along * (h / side))
    to_foot = _length(np.maximum(out - r, 0.0), up)
    inside = np.minimum((r - out) * h - up * r, up)
    near = np.minimum(to_side, to_foot)
    return np.where(inside >= 0, near, -near)


def ring(x, y, z, around, r):
    return r - _length(_length(x, y) - around, z)


# -- of triangles -------------------------------------------------------------------------------------------------------------
def _dot(a, b):
    return (a * b).sum(-1)


def _to_segment(p, a, b):
    """The nearest place of a segment."""
    ab = b - a
    t = np.clip(_dot(p - a, ab) / np.maximum(_dot(ab, ab), 1e-300), 0, 1)
    return a + t[:, None] * ab


def _nearest(p, a, b, c):
    """The nearest place of each triangle, how far it is, squared, and on which side of it `p` lies: 1 behind it, -1 in front of it,
    0 where the place is at its border, which doesn't say."""
    n = np.cross(b - a, c - a)
    nn = _dot(n, n)
    on = p - (_dot(p - a, n) / np.maximum(nn, 1e-300))[:, None] * n
    within = nn > 0
    for u, v in ((a, b), (b, c), (c, a)):
        within &= _dot(np.cross(v - u, on - u), n) >= 0
    best = np.where(within[:, None], on, a)
    far = np.where(within, _dot(p - best, p - best), np.inf)
    for u, v in ((a, b), (b, c), (c, a)):
        q = _to_segment(p, u, v)
        d = _dot(p - q, p - q)
        nearer = ~within & (d < far)
        best[nearer], far[nearer] = q[nearer], d[nearer]
    return best, far, np.where(within, -np.sign(_dot(p - a, n)), 0)


def _spread(k: np.ndarray) -> np.ndarray:
    for shift, mask in ((32, 0x1F00000000FFFF), (16, 0x1F0000FF0000FF), (8, 0x100F00F00F00F00F), (4, 0x10C30C30C30C30C3),
                        (2, 0x1249249249249249)):
        k = (k | (k << np.uint64(shift))) & np.uint64(mask)
    return k


class _Tree:
    """Triangles in groups, two of a level under one of the level above it."""

    def __init__(self, corners: np.ndarray):
        middle = corners.mean(1)
        low = middle.min(0)
        at = ((middle - low) / max(float(np.ptp(middle, 0).max()), 1e-300) * (2**20 - 1)).astype(np.uint64)
        order = np.argsort(_spread(at[:, 0]) | _spread(at[:, 1]) << np.uint64(1) | _spread(at[:, 2]) << np.uint64(2), kind="stable")
        self.corners = corners = corners[order]
        area = np.cross(corners[:, 1] - corners[:, 0], corners[:, 2] - corners[:, 0]) / 2
        weight = np.linalg.norm(area, axis=1)
        starts = np.arange(0, len(corners), _LEAF)
        lo, hi = np.minimum.reduceat(corners.min(1), starts), np.maximum.reduceat(corners.max(1), starts)
        area, held = np.add.reduceat(area, starts), np.add.reduceat(corners.mean(1) * weight[:, None], starts)
        weight, one = np.add.reduceat(weight, starts), corners[starts, 0]
        self.levels = []  # from the groups of triangles up to one or a few
        while True:
            mean = np.where(weight[:, None] > 0, held / np.maximum(weight, 1e-300)[:, None], (lo + hi) / 2)
            wide = np.linalg.norm(np.maximum(hi - mean, mean - lo), axis=1)
            self.levels.append((lo, hi, one, area, mean, wide))
            if len(lo) <= 8:
                break
            starts = np.arange(0, len(lo), 2)
            lo, hi, one = np.minimum.reduceat(lo, starts), np.maximum.reduceat(hi, starts), one[starts]
            area, held, weight = (np.add.reduceat(v, starts) for v in (area, held, weight))

    def _down(self, who, node, level: int):
        """The groups, or the triangles, that lie under groups."""
        many, count = (_LEAF, len(self.corners)) if level == 0 else (2, len(self.levels[level - 1][0]))
        under = (node[:, None] * many + np.arange(many)).ravel()
        who = np.repeat(who, many)
        return who[under < count], under[under < count]

    def _top(self, places: int):
        level = len(self.levels) - 1
        n = len(self.levels[level][0])
        return level, np.repeat(np.arange(places), n), np.tile(np.arange(n), places)

    def nearest(self, p: np.ndarray):
        """For each place the nearest one of the triangles, which of them it lies in, and `_nearest`'s side."""
        level, who, node = self._top(len(p))
        most = np.full(len(p), np.inf)
        while level >= 0:
            lo, hi, one = (v[node] for v in self.levels[level][:3])
            q = p[who]
            first = np.flatnonzero(np.r_[True, who[1:] != who[:-1]])
            to = _dot(q - one, q - one)
            most[who[first]] = np.minimum(most[who[first]], np.minimum.reduceat(to, first))
            off = np.maximum(np.maximum(lo - q, q - hi), 0)
            keep = _dot(off, off) <= most[who] * (1 + 1e-12)
            who, node = self._down(who[keep], node[keep], level)
            level -= 1
        at, far, side = _nearest(p[who], *(self.corners[node, k] for k in range(3)))
        order = np.lexsort((far, who))
        first = order[np.flatnonzero(np.r_[True, who[order][1:] != who[order][:-1]])]
        return at[first], node[first], side[first]

    def winding(self, p: np.ndarray, but: np.ndarray | None = None) -> np.ndarray:
        """How often the triangles wind around each place; `but`: a triangle for each that is left out."""
        level, who, node = self._top(len(p))
        out = np.zeros(len(p))
        while level >= 0 and len(who):
            area, mean, wide = (v[node] for v in self.levels[level][3:])
            to = mean - p[who]
            d2 = _dot(to, to)
            far = d2 > (_FAR * wide) ** 2
            np.add.at(out, who[far], _dot(area[far], to[far]) / d2[far] ** 1.5)
            who, node = self._down(who[~far], node[~far], level)
            level -= 1
        if but is not None:
            keep = node != but[who]
            who, node = who[keep], node[keep]
        a, b, c = (self.corners[node, k] - p[who] for k in range(3))
        x, y, z = (np.linalg.norm(v, axis=1) for v in (a, b, c))
        below = x * y * z + _dot(a, b) * z + _dot(b, c) * x + _dot(c, a) * y
        np.add.at(out, who, 2 * np.arctan2(_dot(a, np.cross(b, c)), below))
        return out / (4 * math.pi)


class Depths:
    """Of bodies that triangles bound together, `corners` (n x 3 x 3): all that they wind around more than half a time. What of a
    surface lies inside another is no skin. Compiled where the SDK's build is (cpp/eval/src/depth.cpp), and the same here."""

    def __init__(self, corners: np.ndarray):
        corners = np.ascontiguousarray(corners, np.float64)
        make, self.asked = (builder.compiled(name) for name in ("body_depth", "depths"))
        self.made = make(corners) if make is not None else None
        self.tree = _Tree(corners) if make is None else None
        self.skin = None  # where some of it is covered, the rest

    def _covered(self, at: np.ndarray, which: np.ndarray) -> np.ndarray:
        """Which of the places, each in a triangle, have the inside on both sides of them, or the outside."""
        out = np.empty(len(at), bool)
        for k in range(0, len(at), _AT_ONCE):
            w = self.tree.winding(at[k:k + _AT_ONCE], which[k:k + _AT_ONCE])
            out[k:k + _AT_ONCE] = (w <= 0) | (w >= 1)
        return out

    def _bare(self) -> _Tree:
        """The triangles that are not covered: one that is so in part in pieces, the smallest a 32nd of it."""
        corners, which, kept = self.tree.corners, np.arange(len(self.tree.corners)), []
        for left in range(5, -1, -1):
            middle = corners.mean(1)
            asked = np.stack([middle, *(middle + .99 * (corners[:, k] - middle) for k in range(3))], 1)
            covered = self._covered(asked.reshape(-1, 3), np.repeat(which, 4)).reshape(-1, 4)
            whole = ~covered.any(1) if left else ~covered[:, 0]
            kept.append(corners[whole])
            mixed = covered.any(1) & ~covered.all(1)
            if not left or not mixed.any():
                break
            (a, b, c), which = (corners[mixed, k] for k in range(3)), np.repeat(which[mixed], 4)
            ab, bc, ca = (a + b) / 2, (b + c) / 2, (c + a) / 2
            corners = np.stack([np.stack(t, 1) for t in ((a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca))], 1).reshape(-1, 3, 3)
        found = np.concatenate(kept)
        return _Tree(found) if len(found) else self.tree

    def _nearest(self, p: np.ndarray):
        if self.skin is None:
            at, which, side = self.tree.nearest(p)
            inward = at + 1e-4 * (self.tree.corners[which].mean(1) - at)
            if not self._covered(inward, which).any():
                return at, side
            self.skin = self._bare()
        at, _, side = self.skin.nearest(p)
        return at, side

    def __call__(self, places: np.ndarray) -> np.ndarray:
        if self.made is not None:
            return np.frombuffer(self.asked(self.made, np.ascontiguousarray(places, np.float64)))
        out = np.full(len(places), np.nan)
        there = np.flatnonzero(np.isfinite(places).all(1))
        for k in range(0, len(there), _AT_ONCE):
            some = there[k:k + _AT_ONCE]
            p = places[some]
            at, side = self._nearest(p)
            unsaid = side == 0
            side[unsaid] = np.where(self.tree.winding(p[unsaid]) > .5, 1, -1)
            out[some] = side * np.linalg.norm(p - at, axis=1)
        return out


# -- of an object --------------------------------------------------------------------------------------------------------------
def _said(x) -> str:
    return type(x).__name__


def _bodies(x) -> list:
    """The bodies that `x` consists of: of each the surfaces that bound it, each with whether its triangles run the other way."""
    from .coloring import SurfaceHandle

    solid = getattr(x, "_solid", x)
    held = {id(m.node): m for m in solid.get_family() if isinstance(m, SurfaceHandle)}
    out, asked = [], set()
    for m in held.values():
        if id(m.node) in asked:
            continue
        if m.node.alone():
            out.append([(m, False)])
        elif (b := bodies.of(m.node)) is not None:
            asked |= {id(n) for n in b.surfaces}
            if not all(id(n) in held for n in b.surfaces):
                _refuse(f"{_said(x)}.depth_at(...): this is one of {len(b.surfaces)} surfaces that bound a solid together, which alone has a "
                        "depth: ask the part of the model that holds them all")
            out.append([(held[id(n)], id(n) in b.turned) for n in b.surfaces])
    if not out:
        _refuse(f"{_said(x)}.depth_at(...): it is no closed solid, so nothing lies in it. A surface that is one says so where it is made, "
                "`closed=True`")
    return out


def _inwards(m, places: tuple) -> tuple:
    """Places of the object that `m` is a part of, in `m`'s own axes from its own place."""
    if not m._inner:
        return places
    place, turn, _ = m._made
    d = [frame.add(p, frame.mul(-1.0, c)) for p, c in zip(places, map(fold, place), strict=True)]
    R = frame.matrix([fold(c) for c in turn])
    return tuple(sum((frame.mul(R[r, k], d[r]) for r in range(1, 3)), frame.mul(R[0, k], d[0])) for k in range(3))


def _at_rest(m) -> np.ndarray:
    """From the points of `m`'s mesh to the object that it is a part of, as it was made, in metres."""
    out = np.eye(4)
    if (rest := getattr(m, "_rest", None)) is not None:
        return rest
    if (made := getattr(m, "_made", None)) is not None:
        place, turn, size = made
        if frame.is_live(*size) or m._inner and frame.is_live(*place, *turn):
            _refuse(f"{_said(m)}.depth_at(...): its size follows a value, and of a shape given by triangles the depth is worked out for one "
                    "size only: make it with numbers, and scale it by the value")
        out[:3, :3] = np.diag([float(fold(v)) for v in size])
        if m._inner:
            out[:3, :3] = frame.quaternion_matrix([float(fold(c)) for c in turn]) @ out[:3, :3]
            out[:3, 3] = [float(fold(c)) for c in place]
    return out


def _mesh(m) -> tuple:
    """Its points and triangles, as they bound a body."""
    node = m.node
    if node.mesh is not None:
        return node.mesh[0], node.mesh[1]
    kept = m._points()  # which refuses one that changes shape
    if (known := m.__dict__.get("_grid_mesh")) is not None and known[0] is kept:
        return known[1]
    nu, nv = node.samples
    if len(kept) != nu * nv:
        _refuse(f"{_said(m)}.depth_at(...): some of its points are no numbers, so it bounds nothing")
    i, j = (k.ravel() for k in np.meshgrid(np.arange(nu - 1), np.arange(nv - 1), indexing="ij"))
    a = i * nv + j
    b = a + nv + 1
    t = np.concatenate([np.stack([a, a + nv, b], 1), np.stack([a, b, a + 1], 1)])
    if (node.u_range[1] < node.u_range[0]) != (node.v_range[1] < node.v_range[0]):
        t = t[:, ::-1]
    m._grid_mesh = kept, (np.ascontiguousarray(kept).reshape(-1), np.ascontiguousarray(t).reshape(-1))
    return m._grid_mesh[1]


_KEPT: list = []  # the last few asked for, `(key, the arrays that its ids name, Depths)`


def _depths(surfaces: list) -> Depths:
    made = [(*_mesh(m), _at_rest(m), turned) for m, turned in surfaces]
    key = [(id(p), id(t), at.tobytes(), turned) for p, t, at, turned in made]
    for k, kept in enumerate(_KEPT):
        if kept[0] == key:
            _KEPT.insert(0, _KEPT.pop(k))
            return kept[2]
    corners = []
    for p, t, at, turned in made:
        c = (p.reshape(-1, 3) @ at[:3, :3].T + at[:3, 3])[t.reshape(-1, 3)]
        corners.append(c[:, ::-1] if turned != (np.linalg.det(at[:3, :3]) < 0) else c)
    _KEPT.insert(0, (key, made, Depths(np.concatenate(corners))))
    del _KEPT[4:]
    return _KEPT[0][2]


def depth_of(x, *place):
    place = tuple(fold(v) for v in place)
    live = [v for v in place if is_expr(v) or isinstance(v, np.ndarray) and v.dtype == object]
    by_formula, by_mesh = [], []
    for b in _bodies(x):
        (m, _), *more = b
        (by_mesh if more or m._deep is None else by_formula).append(b)
    found = [b[0][0]._deep(*_inwards(b[0][0], place)) for b in by_formula]
    if by_mesh:
        if live:
            _refuse(f"{_said(x)}.depth_at(...): a place that follows a value, in a shape given by triangles, whose depth is worked out for "
                    "numbers alone yet: ask it for an array of places, or stand a ball, a box, a cylinder, a cone or a ring in for it")
        xyz = np.broadcast_arrays(*(np.asarray(v, float) for v in place))
        d = _depths([s for b in by_mesh for s in b])(np.stack([v.ravel() for v in xyz], 1))
        found.append(d.reshape(xyz[0].shape))
    out = found[0]
    for d in found[1:]:
        out = np.maximum(out, d)
    out = fold(out)
    return out if is_expr(out) or np.ndim(out) else float(out)
