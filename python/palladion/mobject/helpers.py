"""Manim's vector and curve helpers, as `from manim import *` gives them (V3-helpers).

`normalize`, `rotate_vector`, `angle_of_vector`, `angle_between_vectors`,
`rotation_matrix`, `rotation_about_z`, `z_to_vector`, `center_of_mass`, `midpoint`,
`line_intersection`, `perpendicular_bisector`, `shoelace`, `complex_to_R3`,
`R3_to_complex` (Manim's `utils/space_ops.py`), `interpolate`, `bezier`,
`partial_bezier_points` (`utils/bezier.py`) and `clip` (`utils/simple_functions.py`);
`sigmoid` is `palladion.rate`'s. Ported from Manim CE 0.20.1 (MIT: MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file).

Given numbers, each computes Manim's numbers by Manim's arithmetic (`manim_math`).
Given expressions (a `ValueTracker`'s value, `time()`, a point holding them) the vector
helpers return expressions: a point is a `Vector`, a scalar an `Expr`, a matrix an
object array. A test Manim makes in Python becomes `where()` (`normalize`'s zero
vector, `clip`'s bounds, SciPy's small-angle series in `rotation_matrix`). The checks
that only refuse an input are made on the components that are numbers:
`line_intersection` of lines that become parallel at some time gives a non-finite point
there where Manim raises. `z_to_vector` picks its frame by a test on the vector, which
has no expression form: it refuses expressions and names `rotation_matrix`.
"""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.expr import Expr

from . import manim_math as mm
from .frame import add, mul
from .tracker import ComplexValue
from .values import Vector, as_point, fold, is_expr, pack, point

OUT = np.array((0.0, 0.0, 1.0))
RIGHT = np.array((1.0, 0.0, 0.0))
UP = np.array((0.0, 1.0, 0.0))

__all__ = ["normalize", "rotate_vector", "angle_of_vector", "angle_between_vectors", "rotation_matrix",
           "rotation_about_z", "z_to_vector", "center_of_mass", "midpoint", "line_intersection",
           "perpendicular_bisector", "shoelace", "complex_to_R3", "R3_to_complex", "interpolate", "clip", "bezier",
           "partial_bezier_points"]


def _has(*values) -> bool:
    """Whether an expression is among `values` (numbers, sequences, arrays, complex values)."""
    for v in values:
        if isinstance(v, Expr):
            return True
        if isinstance(v, ComplexValue):
            if isinstance(v.real, Expr) or isinstance(v.imag, Expr):
                return True
        elif isinstance(v, np.ndarray):
            if v.dtype == object and _has(*v.reshape(-1)):
                return True
        elif isinstance(v, (list, tuple)) and _has(*v):
            return True
    return False


def _arraylike(v) -> bool:
    return isinstance(v, (np.ndarray, list, tuple))


def _comps(v) -> list:
    return list(np.asarray(v, dtype=object).reshape(-1)) if isinstance(v, np.ndarray) else list(v)


def _dot(a, b):
    out = 0.0
    for x, y in zip(a, b, strict=True):
        out = add(out, mul(x, y))
    return out


def _norm(v):
    return X.sqrt(_dot(v, v)) if _has(v) else math.sqrt(sum(float(x) * float(x) for x in v))


def _cross(a, b):
    """Manim's `space_ops.cross`: its arithmetic for numbers, a list of components otherwise."""
    if not _has(a, b):
        return np.array([a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]])
    return [add(mul(a[1], b[2]), -mul(a[2], b[1])), add(mul(a[2], b[0]), -mul(a[0], b[2])),
            add(mul(a[0], b[1]), -mul(a[1], b[0]))]


def _matvec(M, v) -> np.ndarray:
    return point([_dot(list(row), v) for row in np.asarray(M, dtype=object)])


# -- space_ops -------------------------------------------------------------------------

