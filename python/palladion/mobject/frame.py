"""A node's transform as a base state (C3 AD2): how a typeset node, an owner and a
wrapped node take Manim's base edits.

Such a handle's geometry is drawn by the engine under its node's transform, so a base
edit composes onto it: the point map `x -> M x + t` becomes `x -> L (M x + t - c) + c`
for an edit of linear part `L` about `c`. `M` is constant; `t` may hold expressions.
The node's local transform is `T · R · Rz(angle) · S` (the evaluator's
`local_transform`), so `M` is written back as a rotation and a scale: about the
z-axis as `angle`, otherwise as the quaternion `rotation`. A stretch of a turned node
is a shear, which that transform cannot hold, and is refused.
"""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.core.properties import UNSET
from palladion.ir.schema_fb import ExprOp

from .values import fold, is_expr, objects, split_constant

_TOL = 1e-12
_EYE = np.eye(3)
_FLOATS = [float] * 4


def unit_quaternion(q) -> tuple[float, float, float, float]:
    """The evaluator's `unit_quaternion`: an authored rotation divided by its length, the
    identity when that length is zero or not finite."""
    q = [float(c) for c in q]
    length = math.sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3])
    if not (length > 0) or not math.isfinite(length):
        return (0.0, 0.0, 0.0, 1.0)
    return tuple(c / length for c in q)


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
    a, b = fold(a), fold(b)
    if not is_expr(a) and a == 0:
        return b
    if not is_expr(b) and b == 0:
        return a
    return fold(a + b)


def mul(a, b):
    """`a * b` for numbers and expressions, adding no node for a factor 0 or 1."""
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


def authored(node, name: str):
    """The value property `name` of `node` was last given (the evaluator's default if
    never), beneath any clips: the object the node stores, which every write replaces,
    so a later write of equal numbers is told apart by identity."""
    prop = getattr(type(node), name)
    return node._props.get(prop.pid, UNSET[prop.pid])


def linear_of(node) -> np.ndarray:
    """The node's linear part `R · Rz(angle) · S`, read from its base properties now
    (whatever clips the compile has written on them: those are the engine's); in a baked
    call, from the frame's (`Node.current`)."""
    q = node.current("rotation")
    unturned = [*map(type, q)] == _FLOATS and q == (0.0, 0.0, 0.0, 1.0)
    R = _EYE if unturned else quaternion_matrix(q)
    a = float(node.current("angle"))
    if unturned and a == 0:  # only a scale
        return _EYE * np.array([float(k) for k in node.current("scale")])
    c, s = math.cos(a), math.sin(a)
    Rz = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]])
    return (R @ Rz) * np.array([float(k) for k in node.current("scale")])


class Frame:
    """A node's transform as `x -> M x + t`, read from the node's base properties when
    made: they are the state (an author may set them directly), so a frame is made for
    each read or edit and holds nothing between them."""

    def __init__(self, node):
        self.node = node
        self.M = linear_of(node)
        self.t = [fold(c) for c in node.current("translation")]  # the frame's, in a baked call

    def map_groups(self, groups):
        """Point groups in the node's coordinates, mapped to its parent's."""
        out, still = [], None
        for a, off in groups:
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
                    if off[j] is not None and self.M[i, j] != 0:
                        v = add(v, self.M[i, j] * off[j])
                e, c = split_constant(v)
                if c != 0:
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
        M = L @ self.M
        linear = _decompose(M, node.type_name)  # refuses before anything changes
        self.t = affine_vector(L, self.t, about)
        self.M = M
        node.translation = tuple(self.t)
        node.rotation, node.angle, node.scale = linear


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


__all__ = ["Frame", "frame_of", "authored", "linear_of", "add", "mul", "map_rows", "matmul3", "add_column",
           "affine_vector", "quaternion_matrix", "matrix_quaternion"]
