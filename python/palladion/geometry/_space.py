"""Manim's space and sequence helpers the shapes use, ported operation for operation.

Ported from `manim/utils/space_ops.py` (`angle_of_vector`, `cartesian_to_spherical`,
`cross`, `line_intersection`, `perpendicular_bisector`, `midpoint`, `compass_directions`,
`regular_vertices`) and `manim/utils/iterables.py` (`adjacent_n_tuples`,
`adjacent_pairs`) of Manim CE 0.20.1 (MIT; licences in this directory, NOTICE.md).

Each takes expressions too (an expression path's arithmetic, C3 AD6): with no
expression among its inputs it is Manim's own; with one, the same arithmetic on
expressions, or, where Manim's would read a number (`complex()`, a test of a norm, a
sign, a turn by `rotate`), a form that agrees with it to rounding (`arctan2`, `where`,
the turn's matrix). `varies`, `norm`, `unit`, `times`, `pick`, `sign`, `angle_between`
and `turn` are those forms.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.mobject import manim_math as mm
from palladion.mobject.manim_math import angle_between_vectors, normalize  # noqa: F401 (re-exported)
from palladion.mobject.values import Vector, in_plane, pack, point
from palladion.theme.constants import OUT, RIGHT, TAU


def varies(v) -> bool:
    """Whether `v` (a number, an expression or an array) holds an expression."""
    if isinstance(v, Expr):
        return True
    if isinstance(v, (list, tuple)) or (isinstance(v, np.ndarray) and v.dtype == object):
        return any(varies(x) for x in (v.flat if isinstance(v, np.ndarray) else v))
    return False


def norm(vector):
    """`np.linalg.norm` of a vector; with an expression among its components, the square
    root of the sum of their squares, as an expression (a component that is the number 0
    adds no node)."""
    if not varies(vector):
        return np.linalg.norm(vector)
    total = 0.0
    for c in vector:
        if isinstance(c, Expr) or c != 0:
            total = c * c if isinstance(total, float) and total == 0 else total + c * c
    return np.sqrt(total)


def pick(condition, if_true, if_false):
    """Python's `if_true if condition else if_false`; for a condition that is an
    expression, `where` (both values are computed)."""
    if isinstance(condition, Expr):
        return X.where(condition, if_true, if_false)
    return if_true if condition else if_false


def sign(x):
    """`np.sign`; of an expression, the same by `where`."""
    if not isinstance(x, Expr):
        return np.sign(x)
    return X.where(0.0 < x, 1.0, X.where(x < 0.0, -1.0, 0.0))


def unit(vector):
    """`normalize`; a vector that varies is divided by its norm, and is the zero vector
    where its norm is 0, as Manim's is (by `where`); a component that is the number 0
    stays 0."""
    if not varies(vector):
        return normalize(np.asarray(vector, dtype=float))
    n = norm(vector)
    positive = 0.0 < n
    return point([X.where(positive, c / n, 0.0) if isinstance(c, Expr) or c != 0 else 0.0 for c in vector])


def angle_between(v1, v2):
    """`angle_between_vectors`; with an expression, the same arithmetic on expressions."""
    if not (varies(v1) or varies(v2)):
        return angle_between_vectors(v1, v2)
    u1, u2 = unit(v1), unit(v2)
    return 2 * np.arctan2(norm(u1 - u2), norm(u1 + u2))


def times(vector, k):
    """`vector * k`; with an expression in either, on a `Vector`, which adds no node for a
    component 0 or 1 (a point in the plane keeps the number 0 for z)."""
    if varies(vector) or varies(k):
        return Vector([*vector]) * k
    return vector * k


def rotate_vector(vector, angle, axis=OUT) -> np.ndarray:
    """Manim's; with an expression angle (about OUT), the turn's matrix of its cosine and
    sine, and with a vector that varies, the product with no node for an entry 0 or 1."""
    if not (varies(vector) or varies(angle)):
        return mm.rotate_vector(vector, angle, axis)
    if varies(angle):
        if varies(axis) or not np.array_equal(np.asarray(axis, dtype=float), OUT):
            raise TypeError("a vector is turned by an expression about the screen's normal (OUT) only")
        c, s = np.cos(angle), np.sin(angle)
        matrix = np.array([[c, -s, 0.0], [s, c, 0.0], [0.0, 0.0, 1.0]], dtype=object)
    else:
        matrix = mm.rotation_matrix(angle, axis)
    vector = np.asarray(vector, dtype=object)
    if len(vector) == 2:
        vector = np.append(vector, 0.0)
    return pack(mm._matmul(matrix, vector.reshape(3, 1)).reshape(3))


def turn(mobject, angle, about_point=None):
    """`mobject.rotate(angle, about_point=...)`; by an expression, the turn's matrix by
    `apply_matrix` about the same point (Manim's default, the centre), which leaves the
    sheen direction as it was."""
    if not varies(angle):
        return mobject.rotate(angle, about_point=about_point)
    c, s = np.cos(angle), np.sin(angle)
    return mobject.apply_matrix(np.array([[c, -s], [s, c]], dtype=object),
                                about_point=mobject.get_center() if about_point is None else about_point)


def angle_of_vector(vector) -> float:
    if varies(vector):  # `np.angle` is the arctangent of the imaginary part over the real
        return np.arctan2(vector[1], vector[0])
    if isinstance(vector, np.ndarray) and len(vector.shape) > 1:
        if vector.shape[0] < 2:
            raise ValueError("Vector must have the correct dimensions. (2, n)")
        c_vec = np.empty(vector.shape[1], dtype=np.complex128)
        c_vec.real = vector[0]
        c_vec.imag = vector[1]
        return np.angle(c_vec)
    return np.angle(complex(*vector[:2]))


def cartesian_to_spherical(vec) -> np.ndarray:
    if varies(vec):  # a vector that varies is taken as not null (it has no number to test)
        r = norm(vec)
        phi = np.arccos(vec[2] / r) if varies(vec[2]) or vec[2] != 0 else np.arccos(0.0)
        return np.array([r, np.arctan2(vec[1], vec[0]), phi], dtype=object)
    norm_ = np.linalg.norm(vec)
    if norm_ == 0:
        return np.zeros(3)
    r = norm_
    phi = np.arccos(vec[2] / r)
    theta = np.arctan2(vec[1], vec[0])
    return np.array([r, theta, phi])


def cross(v1, v2) -> np.ndarray:
    return np.array([v1[1] * v2[2] - v1[2] * v2[1], v1[2] * v2[0] - v1[0] * v2[2], v1[0] * v2[1] - v1[1] * v2[0]])


def line_intersection(line1, line2) -> np.ndarray:
    if varies(line1) or varies(line2):
        line1, line2 = ([in_plane(p) for p in line] for line in (line1, line2))
        # Manim's products of homogeneous points. A difference, named: where the lines
        # are parallel Manim raises, and here the point is the first line's start (the
        # shape built on it is degenerate there, and finite).
        if any(varies(p[2]) or p[2] != 0 for p in (*line1, *line2)):
            raise ValueError("Coords must be in the xy-plane.")
        a, b = (cross([p[0], p[1], 1.0], [q[0], q[1], 1.0]) for p, q in (line1, line2))
        x, y, z = cross(a, b)
        parallel = X.eq(z, 0.0)
        return point([X.where(parallel, line1[0][0], x / z), X.where(parallel, line1[0][1], y / z), 0.0])
    if any(np.array([line1, line2])[:, :, 2].reshape(-1)):
        raise ValueError("Coords must be in the xy-plane.")
    padded = (np.pad(np.array(i)[:, :2], ((0, 0), (0, 1)), constant_values=1) for i in (line1, line2))
    line1, line2 = (cross(*i) for i in padded)
    x, y, z = cross(line1, line2)
    if z == 0:
        raise ValueError("The lines are parallel, there is no unique intersection point.")
    return np.array([x / z, y / z, 0])


def center_of_mass(points) -> np.ndarray:
    return np.average(points, 0, np.ones(len(points)))


def midpoint(point1, point2):
    return center_of_mass([point1, point2])


def perpendicular_bisector(line, norm_vector=OUT) -> list:
    p1 = line[0]
    p2 = line[1]
    direction = cross(p1 - p2, norm_vector)
    m = midpoint(p1, p2)
    return [m + direction, m - direction]


def compass_directions(n: int = 4, start_vect=RIGHT) -> np.ndarray:
    angle = TAU / n
    return np.array([rotate_vector(start_vect, k * angle) for k in range(n)])


def regular_vertices(n: int, *, radius: float = 1, start_angle: float | None = None) -> tuple[np.ndarray, float]:
    if start_angle is None:
        start_angle = 0 if n % 2 == 0 else TAU / 4
    start_vector = rotate_vector(RIGHT * radius, start_angle)
    vertices = compass_directions(n, start_vector)
    return vertices, start_angle


def adjacent_n_tuples(objects, n: int):
    return zip(*([*objects[k:], *objects[:k]] for k in range(n)), strict=True)


def adjacent_pairs(objects):
    return adjacent_n_tuples(objects, 2)
