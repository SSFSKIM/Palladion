"""A node's transform as a base state (C3 AD2): how an object takes a place, a turn and a size,
each a number or a value that follows something.

An object's geometry is drawn by the engine under its node's transform, so a base edit
composes onto it: the point map `x -> M x + t` becomes `x -> L (M x + t - c) + c` for an
edit of linear part `L` about `c`. The node's local transform is `T · R · Rz(angle) · S`
(the evaluator's `local_transform`).

- Where `M` and `L` are numbers, `M` is written back as a turn about the z-axis (`angle`),
  otherwise as the quaternion `rotation`, and a scale.
- Where either follows a value, no matrix can be taken apart: the edit is composed part by
  part (`edit_live`), a turn as the angle it was given (`Turned`), so what is written stays
  as short as what the author said.

A stretch of a turned node is a lean (a shear), which that transform cannot hold, and is
refused. A path's numbers go on into its points (`vmobject.py`); its node holds what
follows a value.
"""

from __future__ import annotations

import math
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core.properties import UNSET, unit_quaternion
from palladion.ir import schema_fb as fb
from palladion.ir.schema_fb import ExprOp

from . import stepping as _stepping
from .values import _NUMBERS, Lin, fold, is_expr, lin_reduce, objects, split_constant

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())

_TOL = 1e-12
_EYE = np.eye(3)
_NONE3 = (None, None, None)
_FLOATS = [float] * 4
_UNTURNED = (0.0, 0.0, 0.0, 1.0)
_MIRRORED = np.array([[1.0, -1.0, 1.0], [-1.0, 1.0, 1.0], [1.0, 1.0, 1.0]])  # a turn in the picture seen in a mirror
_MOST = 256  # corners of an outline whose turned extent is worked out from expressions


def quaternion_matrix(q) -> np.ndarray:
    """The rotation the evaluator draws for an authored quaternion (normalized first)."""
    x, y, z, w = unit_quaternion(q)
    return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)],
                     [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)],
                     [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])


def matrix_quaternion(R: np.ndarray) -> tuple[float, float, float, float]:
    """The unit quaternion (x, y, z, w) of a rotation matrix (Shepperd's method)."""
    tr = R[0, 0] + R[1, 1] + R[2, 2]
    if tr > 0:
        s = math.sqrt(tr + 1.0) * 2
        q = ((R[2, 1] - R[1, 2]) / s, (R[0, 2] - R[2, 0]) / s, (R[1, 0] - R[0, 1]) / s, 0.25 * s)
    elif R[0, 0] > R[1, 1] and R[0, 0] > R[2, 2]:
        s = math.sqrt(1.0 + R[0, 0] - R[1, 1] - R[2, 2]) * 2
        q = (0.25 * s, (R[0, 1] + R[1, 0]) / s, (R[0, 2] + R[2, 0]) / s, (R[2, 1] - R[1, 2]) / s)
    elif R[1, 1] > R[2, 2]:
        s = math.sqrt(1.0 + R[1, 1] - R[0, 0] - R[2, 2]) * 2
        q = ((R[0, 1] + R[1, 0]) / s, 0.25 * s, (R[1, 2] + R[2, 1]) / s, (R[0, 2] - R[2, 0]) / s)
    else:
        s = math.sqrt(1.0 + R[2, 2] - R[0, 0] - R[1, 1]) * 2
        q = ((R[0, 2] + R[2, 0]) / s, (R[1, 2] + R[2, 1]) / s, 0.25 * s, (R[1, 0] - R[0, 1]) / s)
    n = math.sqrt(sum(c * c for c in q))
    return tuple(c / n for c in q)


def add(a, b):
    """`a + b` for numbers and expressions, adding no node for a zero."""
    if type(a) is float and type(b) is float:
        return b if a == 0 else a if b == 0 else a + b
    a, b = fold(a), fold(b)
    if not is_expr(a) and a == 0:
        return b
    if not is_expr(b) and b == 0:
        return a
    return fold(a + b)


def mul(a, b):
    """`a * b` for numbers and expressions, adding no node for a factor 0 or 1."""
    if type(a) is float and type(b) is float:
        return 0.0 if a == 0 or a != 1 and b == 0 else a * b
    a, b = fold(a), fold(b)
    for x, y in ((a, b), (b, a)):
        if not is_expr(x):
            if x == 0:
                return 0.0
            if x == 1:
                return y
    return fold(a * b)


