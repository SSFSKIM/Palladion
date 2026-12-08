"""Lowering an `.animate` chain (`animate.py`) to clips (C3 AD7; owner V3): the composed map
of a view's recorded edits, `x -> A x + b`, as progress clips of a node's translation,
angle and scale. Without a turn these are Manim's straight lines (a translation and a
scale per axis); with one, a turn about the map's fixed point, scaled by a factor of
either sign, so the ends are Manim's. Paint and tracker values move from the current
value toward their targets.
"""

from __future__ import annotations

import math

import numpy as np

from palladion.timeline.animation import Change

from .frame import add, affine_vector
from .values import fold, is_expr

_TOL = 1e-12


def _from_current():
    from palladion.core import FROM_CURRENT

    return FROM_CURRENT


def _toward(target: tuple, r_of):
    def value(p, cur):
        r = r_of(p)
        return tuple(add(c, r * add(t, -c)) for c, t in zip(cur, target, strict=True))

    return value


def _composed(v):
    """The composed map of the view's edits, `x -> A x + b`, with the total turn about
    OUT and the first turn's point (None when nothing turns); refused here, at the
    author's line, when a node's transform could not follow it."""
    A = np.identity(3)
    b = [0.0, 0.0, 0.0]
    theta, centre = 0.0, None
    for op in v._ops:
        if op[0] == "shift":
            b = [add(b[i], op[1][i]) for i in range(3)]
            continue
        L, about, turn = op[1], op[2], op[3]
        if turn is not None:
            theta += turn
            if centre is None:
                centre = [fold(c) for c in about]
        A = _matmul(L, A)
        b = affine_vector(L, b, about)
    k = None
    if centre is not None and A.dtype == object:
        raise NotImplementedError(f"`.animate` on {v._real!r} sizes it by a length read at the start and turns it in "
                                  "one chain: write the turn as an animation of its own")
    if centre is not None:  # A's plane part must be k · R(theta), k of either sign
        A2 = A[:2, :2]
        Rt = np.array([[math.cos(theta), -math.sin(theta)], [math.sin(theta), math.cos(theta)]])
        k = math.sqrt(abs(np.linalg.det(A2)))
        if np.max(np.abs(A2 + k * Rt)) < 1e-9 * max(1.0, k):
            k = -k  # a negative scale: the plane turned by a half turn more, kept as the scale's sign
        if not k or np.max(np.abs(A2 - k * Rt)) > 1e-9 * max(1.0, abs(k)) \
                or np.any(np.abs(A[2, :2]) > _TOL) or np.any(np.abs(A[:2, 2]) > _TOL):
            raise NotImplementedError(f"`.animate` on {v._real!r} turns it and stretches it unevenly, which a node's "
                                      "transform cannot hold (a shear): write the stretch as an animation of its "
                                      "own before the turn")
    return A, b, theta, centre, k


def _placement_changes(v, node, r_of) -> list[Change]:
    """The node's translation, angle and scale under the composed map of the view's edits."""
    from .membership import _is_root

    if node.parent is not None and not _is_root(node.parent):  # an owner's, attached or still to be introduced
        if not _in_layouts(node):
            raise NotImplementedError(f"`.animate` moves {v._real!r}, whose node is drawn inside another's "
                                      f"({node.parent.type_name}): a move in the scene's coordinates through its "
                                      "owner's transform is not available yet; animate the owner, or move the part "
                                      "before the timeline")
        return _item_move(v, node, r_of)
    A, b, theta, centre, k = _composed(v)
    out = []
    if centre is None:  # no turn: Manim's straight lines (a stretch of an unturned node)
        d = np.diag(A).copy()
        out.append(Change(node, "translation", _translation_lines(d, b, r_of)))
        if any(_not_one(x) for x in d):
            stretch = _differs(d[0], d[1])
            if stretch:
                _unturned(node, v)
            out.append(Change(node, "scale", _scale_lines(d, r_of), stretches=stretch))
        return out
    _unturned(node, v, angle_ok=True)
    A2 = A[:2, :2]
    kz = float(A[2, 2])
    M = np.identity(2) - A2
    if abs(np.linalg.det(M)) > 1e-9:  # the map's fixed point: the turn is about it
        Minv = np.linalg.inv(M)
        c = [add(Minv[i, 0] * b[0] if Minv[i, 0] else 0.0, Minv[i, 1] * b[1] if Minv[i, 1] else 0.0)
             for i in range(2)]
        e = [0.0, 0.0]
    else:  # whole turns: about the first turn's point, and what is left a move along a line
        c = centre[:2]
        e = [add(add(add(A2[i, 0] * c[0], A2[i, 1] * c[1]), b[i]), -c[i]) for i in range(2)]
    out.append(Change(node, "translation", _translation_turn(theta, k, kz, c, e, b[2], r_of)))
    out.append(Change(node, "angle", lambda p, cur: (add(cur[0], r_of(p) * theta),)))
    if abs(k - 1) > _TOL or abs(kz - 1) > _TOL:
        out.append(Change(node, "scale", _scale_lines(np.array([k, k, kz]), r_of)))
    return out