def normalize(vect, fall_back=None):
    """`vect` scaled to length 1; `fall_back` (or zeros) where its length is 0."""
    if not _has(vect, fall_back):
        return mm.normalize(vect, fall_back)
    a = np.asarray(vect, dtype=object)
    c = list(a.reshape(-1))
    n = _norm(c)
    safe = X.where(n > 0, n, 1.0)
    fb = (list(np.broadcast_to(np.asarray(fall_back, dtype=object), a.shape).reshape(-1)) if fall_back is not None
          else [0.0] * len(c))
    out = np.array([X.where(n > 0, x / safe, f) for x, f in zip(c, fb, strict=True)], dtype=object)
    return pack(out.reshape(a.shape))


def rotation_matrix(angle, axis, homogeneous: bool = False) -> np.ndarray:
    """SciPy's `Rotation.from_rotvec(angle * normalize(axis)).as_matrix()`, as Manim's."""
    if not _has(angle, axis):
        m = mm.rotation_matrix(angle, axis)
    else:
        k = _comps(normalize(axis))
        rv = [mul(angle, x) for x in k]
        a = X.sqrt(_dot(rv, rv))
        a2 = a * a
        scale = X.where(a <= 1e-3, 0.5 - a2 / 48 + a2 * a2 / 3840, X.sin(a / 2) / X.where(a <= 1e-3, 1.0, a))
        x, y, z, w = scale * rv[0], scale * rv[1], scale * rv[2], X.cos(a / 2)
        x2, y2, z2, w2 = x * x, y * y, z * z, w * w
        xy, zw, xz, yw, yz, xw = x * y, z * w, x * z, y * w, y * z, x * w
        m = np.array([[x2 - y2 - z2 + w2, 2 * (xy - zw), 2 * (xz + yw)],
                      [2 * (xy + zw), -x2 + y2 - z2 + w2, 2 * (yz - xw)],
                      [2 * (xz - yw), 2 * (yz + xw), -x2 - y2 + z2 + w2]], dtype=object)
    if not homogeneous:
        return m
    h = np.eye(4, dtype=m.dtype)
    h[:3, :3] = m
    return h


def rotation_about_z(angle) -> np.ndarray:
    if not _has(angle):
        c, s = np.cos(angle), np.sin(angle)
        return np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]])
    c, s = X.cos(angle), X.sin(angle)
    return np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]], dtype=object)


def rotate_vector(vector, angle, axis=OUT):
    """`vector` (2 or 3 components) rotated by `angle` about `axis`."""
    if len(vector) > 3:
        raise ValueError("Vector must have the correct dimensions.")
    if not _has(vector, angle, axis):
        return mm.rotate_vector(vector, angle, axis)
    c = _comps(vector)
    if len(c) == 2:
        c.append(0.0)
    return _matvec(rotation_matrix(angle, axis), c)


def angle_of_vector(vector):
    """The angle of `vector`'s x and y in the plane (of each column of a 2 x n array)."""
    if not _has(vector):
        if isinstance(vector, np.ndarray) and len(vector.shape) > 1:
            if vector.shape[0] < 2:
                raise ValueError("Vector must have the correct dimensions. (2, n)")
            c_vec = np.empty(vector.shape[1], dtype=np.complex128)
            c_vec.real = vector[0]
            c_vec.imag = vector[1]
            return np.angle(c_vec)
        return np.angle(complex(*vector[:2]))
    if isinstance(vector, np.ndarray) and len(vector.shape) > 1:
        if vector.shape[0] < 2:
            raise ValueError("Vector must have the correct dimensions. (2, n)")
        return pack([X.arctan2(y, x) for x, y in zip(vector[0], vector[1], strict=True)])
    c = _comps(vector)
    return X.arctan2(c[1], c[0])  # numpy's angle of x + iy


def angle_between_vectors(v1, v2):
    if not _has(v1, v2):
        return mm.angle_between_vectors(v1, v2)
    n1, n2 = _comps(normalize(v1)), _comps(normalize(v2))
    return 2 * X.arctan2(_norm([add(a, -b) for a, b in zip(n1, n2, strict=True)]),
                         _norm([add(a, b) for a, b in zip(n1, n2, strict=True)]))