def multiplied(a, b) -> list:
    """The quaternion of turning by `b` and then by `a`."""
    ax, ay, az, aw = a
    bx, by, bz, bw = b

    def total(*terms):
        out = 0.0
        for sign, p, q in terms:
            out = add(out, mul(sign, mul(p, q)))
        return out

    return [total((1., aw, bx), (1., ax, bw), (1., ay, bz), (-1., az, by)),
            total((1., aw, by), (-1., ax, bz), (1., ay, bw), (1., az, bx)),
            total((1., aw, bz), (1., ax, by), (-1., ay, bx), (1., az, bw)),
            total((1., aw, bw), (-1., ax, bx), (-1., ay, by), (-1., az, bz))]


def map_rows(a: np.ndarray, M=None, c=None) -> np.ndarray:
    """The rows of `a` (points, n×3) mapped by `x -> M x + c` (`M` the identity, `c` zero
    when not given): numpy's arithmetic when everything is a number; otherwise an object
    array, component by component with no node for a coefficient 0 or 1, so rows that
    hold the same values map to the same values (equal expressions are one object)."""
    numeric = (a.dtype != object and (M is None or np.asarray(M).dtype != object)
               and (c is None or not any(is_expr(fold(x)) for x in c)))
    if numeric:
        out = a if M is None else a @ np.asarray(M, dtype=float).T
        return out if c is None else out + np.asarray([fold(x) for x in c], dtype=float)
    n = a.shape[0]
    columns = [X.folded(a[:, j].tolist(), fold)[0] for j in range(3)]
    if M is not None:
        columns = [_sum_of_products(M[i], columns, n) for i in range(3)]
    if c is not None:
        columns = [X.pairwise(ExprOp.Add, v, [fold(x)] * n, add, True) for v, x in zip(columns, c, strict=True)]
    out = np.empty(a.shape, dtype=object)
    for i, v in enumerate(columns):
        out[:, i] = objects(v)
    return out


def _sum_of_products(coefficients, columns: list, n: int) -> list:
    v = [0.0] * n
    for m, x in zip(coefficients, columns, strict=True):
        v = X.pairwise(ExprOp.Add, v, X.pairwise(ExprOp.Mul, [fold(m)] * n, x, mul, True), add, True)
    return v


def matmul3(A, B) -> np.ndarray:
    """`A @ B` for 3×3 matrices: numpy's for numbers; with an expression among them, an
    object matrix with no node for a coefficient 0 or 1."""
    A, B = np.asarray(A), np.asarray(B)
    if A.dtype != object and B.dtype != object:
        return A @ B
    out = np.empty((3, 3), dtype=object)
    for i in range(3):
        for j in range(3):
            v = 0.0
            for k in range(3):
                v = add(v, mul(A[i, k], B[k, j]))
            out[i, j] = v
    return out


def add_column(a: np.ndarray, i: int, c: float) -> None:
    """Adds the number `c` to column `i` of `a` in place (folding, for an object array)."""
    if a.dtype == object:
        a[:, i] = objects(X.pairwise(ExprOp.Add, a[:, i].tolist(), [fold(c)] * a.shape[0], add, True))
    else:
        a[:, i] += c


def affine_vector(L: np.ndarray, v, about):
    """`L (v - about) + about`, componentwise, where `v` and `about` may hold expressions."""
    d = [add(v[j], -about[j]) for j in range(3)]
    out = []
    for i in range(3):
        acc = 0.0
        for j in range(3):
            lij = fold(L[i, j])
            if is_expr(lij) or lij != 0:
                acc = add(acc, mul(lij, d[j]))
        out.append(add(acc, about[i]))
    return out


def unrounded(L) -> np.ndarray:
    """A linear map for what follows a value: of numbers, without the rounding a turn by quarters leaves in the place of a
    0, which would be a term of every expression it maps."""
    return L if L.dtype == object else np.where(np.abs(L) <= _TOL * np.abs(L).max(), 0.0, L)


def moved_place(L, place, about) -> list:
    """`L (place - about) + about` of a node's place: what `place` and `about` share of one value cancels, and rounding
    leaves no term that follows one."""
    if is_live(*place, *about):
        L = unrounded(L)
    live, d = is_live(*L.reshape(-1)), []
    for v, c in zip(place, about, strict=True):
        (ev, nv), (ec, nc) = split_constant(v), split_constant(c)
        away = add(v, -c) if ev is not ec or ev is None else nv - nc
        d.append(0.0 if (live or ev is not None) and _is(away, 0.0) else away)
    return [add(_sum(mul(L[i, j], d[j]) for j in range(3)), about[i]) for i in range(3)]


def mapped_vector(M, v) -> np.ndarray:
    """`M v` for a vector of numbers: numbers, or where `M` follows a value an object array."""
    M = np.asarray(M)
    if M.dtype != object and np.asarray(v).dtype != object:
        return M @ v
    return np.array(affine_vector(M, v, (0.0, 0.0, 0.0)), dtype=object)


