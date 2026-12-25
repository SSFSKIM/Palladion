"""How deep a place lies in a solid (docs/doperpowers/specs/2026-12-25-inside-a-body.md): how far below its skin, below 0
outside. The ready-made solids answer by a formula, so with values and in formulas too; anything else by its triangles
(cpp/eval/src/depth.cpp, in the SDK's compiled part), which can tell what of a skin lies inside another solid and is none.

Places are in the solid as it was made, in metres along its own axes, from its own place (`Surface.at_rest` there): what its
constructor says of its size is its shape, and what is done to it later, moving, turning, scaling, cutting, changes none of them."""

from __future__ import annotations

import math

import numpy as np

from palladion.core import Surface, bodies
from palladion.ir import builder
from palladion.mobject import frame
from palladion.mobject.values import fold, is_expr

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


# -- of an object --------------------------------------------------------------------------------------------------------------
def _said(x) -> str:
    return type(x).__name__


def _bodies(x) -> list:
    """The bodies that `x` consists of: of each the surfaces that bound it, each with whether its triangles run the other way."""
    from .coloring import SurfaceHandle, _warn_not_closed

    solid = getattr(x, "_solid", x)
    held = {id(m.node): m for m in solid.get_family() if isinstance(m, SurfaceHandle) and isinstance(m.node, Surface)}
    out, asked, sheets = [], set(), []
    for m in held.values():
        if id(m.node) in asked:
            continue
        if m.node.alone():
            out.append([(m, False)])
        elif (b := bodies.of(m.node)) is None:
            sheets.append(m)
        else:
            asked |= {id(n) for n in b.surfaces}
            if not all(id(n) in held for n in b.surfaces):
                _refuse(f"{_said(x)}.depth_at(...): this is one of {len(b.surfaces)} surfaces that bound a solid together, which alone has a "
                        "depth: ask the part of the model that holds them all")
            out.append([(held[id(n)], id(n) in b.turned) for n in b.surfaces])
    if not out:
        _refuse(f"{_said(x)}.depth_at(...): it is no closed solid, so nothing lies in it. A surface that is one says so where it is made, "
                "`closed=True`")
    if sheets:
        names = [repr(getattr(m, "name", None) or m.node.key or _said(m)) for m in sheets[:4]]
        _warn_not_closed(f"{_said(x)}.depth_at(...)", f"{', '.join(names)}{f' and {len(sheets) - 4} more' if len(sheets) > 4 else ''} bound no solid "
                         "(a hole somewhere, or a part of a solid that was moved by itself), so nothing counts as inside there; `closed = True` "
                         "on a part says that it is one all the same")
    return out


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


_KEPT: list = []  # the last few asked for, `(key, the arrays that its ids name, what was made of them)`


def _by_triangles(surfaces: list, places: np.ndarray) -> np.ndarray:
    make, ask = (builder.compiled(name) for name in ("body_depth", "depths"))
    if make is None:
        raise RuntimeError("depth_at(...) of a shape given by triangles is worked out by the SDK's compiled part, and this tree has none that "
                           "fits: build the release preset")
    made = [(*_mesh(m), _at_rest(m), turned) for m, turned in surfaces]
    key = [(id(p), id(t), at.tobytes(), turned) for p, t, at, turned in made]
    k = next((k for k, kept in enumerate(_KEPT) if kept[0] == key), None)
    if k is None:
        corners = []
        for p, t, at, turned in made:
            c = (p.reshape(-1, 3) @ at[:3, :3].T + at[:3, 3])[t.reshape(-1, 3)]
            corners.append(c[:, ::-1] if turned != (np.linalg.det(at[:3, :3]) < 0) else c)
        _KEPT.insert(0, (key, made, make(np.ascontiguousarray(np.concatenate(corners)))))
        del _KEPT[4:]
    else:
        _KEPT.insert(0, _KEPT.pop(k))
    return np.frombuffer(ask(_KEPT[0][2], np.ascontiguousarray(places, np.float64)))


def depth_of(x, *place):
    place = tuple(fold(v) for v in place)
    live = any(is_expr(v) or isinstance(v, np.ndarray) and v.dtype == object for v in place)
    found = _bodies(x)
    m, _ = found[0][0]
    if len(found) == 1 and len(found[0]) == 1 and m._deep is not None:
        many = any(np.ndim(v) for v in place if not is_expr(v))
        of = np.vectorize(m._deep, otypes=[object]) if many and (live or frame.is_live(*m._made[2])) else m._deep
        out = of(*place)
    else:
        if live:
            _refuse(f"{_said(x)}.depth_at(...): a place that follows a value, in a shape given by triangles, whose depth is worked out for "
                    "numbers alone yet: ask it for an array of places, or stand a ball, a box, a cylinder, a cone or a ring in for it")
        xyz = np.broadcast_arrays(*(np.asarray(v, float) for v in place))
        out = _by_triangles([s for b in found for s in b], np.stack([v.ravel() for v in xyz], 1)).reshape(xyz[0].shape)
    out = fold(out)
    return out if is_expr(out) or np.ndim(out) else float(out)