def z_to_vector(vector) -> np.ndarray:
    """The rotation taking OUT to `vector`'s direction (Manim's `space_ops.z_to_vector`)."""
    if _has(vector):
        raise TypeError("z_to_vector() of a vector holding expressions: it picks its frame by testing the vector, "
                        "which an expression cannot do in Python. Give it numbers, or build the rotation with "
                        "rotation_matrix(angle, axis), which takes expressions")
    axis_z = mm.normalize(vector)
    axis_y = mm.normalize(_cross(axis_z, RIGHT))
    axis_x = _cross(axis_y, axis_z)
    if np.linalg.norm(axis_y) == 0:
        axis_x = mm.normalize(_cross(UP, axis_z))
        axis_y = -_cross(axis_x, axis_z)
    return np.array([axis_x, axis_y, axis_z]).T


def center_of_mass(points):
    """The mean of `points`."""
    if not _has(points):
        return np.average(points, 0, np.ones(len(points)))
    rows = [np.asarray(p, dtype=object) for p in points]
    mean = [_sum([r.reshape(-1)[i] for r in rows]) / len(rows) for i in range(rows[0].size)]
    if rows[0].ndim == 0:
        return mean[0]  # points that are numbers: the mean is one, as numpy's average
    return pack(np.array(mean, dtype=object).reshape(rows[0].shape))


def _sum(values):
    out = 0.0
    for v in values:
        out = add(out, v)
    return out


def midpoint(point1, point2):
    return center_of_mass([point1, point2])


def line_intersection(line1, line2):
    """Where the lines through `line1`'s and `line2`'s two points cross, in the xy-plane."""
    line1, line2 = ([as_point(p) for p in line] for line in (line1, line2))
    if not _has(line1, line2):
        if any(np.array([line1, line2])[:, :, 2].reshape(-1)):
            raise ValueError("Coords must be in the xy-plane.")
        padded = (np.pad(np.array(i)[:, :2], ((0, 0), (0, 1)), constant_values=1) for i in (line1, line2))
        line1, line2 = (_cross(*i) for i in padded)
        x, y, z = _cross(line1, line2)
        if z == 0:
            raise ValueError("The lines are parallel, there is no unique intersection point.")
        return np.array([x / z, y / z, 0])
    rows = [[_comps(p) for p in line] for line in (line1, line2)]
    for line in rows:
        for p in line:
            z = fold(p[2])
            if is_expr(z):
                raise TypeError("line_intersection() of a point whose z coordinate varies: Manim's lines lie in the "
                                "xy-plane, which a varying z cannot be checked to keep; give each point z = 0 (its x "
                                "and y may vary)")
            if z != 0:
                raise ValueError("Coords must be in the xy-plane.")
    # Lines that are parallel at some time give a non-finite point there: Manim's refusal is a Python test.
    l1, l2 = (_cross([a[0], a[1], 1.0], [b[0], b[1], 1.0]) for a, b in rows)
    x, y, z = _cross(l1, l2)
    return point([x / z, y / z, 0.0])


def perpendicular_bisector(line, norm_vector=OUT):
    """Two points on the perpendicular bisector of `line`'s two points, in the plane normal to `norm_vector`."""
    line = [as_point(p) for p in line]
    if not _has(line, norm_vector):
        p1, p2 = line[0], line[1]
        direction = _cross(p1 - p2, norm_vector)
        m = midpoint(p1, p2)
        return [m + direction, m - direction]
    p1, p2 = _comps(line[0]), _comps(line[1])
    direction = _cross([add(a, -b) for a, b in zip(p1, p2, strict=True)], _comps(norm_vector))
    m = _comps(midpoint(point(p1), point(p2)))
    return [point([add(a, b) for a, b in zip(m, direction, strict=True)]),
            point([add(a, -b) for a, b in zip(m, direction, strict=True)])]