def authored(node, name: str):
    """The value property `name` of `node` was last given (the evaluator's default if
    never), beneath any clips: the object the node stores, which every write replaces,
    so a later write of equal numbers is told apart by identity."""
    v = node.stored(name)
    return UNSET[getattr(type(node), name).pid] if v is None else v


def is_live(*values) -> bool:
    return not _NUMBERS.issuperset(map(type, values)) and any([is_expr(fold(v)) for v in values])


def numbers(node) -> bool:
    """Whether the node's turn and size are numbers."""
    return not is_live(*node.current("rotation"), node.current("angle"), *node.current("scale"))


def matrix(q) -> np.ndarray:
    """The turn of a quaternion of any length but 0, as the evaluator takes it, its components live or not."""
    x, y, z, w = q
    n = 0.0
    for c in q:
        n = add(n, mul(c, c))
    k = fold(2.0 / n)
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


class Turned(np.ndarray):
    """The matrix of a turn that follows a value, which keeps what a node holds of it: the axis and the angle it was made
    of, or a quaternion. Any arithmetic on it gives a plain matrix (neither)."""

    axis = angle = quaternion = None


def turned(axis, angle) -> Turned:
    """The turn by `angle`, a value, about `axis` (Rodrigues' formula, as Manim's `rotation_matrix`)."""
    u = np.asarray(axis, dtype=float)
    u = [float(c) for c in u / np.linalg.norm(u)]
    c, s = X.cos(angle), X.sin(angle)
    less = add(1.0, mul(-1.0, c))
    out = np.empty((3, 3), dtype=object).view(Turned)
    for i in range(3):
        for j in range(3):
            if i == j:
                out[i, j] = 1.0 if u[i] * u[i] == 1.0 else add(c, mul(u[i] * u[i], less))
            else:
                k = 3 - i - j
                out[i, j] = add(mul(u[i] * u[j], less), mul(u[k] * (1.0 if (j - i) % 3 == 2 else -1.0), s))
    out.axis, out.angle = tuple(u), angle
    return out


def parts(node) -> list:
    """The node's size and turn as edits to make one after another, each of which another node can take in."""
    q, angle, size, _ = _authored_parts(node)
    out = [np.diag(np.array(size, dtype=object if is_live(*size) else float))]
    if is_expr(angle):
        out.append(turned((0.0, 0.0, 1.0), angle))
    elif angle != 0:
        c, s = math.cos(angle), math.sin(angle)
        out.append(np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]]))
    if is_live(*q):
        turn = matrix(q).view(Turned)
        turn.quaternion = tuple(q)
        out.append(turn)
    elif any(q[:3]):
        out.append(quaternion_matrix(q))
    return out


def linear_of(node) -> np.ndarray:
    """The node's linear part `R · Rz(angle) · S`, read from its base properties now
    (whatever clips the compile has written on them: those are the engine's); in a baked
    call, from the frame's (`Node.current`). Numbers, or an object matrix where its turn or
    its size follows a value."""
    if not _IN_CALL and node.is_unturned():
        return _EYE.copy()
    q, a, size = node.current("rotation"), node.current("angle"), node.current("scale")
    if is_live(*q, a, *size):
        turn = _EYE if not is_live(*q) and not any(q[:3]) else matrix(q) if is_live(*q) else quaternion_matrix(q)
        a = fold(a)
        if is_expr(a) or a != 0:
            c, s = (X.cos(a), X.sin(a)) if is_expr(a) else (math.cos(a), math.sin(a))
            turn = matmul3(turn, np.array([[c, mul(-1.0, s), 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]], dtype=object))
        return matmul3(turn, np.array([[size[0], 0.0, 0.0], [0.0, size[1], 0.0], [0.0, 0.0, size[2]]], dtype=object))
    unturned = [*map(type, q)] == _FLOATS and q == _UNTURNED
    R = _EYE if unturned else quaternion_matrix(q)
    a = float(a)
    if unturned and a == 0:  # only a scale
        return _EYE * np.array([float(k) for k in size])
    c, s = math.cos(a), math.sin(a)
    Rz = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
    return (R @ Rz) * np.array([float(k) for k in size])