def _in_layouts(node) -> bool:
    """Whether every node from `node`'s parent up to the scene's root, or up to the top of
    a chain the timeline introduces later, is the node of a registered layout container
    (a core parent no owner stands for is not one)."""
    return all(isinstance(getattr(n, _owner_attr(), None), _layout_owner()) for n in _chain(node))


def _chain(node) -> list:
    """The nodes above `node` below the scene's root (all of them when the top is not on
    the scene yet)."""
    from .membership import _is_root

    out, n = [], node.parent
    while n is not None and not _is_root(n):
        out.append(n)
        n = n.parent
    return out


def _owner_attr() -> str:
    from .membership import _OWNER

    return _OWNER


def _layout_owner():
    from .owner import LayoutOwner

    return LayoutOwner


def _item_move(v, node, r_of) -> list[Change]:
    """An item of layout containers: the layout owns its slot as a translation, so the
    item's own move is a tween of its node's translation, which adds to the slot and to
    the container's pose. The chain records the vector in the scene's coordinates; it is
    taken into the item's here, through the containers' world transform as it stands at
    the move's start (read there: the base, and any clip before). A container that
    turns or scales during the move carries the move with it, as it does the item."""
    A, b, theta, centre, _ = _composed(v)
    if centre is not None or any(_not_one(A[i, i]) or (i != j and _nonzero(A[i, j]))
                                 for i in range(3) for j in range(3)):
        raise NotImplementedError(f"`.animate` turns or sizes {v._real!r}, an item of a layout container: only a "
                                  "move is available, as a turn or scale about the item's own centre needs its slot, "
                                  "which the layout places at build; turn or size it before the timeline, or animate "
                                  "the container")
    for n in _chain(node):
        if any(not is_expr(c) and c == 0 for c in (fold(x) for x in n.base("scale"))):
            raise NotImplementedError(f"`.animate` moves {v._real!r} inside {getattr(n, _owner_attr())!r}, which is "
                                      "collapsed (a scale of 0): a move has no measure in its coordinates; move it "
                                      "once the container has its size, or move the container")
    local = _into(node.parent, b, v._vs.captured)
    return [Change(node, "translation", _translation_lines(np.ones(3), local, r_of))]


def _into(parent, b, captured: bool) -> list:
    """The scene vector `b` in `parent`'s coordinates: W^-1 b, W the linear part of its
    world transform (read, column-major), by the rows of the adjugate (W's column cross
    products) over the determinant. A W a clip has collapsed when it is read has no
    inverse: the move is then none, not a non-finite one."""
    if not any(_nonzero(x) for x in b):
        return [0.0, 0.0, 0.0]
    W = [[parent.read_world(4 * col + row, captured=captured) for row in range(3)] for col in range(3)]

    def cross(p, q):
        return [add(p[1] * q[2], -(p[2] * q[1])), add(p[2] * q[0], -(p[0] * q[2])), add(p[0] * q[1], -(p[1] * q[0]))]

    def dot(p, q):
        out = 0.0
        for x, y in zip(p, q, strict=True):
            if _nonzero(y):
                out = add(out, x * y)
        return out

    rows = [cross(W[1], W[2]), cross(W[2], W[0]), cross(W[0], W[1])]
    det = dot(W[0], rows[0])
    from palladion import expr as X

    singular = X.eq(det, 0.0)
    safe = X.where(singular, 1.0, det)
    return [X.where(singular, 0.0, dot(r, b) / safe) for r in rows]


