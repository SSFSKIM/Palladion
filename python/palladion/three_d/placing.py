"""Where a 3D object is and how large, as Python reads and edits it (C5).

Its points are its mesh's own, or a formula's over its grid, under its node's transform: a read and the
picture come from one place. The transform is `T · R · Rz(angle) · S`. Where all of `R` and `S` are numbers the
kernel's `Frame` keeps it, translation live or not. Where a size or a direction follows a value (`Sphere(radius=
r.value)`, a line between two moving points), `R` and `S` hold expressions, and this file composes edits onto
them and reads the box through them."""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.mobject.frame import Frame, add, affine_vector, authored, map_rows, matmul3, matrix_quaternion, mul, multiplied
from palladion.mobject.values import fold, is_expr

_TOL = 1e-12


def is_live(*values) -> bool:
    return any(is_expr(fold(v)) for v in values)


def numbers(node) -> bool:
    """Whether the node's turn and size are numbers, as the kernel's Frame needs them."""
    return not is_live(*node.current("rotation"), node.current("angle"), *node.current("scale"))


def matrix(q) -> np.ndarray:
    """The turn of a quaternion of any length but 0, as the evaluator takes it, its components live or not."""
    x, y, z, w = q
    n = 0.0
    for c in q:
        n = add(n, mul(c, c))
    k = 2.0 / n
    two = lambda a, b: mul(k, mul(a, b))  # noqa: E731
    minus = lambda a: mul(-1.0, a)  # noqa: E731
    rows = [[add(1.0, minus(add(two(y, y), two(z, z)))), add(two(x, y), minus(two(z, w))), add(two(x, z), two(y, w))],
            [add(two(x, y), two(z, w)), add(1.0, minus(add(two(x, x), two(z, z)))), add(two(y, z), minus(two(x, w)))],
            [add(two(x, z), minus(two(y, w))), add(two(y, z), two(x, w)), add(1.0, minus(add(two(x, x), two(y, y))))]]
    return np.array(rows, dtype=object)


def direction_turn(v, length) -> tuple:
    """The quaternion, of whatever length, that turns +z to `v` (its length `length`) by the shortest way; to -z, where
    every way is as short, over x."""
    back = add(length, v[2])
    if not is_live(*v, length):
        if float(back) <= 1e-9 * float(length):
            return 1.0, 0.0, 0.0, 0.0
        return tuple(float(c) for c in (-v[1], v[0], 0.0, back))
    turned = back > mul(1e-9, length)
    return (fold(X.where(turned, mul(-1.0, v[1]), 1.0)), fold(X.where(turned, v[0], 0.0)), 0.0,
            fold(X.where(turned, back, 0.0)))


def _state(node) -> tuple[list, list, list]:
    """Turn, size and place as they are authored, `angle` taken into the turn."""
    q = [fold(c) for c in authored(node, "rotation")]
    if not is_live(*q) and not any(q):
        q = [0.0, 0.0, 0.0, 1.0]
    angle = authored(node, "angle")
    angle = fold(angle[0] if isinstance(angle, (tuple, list)) else angle)
    if is_expr(angle) or angle != 0:
        half = mul(0.5, angle)
        s, c = (X.sin(half), X.cos(half)) if is_expr(half) else (math.sin(half), math.cos(half))
        q = multiplied(q, (0.0, 0.0, s, c))
    return q, [fold(c) for c in authored(node, "scale")], [fold(c) for c in authored(node, "translation")]


def map_live(node, points: np.ndarray) -> list:
    """`points` through the node's transform, as one group of points that hold expressions."""
    q, size, place = _state(node)
    turn = np.identity(3) if not is_live(*q) and q[3] and not any(q[:3]) else matrix(q)
    M = matmul3(turn, np.diag(np.array(size, dtype=object)))
    return [(map_rows(np.asarray(points, float).astype(object), M, place), (None, None, None))]


def edit_live(node, L, about) -> None:
    """Composes a turn, an even scale (mirrored or not), or a stretch along the axes of an object that is not turned,
    onto a transform that holds expressions, or by a factor that is one."""
    L = np.asarray(L)
    q, size, place = _state(node)
    diagonal = all(not is_expr(fold(L[i, j])) and abs(float(L[i, j])) < _TOL for i in range(3) for j in range(3) if i != j)
    along = [fold(L[i, i]) for i in range(3)]
    unturned = not is_live(*q) and max(abs(float(c)) for c in q[:3]) < _TOL
    even = diagonal and all(a is along[0] or not is_live(a, along[0]) and abs(a - along[0]) < _TOL * max(1.0, abs(a))
                            for a in along)
    if even or diagonal and unturned:
        size = [mul(a, s) for a, s in zip(along, size)]
    else:
        turn = L.astype(float) if not is_live(*L.reshape(-1)) else None
        k = 0.0 if turn is None else np.cbrt(np.linalg.det(turn))
        if turn is None or abs(k) < _TOL or np.abs(turn @ turn.T / k**2 - np.identity(3)).max() > 1e-9:
            raise TypeError(f"{node.type_name}: this stretch of a turned object is a shear, which a node's transform "
                            "cannot hold: stretch it before turning it")
        q = multiplied(matrix_quaternion(turn / k), q)
        size = [mul(float(k), s) for s in size]
    node.translation = tuple(affine_vector(L, place, about))
    node.rotation, node.angle, node.scale = tuple(q), 0.0, tuple(size)