class Placed:
    """Points that stand still in their own coordinates under a map that follows a value, `x -> M x + c`: what a read
    of a turned or sized object is given in the place of its points. Its extremes are worked out from the numbers it
    has (`end`, `middle`); as an array it is its rows, each an expression."""

    dtype, ndim = np.dtype(object), 2

    def __init__(self, points: np.ndarray, M, c=(0.0, 0.0, 0.0), size=None):
        """`size`: how much longer the map makes every length, where it keeps shapes."""
        self.points, self.M, self.c, self.size = np.asarray(points, dtype=float), M, list(c), size
        self._rows = self._away = None

    @property
    def shape(self):
        return self.points.shape

    def __len__(self) -> int:
        return len(self.points)

    def __array__(self, dtype=None, copy=None):
        if self._rows is None:
            self._rows = map_rows(self.points.astype(object), self.M, self.c)
        return self._rows if dtype is None or np.dtype(dtype) == object else self._rows.astype(dtype)

    def __getitem__(self, index):
        if isinstance(index, (int, np.integer)):
            return self.at(self.points[index])
        return np.asarray(self)[index]

    def at(self, p: np.ndarray) -> np.ndarray:
        """Where the map puts the one point `p`."""
        return map_rows(np.asarray(p, dtype=object).reshape(1, 3), self.M, self.c)[0]

    def __iter__(self):
        return iter(np.asarray(self))

    def __add__(self, v) -> Placed:
        return Placed(self.points, self.M, [a + float(b) for a, b in zip(self.c, v, strict=True)], self.size)

    def under(self, M, size=None) -> Placed:
        return Placed(self.points, matmul3(M, self.M), affine_vector(M, self.c, (0.0, 0.0, 0.0)),
                      None if size is None or self.size is None else mul(size, self.size))

    def corners(self) -> Placed:
        """Those of its points that can be the farthest one way, whatever the map is."""
        moving = [j for j in range(3) if self._span(j)[0] != self._span(j)[1]]
        kept = _hull(self.points, moving) if len(moving) == 2 else np.unique(self.points, axis=0)
        if len(kept) > _MOST:
            raise TypeError(f"where an outline of {len(self)} points reaches while its turn or its size follows a value "
                            "is known only as the scene plays: read it by `.live`, as `mob.live.get_center()`")
        return Placed(kept, self.M, self.c)

    def _reaches(self) -> tuple[np.ndarray, bool]:
        """Its corners from the middle of its box, and whether each has another as far on the other side, as in a box, an
        ellipse or a line: then only one of the two is given, and the middle stays the middle however it is turned."""
        if self._away is None:
            away = self.corners().points - (self.points.min(0) + self.points.max(0)) / 2
            near = 1e-9 * max(1.0, float(np.abs(self.points).max()))
            away[np.abs(away) <= near] = 0.0
            even = all(np.abs(away + p).max(1).min() <= near for p in away)
            if even:
                away = away[[not p.any() or p[p != 0][0] > 0 for p in away]]
            self._away = away, even
        return self._away

    def _span(self, j: int) -> tuple[float, float]:
        column = self.points[:, j]
        return float(column.min()), float(column.max())

    def _parts(self, dim: int) -> tuple:
        """What does not depend on which point it is, and `(column, factor)` of what does."""
        still, moving = self.c[dim], []
        for j in range(3):
            m, (lo, hi) = fold(self.M[dim, j]), self._span(j)
            if is_expr(m) or m != 0:
                still = add(still, mul(m, (lo + hi) / 2))
                if hi > lo:
                    moving.append((j, m))
        return still, moving

    def middle(self, dim: int):
        """The middle of its extent along `dim` where that is one place, else None."""
        still, moving = self._parts(dim)
        return still if len(moving) < 2 or self._reaches()[1] else None

    def end(self, dim: int, take_min: bool) -> Lin:
        """The least or the greatest of its points along `dim`."""
        still, moving = self._parts(dim)
        if not moving:
            return _as_lin(still)
        if len(moving) == 1:
            (j, m), = moving
            lo, hi = self._span(j)
            return _as_lin(add(still, mul((lo - hi) / 2 if take_min else (hi - lo) / 2, abs(m))))
        away, even = self._reaches()
        far = [_sum(mul(m, float(p[j])) for j, m in moving) for p in away]
        if even:  # as far one way as the other
            far = lin_reduce([Lin.of(abs(v)) for v in far], False).value()
            return _as_lin(add(still, mul(-1.0, far) if take_min else far))
        return _as_lin(add(still, lin_reduce([Lin.of(v) for v in far], take_min).value()))


def _as_lin(v) -> Lin:
    e, c = split_constant(v)
    return Lin(c, e)


def _sum(terms):
    out = 0.0
    for t in terms:
        out = add(out, t)
    return out