def shoelace(x_y):
    """The signed area under the polyline of `x_y`'s rows (numpy's trapezoid rule, Manim's sign)."""
    if not _has(x_y):
        return mm.shoelace(np.asarray(x_y))
    xs, ys = [r[0] for r in x_y], [r[1] for r in x_y]
    return _sum([(xs[i + 1] - xs[i]) * (ys[i + 1] + ys[i]) / 2.0 for i in range(len(xs) - 1)])


def complex_to_R3(complex_num):
    if isinstance(complex_num, (Expr, ComplexValue)):
        z = ComplexValue.of(complex_num)
        return point([z.real, z.imag, 0.0])
    return np.array((complex_num.real, complex_num.imag, 0))


def R3_to_complex(point):  # Manim's parameter name, shadowing the module's point() here
    if not _has(point):
        return complex(*point[:2])
    c = _comps(point)
    return ComplexValue(c[0], c[1])


# -- bezier and simple_functions -----------------------------------------------------------

def _obj(v):
    """`v` as an array that broadcasts with an expression on either side."""
    if not _arraylike(v):
        return v
    a = np.asarray(v)
    return a.astype(object).view(Vector) if a.ndim else a.item()


def interpolate(start, end, alpha):
    """`(1 - alpha) * start + alpha * end`, of numbers, arrays, or points as they are written."""
    if any(isinstance(v, (tuple, list)) for v in (start, end)):
        start, end = (np.asarray(v) if isinstance(v, (tuple, list)) else v for v in (start, end))
        if sorted(np.shape(v) for v in (start, end)) == [(2,), (3,)]:
            start, end = as_point(start), as_point(end)
    if _has(start, end, alpha) and (_arraylike(start) or _arraylike(end)):
        # An expression on the left of an array has no operator (expr's take numbers): each
        # array goes on the left of its product and of the sum; the same sum.
        s_term = _obj(start) * (1 - alpha) if _arraylike(start) else (1 - alpha) * start
        e_term = _obj(end) * alpha if _arraylike(end) else alpha * end
        p = s_term + e_term if _arraylike(start) else e_term + s_term
        if isinstance(p, Vector) and (hasattr(start, "_plot_opacity") or hasattr(end, "_plot_opacity")):
            p._plot_opacity = ((1 - alpha) * getattr(start, "_plot_opacity", 1.)
                               + alpha * getattr(end, "_plot_opacity", 1.))
        return p
    return (1 - alpha) * start + alpha * end


def clip(a, min_a, max_a):
    """`min_a` below it, `max_a` above it, else `a` (Manim's order of tests)."""
    if _has(a, min_a, max_a):
        return X.where(a < min_a, min_a, X.where(a > max_a, max_a, a))
    if a < min_a:
        return min_a
    if a > max_a:
        return max_a
    return a


def bezier(points):
    """The Bezier curve with control points `points`, as a function of t."""
    P = np.asarray(points)
    degree = P.shape[0] - 1
    numeric = mm.bezier(points) if degree <= 3 else _nth_grade(P)

    def curve(t):
        if not isinstance(t, Expr):
            return numeric(t)
        Q = _obj(P)
        mt = 1 - t
        if degree == 0:
            return Q[0] * 1.0
        if degree == 1:
            return Q[0] + (Q[1] - Q[0]) * t
        if degree == 2:
            return Q[0] * (mt * mt) + Q[1] * (2 * t * mt) + Q[2] * (t * t)
        if degree == 3:
            return Q[0] * (mt * mt * mt) + Q[1] * (3 * t * mt * mt) + Q[2] * (3 * t * t * mt) + Q[3] * (t * t * t)
        B = [Q[i] for i in range(degree + 1)]
        for i in range(degree):
            B = [B[j] + (B[j + 1] - B[j]) * t for j in range(degree - i)]
        return B[0]

    return curve