class Hull(NamedTuple):
    """What a solid's outline is made of, exactly: discs across its axis, `(z, radius, ball)` each, thickened by a ball;
    or a box of these half sides, thickened by a ball."""

    discs: tuple = ()
    half: tuple | None = None
    ball: float = 0.0


def live_box(node, points: np.ndarray, hull: Hull | None = None) -> tuple[list, list]:
    """The least and the greatest of x, y and z that an object reaches under a transform that holds expressions."""
    q, size, place = _state(node)
    turned = is_live(*q) or not q[3] or any(q[:3])
    M = matmul3(matrix(q) if turned else np.identity(3), np.diag(np.array(size, dtype=object)))
    if hull is None and turned:
        raise TypeError(f"{node.type_name}: its turn or its size follows a value, so where its edges are is known only as "
                        "the scene plays: read it by `.live`, as `mesh.live.get_center()`")
    return box_under(M, place, hull or Hull(half=None), points)


def box_under(M, place, hull: Hull, points=None) -> tuple[list, list]:
    """The box of what `hull` says (or, where it says nothing, of `points`, under a map that turns nothing) under
    `x -> M x + place`."""
    low, high = [], []
    lo, hi = (points.min(0), points.max(0)) if not hull.discs and hull.half is None else (None, None)
    half = hull.half if lo is None else tuple(float(c) for c in (hi - lo) / 2)
    for i in range(3):
        row = M[i]
        if half is not None:
            middle, reach = place[i], 0.0
            for j in range(3):
                if lo is not None:
                    middle = add(middle, mul(row[j], float(lo[j] + hi[j]) / 2))
                reach = add(reach, mul(abs(row[j]), half[j]))
            if hull.ball:
                reach = add(reach, mul(hull.ball, _root(add(add(mul(row[0], row[0]), mul(row[1], row[1])),
                                                            mul(row[2], row[2])))))
            low.append(add(middle, mul(-1.0, reach)))
            high.append(add(middle, reach))
            continue
        across = add(mul(row[0], row[0]), mul(row[1], row[1]))
        disc, ball = _root(across), _root(add(across, mul(row[2], row[2])))
        ends = [(add(place[i], mul(row[2], z)), add(mul(d, disc), mul(b, ball))) for z, d, b in hull.discs]
        low.append(_least([add(m, mul(-1.0, r)) for m, r in ends], X.minimum))
        high.append(_least([add(m, r) for m, r in ends], X.maximum))
    return low, high


def turned_box(handle, ops, captured: bool):
    """The box of a solid, or of an object made of solids alone, as an `.animate` chain that turns has it so far (`ops`),
    from where it stands when the animation starts; None for anything else."""
    parts = [m for m in handle.get_family() if m.node is not None and not m.node.children]
    if not parts or any(getattr(m, "_HULL", None) is None for m in parts):
        return None
    low = high = None
    for m in parts:
        cell = lambda row, col, n=m.node: n.read_world(4 * col + row, captured=captured)  # noqa: E731
        M = np.array([[cell(i, j) for j in range(3)] for i in range(3)], dtype=object)
        place = [cell(i, 3) for i in range(3)]
        for op in ops:
            if op[0] == "shift":
                place = [add(a, b) for a, b in zip(place, op[1], strict=True)]
            else:
                M, place = matmul3(op[1], M), affine_vector(op[1], place, op[2])
        lo, hi = box_under(M, place, m._HULL)
        low = lo if low is None else [_least([a, b], X.minimum) for a, b in zip(low, lo)]
        high = hi if high is None else [_least([a, b], X.maximum) for a, b in zip(high, hi)]
    return low, high


def _root(v):
    return X.sqrt(v) if is_expr(v) else math.sqrt(v)


def _least(values: list, of):
    out = values[0]
    for v in values[1:]:
        out = of(out, v) if is_live(out, v) else float(of(out, v))
    return fold(out)


def map_points(node, points: np.ndarray, hull: Hull | None = None) -> list:
    """The mesh's points in the coordinates its node is drawn in; under a live turn or size, two corners of its box."""
    if numbers(node):
        return Frame(node).map_groups([(points, (None, None, None))])
    return [(np.array(live_box(node, points, hull), dtype=object), (None, None, None))]


def edit(node, L, about, v) -> None:
    if v is not None:
        node.translation = tuple(add(a, b) for a, b in zip(authored(node, "translation"), v, strict=True))
    elif numbers(node) and not is_live(*np.asarray(L).reshape(-1)):
        Frame(node).edit(np.asarray(L, float), about, None)
    else:
        edit_live(node, L, about)