def _hull(points: np.ndarray, columns) -> np.ndarray:
    """The rows of `points` at the corners of the convex outline of the two `columns` (Andrew's monotone chain)."""
    flat = points[:, columns]
    order = np.lexsort((flat[:, 1], flat[:, 0]))
    near = 1e-12 * max(1.0, float(np.abs(flat).max())) ** 2

    def chain(rows):
        out = []
        for i in rows:
            while len(out) > 1:
                (ax, ay), (bx, by), (cx, cy) = flat[out[-2]], flat[out[-1]], flat[i]
                if (bx - ax) * (cy - ay) - (by - ay) * (cx - ax) > near:
                    break
                out.pop()
            out.append(i)
        return out[:-1]

    return points[chain(order) + chain(order[::-1])]


class Frame:
    """A node's transform as `x -> M x + t`, read from the node's base properties when
    made: they are the state (an author may set them directly), so a frame is made for
    each read or edit and holds nothing between them."""

    def __init__(self, node):
        self.node = node
        self._M = None
        self.t = [fold(c) for c in node.current("translation")]  # the frame's, in a baked call

    @property
    def M(self) -> np.ndarray:
        if self._M is None:
            self._M = linear_of(self.node)
        return self._M

    def map_groups(self, groups):
        """Point groups in the node's coordinates, mapped to its parent's. Numbers under a turn or a size that
        follows a value are handed on as they are, with their map (`Placed`)."""
        live = self.M.dtype == object
        size = lengthens(self.node) if live or any([isinstance(a, Placed) for a, _ in groups]) else None
        out, still = [], None
        for a, off in groups:
            if isinstance(a, Placed):
                mapped = a.under(self.M, size)
            elif live and a.dtype != object:
                mapped = Placed(a, self.M, size=size)
            else:
                mapped = map_rows(a, self.M)
                if off[0] is None and off[1] is None and off[2] is None:  # its place is the node's alone, split once
                    if still is None:
                        parts = [split_constant(v) for v in self.t]
                        still = tuple([e for e, _ in parts]), [(i, c) for i, (_, c) in enumerate(parts) if c != 0]
                    for i, c in still[1]:
                        add_column(mapped, i, c)
                    out.append((mapped, still[0]))
                    continue
            exprs = []
            for i in range(3):
                v = self.t[i]
                for j in range(3):
                    if off[j] is not None and (is_expr(self.M[i, j]) or self.M[i, j] != 0):
                        v = add(v, mul(self.M[i, j], off[j]) if live else self.M[i, j] * off[j])
                if isinstance(mapped, Placed):
                    v, mapped.c[i] = add(v, mapped.c[i]), 0.0
                e, c = split_constant(v)
                if isinstance(mapped, Placed):
                    mapped.c[i] = c
                elif c != 0:
                    add_column(mapped, i, c)
                exprs.append(e)
            out.append((mapped, tuple(exprs)))
        return out

    def edit(self, L, about, v) -> None:
        """Composes a base edit onto the node, writing only what it changes: a shift
        the translation, a linear edit the translation, turn and scale."""
        node = self.node
        if v is not None:
            self.t = [add(self.t[i], v[i]) for i in range(3)]
            node.translation = tuple(self.t)
            return
        if np.asarray(L).dtype == object or not numbers(node):
            edit_live(node, L, about)
            self.__init__(node)
            return
        M = L @ self.M
        linear = _decompose(M, node.type_name)  # refuses before anything changes
        self.t = moved_place(L, self.t, about) if is_live(*self.t, *about) else affine_vector(L, self.t, about)
        self._M = M
        node.translation = tuple(self.t)
        node.rotation, node.angle, node.scale = linear


# -- an edit of a turn and a size that follow values -------------------------------------------
def solid(node) -> bool:
    """Whether what `node` draws is 3D, itself or in part: then a turn of it is a turn in space, about OUT too."""
    return node.KIND == fb.NodeKind.Surface or any(solid(c) for c in node.children)


def own_linear(node, prop: str) -> list:
    """The components of `node`'s `rotation`, `angle` or `scale` now. One that is another node's, by a read of it, is given
    as that node has it unless an animation changes that: what follows a node that stands level stands level itself."""
    v = node.current(prop)
    return [_followed(fold(c)) for c in (v if isinstance(v, (tuple, list)) else (v,))]


def _followed(c):
    r = c.owner if is_expr(c) and c.op == ExprOp.Read else None
    if r is None or r.captured or r.channel != "property":
        return c
    prop = r.node.property_names()[r.property]
    return own_linear(r.node, prop)[r.component] if prop in ("rotation", "angle", "scale") and not r.node.clips(prop) else c


def tilted(node) -> bool:
    """Whether the node's own turn, as authored, is not one about OUT."""
    return any(not _is(c, 0.0) for c in own_linear(node, "rotation")[:2])


def even(node) -> bool:
    """Whether a node's size, as authored, is one number for x, y and z, mirrored or not."""
    size = [_signed(c)[1] for c in own_linear(node, "scale")]
    if any(is_expr(c) for c in size):
        return size[0] is size[1] is size[2]
    return size[0] > 0 and max(size) - min(size) <= _TOL * max(size)