def _nth_grade(P: np.ndarray):
    degree = P.shape[0] - 1

    def nth_grade_bezier(t):
        is_scalar = not isinstance(t, np.ndarray)
        # expressions among the points or the times: an object workspace
        dtype = object if P.dtype == object or (not is_scalar and t.dtype == object) else float
        if is_scalar:
            B = np.empty((1, *P.shape), dtype=dtype)
        else:
            t = t.reshape(-1, *[1 for _ in P.shape])
            B = np.empty((t.shape[0], *P.shape), dtype=dtype)
        B[:] = P
        for i in range(degree):
            B[:, : degree - i] += t * (B[:, 1: degree - i + 1] - B[:, : degree - i])
        return B[0, 0] if is_scalar else B[:, 0]

    return nth_grade_bezier


def partial_bezier_points(points, a, b) -> np.ndarray:
    """The control points of the part of a Bezier curve from t = a to t = b."""
    # A constant expression is its number; a varying bound takes no Python branch.
    a, b = fold(a), fold(b)
    if not is_expr(a) and a == 1:
        arr = np.array(points)
        arr[:] = arr[-1]
        return arr
    if not is_expr(b) and b == 0:
        arr = np.array(points)
        arr[:] = arr[0]
        return arr
    points = np.asarray(points)
    degree = points.shape[0] - 1
    if degree == 3:
        if not _has(a, b):
            return mm.partial_bezier_points(points, a, b)
        ma, mb = 1 - a, 1 - b
        a2, b2, ma2, mb2 = a * a, b * b, ma * ma, mb * mb
        a3, b3, ma3, mb3 = a2 * a, b2 * b, ma2 * ma, mb2 * mb
        portion = np.array([[ma3, 3 * ma2 * a, 3 * ma * a2, a3],
                            [ma2 * mb, 2 * ma * a * mb + ma2 * b, a2 * mb + 2 * ma * a * b, a2 * b],
                            [ma * mb2, a * mb2 + 2 * ma * mb * b, 2 * a * mb * b + ma * b2, a * b2],
                            [mb3, 3 * mb2 * b, 3 * mb * b2, b3]], dtype=object)
        return _rows(portion, points)
    if degree == 2:
        ma, mb = 1 - a, 1 - b
        portion = np.array([[ma * ma, 2 * a * ma, a * a], [ma * mb, a * mb + ma * b, a * b],
                            [mb * mb, 2 * b * mb, b * b]])
        return mm._matmul(portion, points) if portion.dtype != object else _rows(portion, points)
    if degree == 1:
        if _has(a, b, points):
            P = _obj(points)
            d = P[1] - P[0]
            return np.array([P[0] + d * a, P[0] + d * b], dtype=object).view(Vector)
        direction = points[1] - points[0]
        return np.array([points[0] + a * direction, points[0] + b * direction])
    if degree == 0:
        return points
    if _has(a, b, points):
        raise TypeError("partial_bezier_points() of a curve of degree above 3 takes numbers; for expressions, "
                        "split it into cubics (VMobject's points) first")
    arr = np.array(points, dtype=float)
    N = arr.shape[0]
    if a != 0:
        for i in range(1, N):
            arr[: N - i] += a * (arr[1: N - i + 1] - arr[: N - i])
    if b != 1:
        mu = (1 - b) / (1 - a)
        for i in range(1, N):
            arr[i:] += mu * (arr[i - 1: -1] - arr[i:])
    return arr


def _rows(M: np.ndarray, P: np.ndarray) -> np.ndarray:
    """`M @ P` where `M` holds expressions, for control values of any trailing shape (a
    number each, or a point each)."""
    P = np.asarray(P, dtype=object)
    flat = P.reshape(P.shape[0], -1)
    out = np.empty((M.shape[0], flat.shape[1]), dtype=object)
    for i in range(M.shape[0]):
        for d in range(flat.shape[1]):
            out[i, d] = _dot(list(M[i]), list(flat[:, d]))
    return pack(out.reshape((M.shape[0], *P.shape[1:])))