def _unturned(node, v, angle_ok: bool = False) -> None:
    """A stretch along the axes is a node's scale only where the node is not turned: its
    base must not be (a turn by a clip is the compile's to refuse)."""
    a = fold(node.base("angle"))
    q = [fold(c) for c in node.base("rotation")]
    turned = not angle_ok and (not isinstance(a, float) or abs(a) > _TOL)
    if turned or any(not isinstance(c, float) or abs(c) > _TOL for c in q[:3]):
        raise NotImplementedError(f"`.animate` stretches {v._real!r}, whose node is turned: in the scene's "
                                  "coordinates that is a shear, which a node's transform cannot hold: stretch it "
                                  "before it is turned, or write the shear as a warp (ApplyMatrix, V5)")


def _translation_lines(d, b, r_of):
    def value(p, cur):
        r = r_of(p)
        out = []
        for i in range(3):
            delta = add(add(d[i], -1.0) * cur[i] if _not_one(d[i]) else 0.0, b[i])
            out.append(add(cur[i], r * delta) if _nonzero(delta) else cur[i])
        return tuple(out)

    return value


def _scale_lines(d, r_of):
    def value(p, cur):
        r = r_of(p)
        return tuple(cur[i] * add(1.0, r * add(d[i], -1.0)) if _not_one(d[i]) else cur[i] for i in range(3))

    return value


def _translation_turn(theta, k, kz, c, e, bz, r_of):
    """About `c` by `r · theta`, scaled by `1 + r (k - 1)`, plus `r · e`; z along a line."""
    from palladion import expr as X

    def value(p, cur):
        r = r_of(p)
        a = r * theta
        cs, sn = X.cos(a), X.sin(a)
        s = add(1.0, r * (k - 1))
        dx, dy = add(cur[0], -c[0]), add(cur[1], -c[1])
        x = add(add(c[0], s * add(cs * dx, -(sn * dy))), r * e[0] if _nonzero(e[0]) else 0.0)
        y = add(add(c[1], s * add(sn * dx, cs * dy)), r * e[1] if _nonzero(e[1]) else 0.0)
        z = add(cur[2], r * add((kz - 1) * cur[2] if kz != 1 else 0.0, bz)) if (kz != 1 or _nonzero(bz)) else cur[2]
        return (x, y, z)

    return value


def _matmul(L, A) -> np.ndarray:
    """`L @ A`, where either may hold expressions (a size read at the start): a product by
    0 or 1 adds no node, so a uniform scale keeps one expression on the diagonal."""
    if L.dtype != object and A.dtype != object:
        return L @ A

    def mul(x, y):
        x, y = fold(x), fold(y)
        if not is_expr(x) and x == 0 or not is_expr(y) and y == 0:
            return 0.0
        if not is_expr(x) and x == 1:
            return y
        if not is_expr(y) and y == 1:
            return x
        return x * y

    out = np.empty((3, 3), dtype=object)
    for i in range(3):
        for j in range(3):
            acc = 0.0
            for k in range(3):
                acc = add(acc, mul(L[i, k], A[k, j]))
            out[i, j] = acc
    return out


def _not_one(v) -> bool:
    """Whether a factor may differ from 1 (an expression may)."""
    v = fold(v)
    return is_expr(v) or abs(v - 1) > _TOL


def _differs(a, b) -> bool:
    """Whether two factors may differ (one expression object is equal to itself)."""
    a, b = fold(a), fold(b)
    if is_expr(a) or is_expr(b):
        return a is not b
    return abs(a - b) > _TOL


def _nonzero(v) -> bool:
    v = fold(v)
    return not isinstance(v, (int, float)) or v != 0