def hand(node) -> int:
    """1 where the node, as authored, keeps the way round of what lies in the picture, -1 where it mirrors it or turns it
    over, 0 where it stretches it or a value tilts it."""
    x, y = (fold(c) for c in node.current("rotation")[:2])
    if not even(node) or is_live(x, y):
        return 0
    (across, _), (up, _) = (_signed(c) for c in node.current("scale")[:2])
    return int(across * up) if x * x + y * y <= .5 else -int(across * up)


def _signed(v) -> tuple:
    """A factor as its sign, where that is said, and the rest."""
    v = fold(v)
    if not is_expr(v):
        return math.copysign(1.0, v), abs(v)
    a, b = v.args if v.op == X.Op.Mul else (None, None)
    return (-1.0, b) if a is not None and a.op == X.Op.Const and a.value == -1.0 else (1.0, v)


def _sized(k, size):
    """`k * size`, its sign first: sizes that are one but for a mirror stay so, as expressions, whatever comes after."""
    (s, k), (t, size) = _signed(k), _signed(size)
    return mul(s * t, mul(k, size))


def lengthens(node):
    """How much longer the node's size makes every length, mirrored or not; None where it stretches."""
    x, y, z = (_signed(v)[1] for v in node.current("scale"))
    if is_live(x, y, z):
        return abs(x) if x is y is z else None
    return x if max(x, y, z) - min(x, y, z) <= _TOL * max(x, y, z) else None


def tilts(L) -> bool:
    """Whether a linear map takes depth into the picture."""
    return not (_is(L[0, 2], 0.0) and _is(L[1, 2], 0.0))


def _is(v, number: float) -> bool:
    """Whether `v` is known to be `number`."""
    v = fold(v)
    return not is_expr(v) and abs(v - number) <= _TOL


def _alike(a, b) -> bool:
    a, b = fold(a), fold(b)
    return a is b or not is_live(a, b) and abs(a - b) <= _TOL * max(1.0, abs(a))


def along_axes(L) -> list | None:
    """The three factors of a map along the axes; None for any other."""
    if any(not _is(L[i, j], 0.0) for i in range(3) for j in range(3) if i != j):
        return None
    return [fold(L[i, i]) for i in range(3)]


def less(a, b):
    """`a - b`, exactly 0 (or the difference of the constants) where both share one expression: a point and the place
    it is turned about, wherever a value has them, are apart by a number."""
    (ea, ca), (eb, cb) = split_constant(a), split_constant(b)
    if ea is eb:
        return ca - cb
    return add(a, mul(-1.0, b))


def in_plane(L) -> tuple | None:
    """`L` as `(turn, size, mirrored, depth)`, where it takes the picture plane to itself and keeps its shapes: `R(turn)`
    times one size, of x or y mirrored first (0 or 1, or None), and its factor in depth. None for any other."""
    if isinstance(L, Turned) and L.axis is not None:
        return (L.angle if L.axis[2] > 0 else mul(-1.0, L.angle), 1.0, None, 1.0) if abs(L.axis[2]) == 1.0 else None
    if is_live(*np.asarray(L).reshape(-1)) or any(not _is(v, 0.0) for v in (L[0, 2], L[1, 2], L[2, 0], L[2, 1])):
        return None
    a, b, c, d = (float(v) for v in (L[0, 0], L[0, 1], L[1, 0], L[1, 1]))
    k = math.hypot(a, c)
    near = 1e-9 * max(k, math.hypot(b, d))
    if k == 0 or not (abs(a - d) <= near and abs(b + c) <= near or abs(a + d) <= near and abs(b - c) <= near):
        return None
    mirrored = None if abs(a - d) <= near and abs(b + c) <= near else int(a > 0)
    turn = math.atan2(-c, -a) if mirrored == 0 else math.atan2(c, a)
    return (0.0 if abs(turn) <= _TOL else turn), (1.0 if _is(k, 1.0) else k), mirrored, float(L[2, 2])


def _turn_in_space(L) -> tuple | None:
    """`L` as `(quaternion, size)` where it is a turn about any axis times one size, mirrored or not; else None."""
    if isinstance(L, Turned) and L.quaternion is not None:
        return L.quaternion, 1.0
    if isinstance(L, Turned) and L.axis is not None:
        half = mul(0.5, L.angle)
        return tuple(mul(X.sin(half), u) for u in L.axis) + (X.cos(half),), 1.0
    if is_live(*np.asarray(L).reshape(-1)):
        return None
    turn = np.asarray(L, dtype=float)
    k = float(np.cbrt(np.linalg.det(turn)))
    if abs(k) < _TOL or np.abs(turn @ turn.T / k**2 - np.identity(3)).max() > 1e-9:
        return None
    return matrix_quaternion(turn / k), k


def _state(node) -> tuple[list, list, list]:
    """Turn, size and place as they are authored, `angle` taken into the turn."""
    q, angle, size, place = _authored_parts(node)
    if is_expr(angle) or angle != 0:
        half = mul(0.5, angle)
        s, c = (X.sin(half), X.cos(half)) if is_expr(half) else (math.sin(half), math.cos(half))
        q = multiplied(q, (0.0, 0.0, s, c))
    return q, size, place


def _authored_parts(node) -> tuple:
    q = [fold(c) for c in authored(node, "rotation")]
    if not is_live(*q) and not any(q):
        q = [*_UNTURNED]
    angle = authored(node, "angle")
    angle = fold(angle[0] if isinstance(angle, (tuple, list)) else angle)
    return q, angle, [fold(c) for c in authored(node, "scale")], [fold(c) for c in authored(node, "translation")]


def edit_live(node, L, about) -> None:
    """Composes `x -> L (x - about) + about` onto a transform that holds expressions, or by a turn or a factor that is
    one. What is flat and stands in the picture plane turns by its `angle`, and a mirror turns it the other way; what is
    3D, or tilted, turns by its `rotation`. A stretch along the axes is held where no turn is in its way."""
    L = unrounded(np.asanyarray(L))
    q, angle, size, place = _authored_parts(node)
    along = along_axes(L)
    flat = not solid(node)
    if flat and not is_live(*q) and abs(q[2]) <= _TOL and abs(q[3]) <= _TOL:  # turned over by numbers: held as a mirror
        angle, size = add(2 * math.atan2(q[1], q[0]), mul(-1.0, angle)), [size[0], *(_sized(-1.0, k) for k in size[1:])]
        q = [*_UNTURNED]
    flat = flat and _is(q[0], 0.0) and _is(q[1], 0.0)
    if along is not None and _alike(along[0], along[1]) and _alike(along[0], along[2]):
        size = [_sized(along[0], s) for s in size]
    elif flat and (plane := in_plane(L)) is not None:
        turn, k, mirrored, depth = plane
        if mirrored is not None:
            angle, q = mul(-1.0, angle), [q[0], q[1], mul(-1.0, q[2]), q[3]]
        angle = add(turn, angle)
        size = [_sized(-k if mirrored == 0 else k, size[0]), _sized(-k if mirrored == 1 else k, size[1]), _sized(depth, size[2])]
    elif (spun := _turn_in_space(L)) is not None:
        q = multiplied(spun[0], q)
        size = [_sized(spun[1], s) for s in size]
    elif along is not None:
        size = [_sized(k, s) for k, s in zip(_through(node, q, angle, along), size, strict=True)]
    else:
        raise TypeError(f"{node.type_name}: this map leans it (a shear), which a node's transform cannot hold, and its turn or "
                        "size follows a value: map it before giving it that value")
    node.translation = tuple(moved_place(L, place, about))
    node.rotation, node.angle, node.scale = tuple(q), angle, tuple(size)


def _through(node, q, angle, along) -> list:
    """The factors along the scene's axes as factors along the node's own: another order of them where it is turned by
    quarters, and no order where it is turned otherwise."""
    if not is_live(*q, angle):
        c, s = math.cos(angle), math.sin(angle)
        U = quaternion_matrix(q) @ np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
        if np.all((np.abs(U) < 1e-9) | (np.abs(np.abs(U) - 1) < 1e-9)):
            return [along[int(np.argmax(np.abs(U[:, j])))] for j in range(3)]
    follows = "follows a value" if is_live(*node.current("rotation"), node.current("angle")) else "is not by quarters"
    raise TypeError(f"{node.type_name}: a stretch of it along the axes is a shear, which a node's transform cannot hold, "
                    f"since its turn {follows}: stretch it before turning it")


def inverse(A) -> np.ndarray:
    """`A^-1`; of a matrix that follows values, by its adjugate, or as what it is known to be."""
    if isinstance(A, Turned) and A.axis is not None:
        return turned(A.axis, mul(-1.0, A.angle))
    if isinstance(A, Turned) and A.quaternion is not None:
        turn = np.asarray(A).T.view(Turned)
        turn.quaternion = (*(mul(-1.0, c) for c in A.quaternion[:3]), A.quaternion[3])
        return turn
    A = np.asarray(A)
    if A.dtype != object:
        return np.linalg.inv(A)
    if (along := along_axes(A)) is not None:
        return np.diag(np.array([fold(1.0 / k) for k in along], dtype=object))
    cross = lambda p, q: [less(mul(p[i - 2], q[i - 1]), mul(p[i - 1], q[i - 2])) for i in range(3)]  # noqa: E731
    rows = [cross(A[:, 1], A[:, 2]), cross(A[:, 2], A[:, 0]), cross(A[:, 0], A[:, 1])]
    det = _sum(mul(a, b) for a, b in zip(A[:, 0], rows[0], strict=True))
    out = np.empty((3, 3), dtype=object)
    for i in range(3):
        for j in range(3):
            v = fold(rows[i][j])
            out[i, j] = v if not is_expr(v) and v == 0 else fold(v / det)
    return out


def taken_in(L, A, Ai, keeps_shape):
    """`A^-1 L A`: an edit of the scene in the coordinates `A` places. A size of all three axes is the same there, and a
    turn by a value the same turn about the axis as it lies there, where the owners keep shapes: `keeps_shape()` is then 1,
    or -1 where they mirror the picture, in which a turn runs the other way."""
    if L.dtype != object and np.asarray(A).dtype != object:
        return matmul3(matmul3(Ai, L), A)
    along = along_axes(L)
    if along is not None and (_alike(along[0], along[1]) and _alike(along[0], along[2]) or along_axes(A) is not None):
        return L
    spun = L if isinstance(L, Turned) and L.axis is not None else None
    if spun is not None and (way := keeps_shape()):
        if is_live(*np.asarray(A).reshape(-1)):
            if all(_is(A[i, j], 0.0) for i, j in ((0, 2), (1, 2), (2, 0), (2, 1))) and abs(spun.axis[2]) == 1.0:
                return L if way > 0 else turned(spun.axis, mul(-1.0, spun.angle))
        else:
            axis = np.asarray(Ai, dtype=float) @ np.array(spun.axis)
            return turned(axis, spun.angle if np.linalg.det(np.asarray(A, dtype=float)) > 0 else mul(-1.0, spun.angle))
    if spun is None and (plane := in_plane(L)) is not None and plane[2] is None and all(
            _is(A[i, j], 0.0) for i, j in ((0, 2), (1, 2), (2, 0), (2, 1))) and (way := keeps_shape()):
        return L if way > 0 else L * _MIRRORED  # turns in one plane do not mind their order
    raise TypeError("inside what is stretched unevenly, or turned by a value, this edit is a lean (a shear), which a node's "
                    "transform cannot hold: edit the object before what holds it is, or edit what holds it")


def _decompose(M: np.ndarray, what: str):
    """`M` as the node's (rotation, angle, scale): `R · Rz(angle) · S`, about z as `angle`."""
    s = np.linalg.norm(M, axis=0)
    if np.linalg.det(M) < 0:
        s[2] = -s[2]
    if np.any(s == 0):
        raise ValueError(f"{what}: a scale by 0 leaves nothing to draw")
    Q = M / s
    if np.max(np.abs(Q.T @ Q - np.identity(3))) > 1e-9:
        raise TypeError(f"{what}: this stretch of a turned node is a shear, which a node's transform cannot hold: "
                        "stretch it before turning it")
    scale = tuple(float(k) for k in s)
    if abs(Q[2, 2] - 1) < _TOL and abs(Q[0, 2]) < _TOL and abs(Q[1, 2]) < _TOL:
        return (0.0, 0.0, 0.0, 1.0), math.atan2(Q[1, 0], Q[0, 0]), scale
    return matrix_quaternion(Q), 0.0, scale


def frame_of(handle) -> Frame:
    return Frame(handle.node)


# -- where a solid is and how large -----------------------------------------------------------
def map_live(node, points: np.ndarray) -> list:
    """`points` through the node's transform, as one point group."""
    return Frame(node).map_groups([(np.asarray(points, dtype=float), _NONE3)])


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
        return Frame(node).map_groups([(points, _NONE3)])
    return [(np.array(live_box(node, points, hull), dtype=object), _NONE3)]


def edit(node, L, about, v) -> None:
    Frame(node).edit(L, about, v)


__all__ = ["Frame", "Hull", "Placed", "Turned", "add", "add_column", "affine_vector", "along_axes", "authored", "box_under",
           "direction_turn", "edit", "edit_live", "even", "frame_of", "in_plane", "inverse", "is_live", "lengthens", "less", "linear_of",
           "live_box", "map_live", "map_points", "map_rows", "mapped_vector", "matmul3", "matrix", "matrix_quaternion", "moved_place", "mul",
           "multiplied", "numbers", "parts", "quaternion_matrix", "solid", "taken_in", "tilted", "tilts", "turned", "turned_box", "unrounded"]
