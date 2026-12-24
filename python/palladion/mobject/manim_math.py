"""Manim's point arithmetic, ported (C3 AD1, AD4: the same result needs the same arithmetic).

Ported from Manim CE 0.20.1 (MIT: the licences of 3Blue1Brown and of the Manim Community
developers, MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file):
`manim/utils/bezier.py` (`bezier`, `partial_bezier_points`, `subdivide_bezier`,
`bezier_remap`, `interpolate`, `integer_interpolate`, the smooth-handle solvers,
`is_closed`, `proportions_along_bezier_curve_for_point`), `manim/utils/space_ops.py`
(`normalize`, `rotation_matrix`, `angle_between_vectors`, `rotate_vector`, `shoelace`),
`manim/utils/iterables.py` (`make_even`, `remove_list_redundancies`, `list_update`) and
`manim/utils/color/core.py` (`color_gradient`, `interpolate_color`), operation for
operation. `rotation_matrix` goes through SciPy's
`Rotation.from_rotvec(...).as_matrix()` in Manim; its quaternion arithmetic is written
out here, so SciPy is not a dependency.
"""

from __future__ import annotations

import math
from functools import reduce

import numpy as np

from .values import fold, is_expr

OUT = np.array((0.0, 0.0, 1.0))
DOWN = np.array((0.0, -1.0, 0.0))


_ANCHORS: dict[int, np.ndarray] = {}


def anchor_rows(n: int) -> np.ndarray:
    """The rows of a path's `n` points that are its curves' ends, each curve's two in turn."""
    rows = _ANCHORS.get(n)
    if rows is None:
        first = np.arange(0, n - n % 4, 4)
        rows = _ANCHORS[n] = np.stack([first, first + 3], axis=1).reshape(-1)
    return rows


# -- space_ops -------------------------------------------------------------------------

def normalize(vect, fall_back=None) -> np.ndarray:
    norm = np.linalg.norm(vect)
    if norm > 0:
        return np.array(vect) / norm
    return fall_back or np.zeros(len(vect))


def rotation_matrix(angle: float, axis) -> np.ndarray:
    """SciPy's `Rotation.from_rotvec(angle * normalize(axis)).as_matrix()`."""
    rv = angle * normalize(axis)
    a = math.sqrt(rv[0] * rv[0] + rv[1] * rv[1] + rv[2] * rv[2])
    if a <= 1e-3:
        a2 = a * a
        scale = 0.5 - a2 / 48 + a2 * a2 / 3840
    else:
        scale = math.sin(a / 2) / a
    x, y, z, w = scale * rv[0], scale * rv[1], scale * rv[2], math.cos(a / 2)
    x2, y2, z2, w2 = x * x, y * y, z * z, w * w
    xy, zw, xz, yw, yz, xw = x * y, z * w, x * z, y * w, y * z, x * w
    return np.array([[x2 - y2 - z2 + w2, 2 * (xy - zw), 2 * (xz + yw)],
                     [2 * (xy + zw), -x2 + y2 - z2 + w2, 2 * (yz - xw)],
                     [2 * (xz - yw), 2 * (yz + xw), -x2 - y2 + z2 + w2]])


def cross(v1, v2) -> np.ndarray:
    return np.array([v1[1] * v2[2] - v1[2] * v2[1], v1[2] * v2[0] - v1[0] * v2[2], v1[0] * v2[1] - v1[1] * v2[0]])


def angle_between_vectors(v1, v2) -> float:
    return 2 * np.arctan2(np.linalg.norm(normalize(v1) - normalize(v2)),
                          np.linalg.norm(normalize(v1) + normalize(v2)))


def rotate_vector(vector, angle: float, axis=OUT) -> np.ndarray:
    if len(vector) > 3:
        raise ValueError("Vector must have the correct dimensions.")
    if len(vector) == 2:
        vector = np.append(vector, 0)
    return rotation_matrix(angle, axis) @ vector


def onto_ends(curr_start, curr_end, start, end) -> tuple:
    """Manim's `put_start_and_end_on` between these ends, all numbers and the first two apart: the factor and the angle
    and axis of the turn, both about `curr_start`."""
    curr_vect, target_vect = curr_end - curr_start, end - start
    normal = cross(curr_vect, target_vect)
    axis = normalize(normal) if np.linalg.norm(normal) != 0 else OUT
    return (np.linalg.norm(target_vect) / np.linalg.norm(curr_vect), angle_between_vectors(curr_vect, target_vect), axis)


def put_on_ends(points: np.ndarray, curr_start, start, size, angle, axis) -> np.ndarray:
    """`points` taken by what `onto_ends` gives, and to `start`: a scale, a turn and a shift, each as an edit of its own
    makes it."""
    points = size * (points - curr_start)
    points += curr_start
    points = np.dot(points - curr_start, rotation_matrix(angle, axis).T)
    points += curr_start
    return points + (start - curr_start)


def get_unit_normal(v1, v2, tol: float = 1e-6) -> np.ndarray:
    """Manim's `space_ops.get_unit_normal`: the unit normal of two vectors, with its
    fallbacks for null and aligned ones."""
    v1, v2 = np.asarray(v1), np.asarray(v2)
    div1, div2 = max(np.abs(v1)), max(np.abs(v2))
    if div1 == 0.0:
        if div2 == 0.0:
            return DOWN.copy()
        u = v2 / div2
    elif div2 == 0.0:
        u = v1 / div1
    else:
        u1, u2 = v1 / div1, v2 / div2
        cp = np.cross(u1, u2)
        cp_norm = np.sqrt(np.dot(cp, cp))
        if cp_norm > tol:
            return cp / cp_norm
        u = u1
    if abs(u[0]) < tol and abs(u[1]) < tol:
        return DOWN.copy()
    cp = np.array([-u[0] * u[2], -u[1] * u[2], u[0] * u[0] + u[1] * u[1]])
    return cp / np.sqrt(np.dot(cp, cp))


def shoelace(x_y) -> float:
    return np.trapezoid(x_y[:, 1], x_y[:, 0])


def shoelace_direction(x_y) -> str:
    return "CW" if shoelace(x_y) > 0 else "CCW"


# -- bezier ------------------------------------------------------------------------------

def interpolate(start, end, alpha):
    return (1 - alpha) * start + alpha * end


def integer_interpolate(start: float, end: float, alpha: float) -> tuple[int, float]:
    if alpha >= 1:
        return (int(end - 1), 1.0)
    if alpha <= 0:
        return (int(start), 0)
    value = int(interpolate(start, end, alpha))
    residue = ((end - start) * alpha) % 1
    return (value, residue)


def bezier(points):
    """The cubic (or lower) Bezier curve through `points` as a function of t. Points with
    expressions are taken as a `Vector`: its arithmetic adds no node for a 0 or a 1, so
    the curve at t = 0 and t = 1 is its end points' own objects, and a concrete read of
    a point it gives keeps root I1's guard."""
    P = np.asarray(points)
    if P.dtype == object:
        from .values import Vector

        P = P.view(Vector)
    degree = P.shape[0] - 1
    if degree == 0:
        return lambda t: np.ones_like(t) * P[0]
    if degree == 1:
        return lambda t: P[0] + t * (P[1] - P[0])
    if degree == 2:
        def quadratic(t):
            t2 = t * t
            mt = 1 - t
            return mt * mt * P[0] + 2 * t * mt * P[1] + t2 * P[2]
        return quadratic
    if degree == 3:
        def cubic(t):
            t2 = t * t
            t3 = t2 * t
            mt = 1 - t
            mt2 = mt * mt
            mt3 = mt2 * mt
            return mt3 * P[0] + 3 * t * mt2 * P[1] + 3 * t2 * mt * P[2] + t3 * P[3]
        return cubic
    raise NotImplementedError("Bezier curves of degree above 3")


def length_pieces(curves: np.ndarray, samples: int = 10) -> np.ndarray:
    """The lengths of the chords between `samples` even samples of each cubic of `curves` (their control
    points, n x 4 x 3 numbers), n x (samples - 1): Manim's `get_nth_curve_length_pieces` for all of them,
    by `bezier`'s own arithmetic, so to the bit."""
    t = np.linspace(0, 1, samples)[:, None]
    P = np.asarray(curves)[:, :, None, :]
    t2 = t * t
    t3 = t2 * t
    mt = 1 - t
    mt2 = mt * mt
    mt3 = mt2 * mt
    p = mt3 * P[:, 0] + 3 * t * mt2 * P[:, 1] + 3 * t2 * mt * P[:, 2] + t3 * P[:, 3]
    return np.linalg.norm(p[:, 1:] - p[:, :-1], axis=2)


def partial_bezier_points(points, a: float, b: float) -> np.ndarray:
    # a constant expression is its number here, as it was when `==` folded it; a varying
    # bound takes the general path (its `==` is a condition)
    fa, fb = fold(a), fold(b)
    if not is_expr(fa) and fa == 1:
        arr = np.array(points)
        arr[:] = arr[-1]
        return arr
    if not is_expr(fb) and fb == 0:
        arr = np.array(points)
        arr[:] = arr[0]
        return arr
    points = np.asarray(points)
    if points.shape[0] != 4:
        raise NotImplementedError("partial Bezier points of a cubic only")
    ma, mb = 1 - a, 1 - b
    a2, b2, ma2, mb2 = a * a, b * b, ma * ma, mb * mb
    a3, b3, ma3, mb3 = a2 * a, b2 * b, ma2 * ma, mb2 * mb
    portion_matrix = np.array([
        [ma3, 3 * ma2 * a, 3 * ma * a2, a3],
        [ma2 * mb, 2 * ma * a * mb + ma2 * b, a2 * mb + 2 * ma * a * b, a2 * b],
        [ma * mb2, a * mb2 + 2 * ma * mb * b, 2 * a * mb * b + ma * b2, a * b2],
        [mb3, 3 * mb2 * b, 3 * mb * b2, b3],
    ])
    return _matmul(portion_matrix, points)


def _matmul(M: np.ndarray, P: np.ndarray) -> np.ndarray:
    """`M @ P` for a constant matrix and points: numpy's for numbers; for points with
    expressions (an expression path, C3 AD6) an object array with no node for a
    coefficient 0 or 1, so a row that is one input point stays that point's objects."""
    P = np.asarray(P)
    if P.dtype != object:
        return M @ P
    from .frame import add, mul

    out = np.empty((M.shape[0], P.shape[1]), dtype=object)
    for i in range(M.shape[0]):
        for d in range(P.shape[1]):
            v = 0.0
            for k in range(M.shape[1]):
                v = add(v, mul(M[i, k], P[k, d]))
            out[i, d] = v
    return out


_SUBDIVISION: dict[int, np.ndarray] = {}


def _cubic_subdivision_matrix(n: int) -> np.ndarray:
    m = _SUBDIVISION.get(n)
    if m is not None:
        return m
    m = np.empty((4 * n, 4))
    for i in range(n):
        i2 = i * i
        i3 = i2 * i
        ip1 = i + 1
        ip12 = ip1 * ip1
        ip13 = ip12 * ip1
        nmi = n - i
        nmi2 = nmi * nmi
        nmi3 = nmi2 * nmi
        nmim1 = nmi - 1
        nmim12 = nmim1 * nmim1
        nmim13 = nmim12 * nmim1
        m[4 * i:4 * (i + 1)] = np.array([
            [nmi3, 3 * nmi2 * i, 3 * nmi * i2, i3],
            [nmi2 * nmim1, 2 * nmi * nmim1 * i + nmi2 * ip1, nmim1 * i2 + 2 * nmi * i * ip1, i2 * ip1],
            [nmi * nmim12, nmim12 * i + 2 * nmi * nmim1 * ip1, 2 * nmim1 * i * ip1 + nmi * ip12, i * ip12],
            [nmim13, 3 * nmim12 * ip1, 3 * nmim1 * ip12, ip13],
        ])
    m /= n * n * n
    _SUBDIVISION[n] = m
    return m


def subdivide_bezier(points, n_divisions: int) -> np.ndarray:
    points = np.asarray(points)
    if n_divisions == 1:
        return points
    if points.shape[0] != 4:
        raise NotImplementedError("subdividing a cubic only")
    return _matmul(_cubic_subdivision_matrix(n_divisions), points)


def bezier_remap(bezier_tuples, new_number_of_curves: int) -> np.ndarray:
    bezier_tuples = np.asarray(bezier_tuples)
    current, nppc, dim = bezier_tuples.shape
    repeat_indices = (np.arange(new_number_of_curves, dtype="i") * current) // new_number_of_curves
    split_factors = np.zeros(current, dtype="i")
    np.add.at(split_factors, repeat_indices, 1)
    new_tuples = np.empty((new_number_of_curves, nppc, dim), dtype=bezier_tuples.dtype if bezier_tuples.dtype == object
                          else float)
    index = 0
    for curve, sf in zip(bezier_tuples, split_factors, strict=True):
        new_tuples[index:index + sf] = subdivide_bezier(curve, sf).reshape(sf, nppc, dim)
        index += sf
    return new_tuples


def is_closed(points, alias: frozenset = frozenset()) -> bool:
    start, end = points[0], points[-1]
    if np.asarray(points).dtype == object:  # expressions: one object or an alias (C3 AD6), numbers as below
        from palladion.expr import Expr

        for d in range(3):
            a, b = start[d], end[d]
            if isinstance(a, Expr) or isinstance(b, Expr):
                if a is not b and frozenset((a, b)) not in alias:
                    return False
            elif abs(b - a) > 1e-8 + 1e-5 * a:
                return False
        return True
    tolerance = 1e-8 + 1e-5 * start
    if abs(end[0] - start[0]) > tolerance[0]:
        return False
    if abs(end[1] - start[1]) > tolerance[1]:
        return False
    return bool(abs(end[2] - start[2]) <= tolerance[2])


def get_smooth_cubic_bezier_handle_points(anchors, alias: frozenset = frozenset()):
    anchors = np.asarray(anchors)
    n_anchors = anchors.shape[0]
    if n_anchors == 1:
        dim = anchors.shape[1]
        return np.zeros((0, dim)), np.zeros((0, dim))
    if n_anchors == 2:
        val = interpolate(anchors[0], anchors[1], np.array([[1 / 3], [2 / 3]]))
        return (val[0], val[1])
    if is_closed(anchors, alias):  # `alias`: values an expression path knows as one (C3 AD6)
        return _smooth_closed(anchors)
    return _smooth_open(anchors)


def _closed_memo(n: int):
    cp, up = [1 / 3], [1 / 3]
    for _ in range(1, n):
        cp.append(1 / (4 - cp[-1]))
        up.append(-cp[-1] * up[-1])
    return np.array(cp[:n]), np.array(up[:n])


def _swept(rows: np.ndarray, cp) -> None:
    """`rows[i] = cp[i] * (rows[i] - rows[i - 1])` from the second row on, in place, a row after the one it needs."""
    if rows.dtype == object:
        for i in range(1, len(cp)):
            rows[i] = cp[i] * (rows[i] - rows[i - 1])
        return
    cp = cp.tolist()
    for column in rows.T:  # by numbers of Python's own: the same operations without an array for each
        values = column.tolist()
        last = values[0]
        for i in range(1, len(cp)):
            values[i] = last = cp[i] * (values[i] - last)
        column[:] = values


def _swept_back(rows: np.ndarray, cp) -> None:
    """`rows[i] = rows[i] - cp[i] * rows[i + 1]` from the last row but one to the first, in place."""
    if rows.dtype == object:
        for i in range(len(cp) - 1, -1, -1):
            rows[i] = rows[i] - cp[i] * rows[i + 1]
        return
    cp = cp.tolist()
    for column in rows.T:
        values = column.tolist()
        last = values[len(cp)]
        for i in range(len(cp) - 1, -1, -1):
            values[i] = last = values[i] - cp[i] * last
        column[:] = values


def _smooth_closed(anchors):
    A = np.asarray(anchors)
    N = A.shape[0] - 1
    dim = A.shape[1]
    cp, up = _closed_memo(max(N - 1, 1))
    cp, up = cp[:N - 1], up[:N - 1]
    cp_last_division = 1 / (3 - cp[N - 2])
    up_last = cp_last_division * (1 - up[N - 2])
    q = np.empty((N, dim))
    filled = object if A.dtype == object else float  # expressions among the anchors (C3 AD6)
    q[:N - 1] = up[:, None]
    q[N - 1] = up_last
    _swept_back(q, cp)
    AUX = 4 * A[:N] + 2 * A[1:]
    Dp = AUX.astype(filled)
    Dp[0] = AUX[0] / 3
    _swept(Dp, cp)
    Dp[N - 1] = cp_last_division * (AUX[N - 1] - Dp[N - 2])
    Y = Dp
    _swept_back(Y, cp)
    H1 = Y - 1 / (1 + q[0] + q[N - 1]) * q * (Y[0] + Y[N - 1])
    H2 = np.empty((N, dim), dtype=filled)
    H2[0:N - 1] = 2 * A[1:N] - H1[1:N]
    H2[N - 1] = 2 * A[N] - H1[0]
    return H1, H2


def _open_memo(n: int):
    cp = [0.5]
    for _ in range(1, n):
        cp.append(1 / (4 - cp[-1]))
    return np.array(cp[:n])


def _smooth_open(anchors):
    A = np.asarray(anchors)
    N = A.shape[0] - 1
    dim = A.shape[1]
    cp = _open_memo(max(N - 1, 1))[:N - 1]
    filled = object if A.dtype == object else float  # expressions among the anchors (C3 AD6)
    Dp = np.empty((N, dim), dtype=filled)
    Dp[0] = 0.5 * A[0] + A[1]
    Dp[1:N - 1] = 4 * A[1:N - 1] + 2 * A[2:N]
    _swept(Dp, cp)
    Dp[N - 1] = (1 / (7 - 2 * cp[N - 2])) * (8 * A[N - 1] + A[N] - 2 * Dp[N - 2])
    H1 = Dp
    _swept_back(H1, cp)
    H2 = np.empty((N, dim), dtype=filled)
    H2[0:N - 1] = 2 * A[1:N] - H1[1:N]
    H2[N - 1] = 0.5 * (A[N] + H1[N - 1])
    return H1, H2


def proportions_along_bezier_curve_for_point(point, control_points, round_to: float = 1e-6) -> np.ndarray:
    if not all(np.shape(point) == np.shape(c_p) for c_p in control_points):
        raise ValueError(f"Point {point} and Control Points {control_points} have different shapes.")
    control_points = np.array(control_points)
    n = len(control_points) - 1
    roots = []
    for dim, coord in enumerate(point):
        control_coords = control_points[:, dim]
        terms = []
        for term_power in range(n, -1, -1):
            outercoeff = math.comb(n, term_power)
            term = []
            sign = 1
            for subterm_num in range(term_power, -1, -1):
                innercoeff = math.comb(term_power, subterm_num) * sign
                subterm = innercoeff * control_coords[subterm_num]
                if term_power == 0:
                    subterm -= coord
                term.append(subterm)
                sign *= -1
            terms.append(outercoeff * sum(np.array(term)))
        if all(term == 0 for term in terms):
            continue
        polynom_roots = np.polynomial.Polynomial(terms[::-1]).roots()
        if len(polynom_roots) > 0:
            polynom_roots = np.around(polynom_roots, int(np.log10(1 / round_to)))
        roots.append(polynom_roots)
    roots = [[root for root in rootlist if root.imag == 0] for rootlist in roots]
    roots = reduce(np.intersect1d, roots)
    return np.asarray([r.real for r in roots if 0 <= r.real <= 1])


# -- iterables ---------------------------------------------------------------------------

def remove_list_redundancies(lst: list) -> list:
    """`lst` with each item kept at its last occurrence (Manim's order)."""
    if len(lst) < 2:
        return list(lst)
    return [*{id(x): x for x in reversed(lst)}.values()][::-1]


def list_update(l1: list, l2: list) -> list:
    """`l1` without what `l2` holds, then `l2`."""
    ids = {id(e) for e in l2}
    return [e for e in l1 if id(e) not in ids] + list(l2)


def make_even(iterable_1, iterable_2):
    list_1, list_2 = list(iterable_1), list(iterable_2)
    length = max(len(list_1), len(list_2))
    return ([list_1[(n * len(list_1)) // length] for n in range(length)],
            [list_2[(n * len(list_2)) // length] for n in range(length)])


# -- colour ------------------------------------------------------------------------------

def color_gradient(reference_colors, length_of_output: int) -> list[np.ndarray]:
    """RGB triples (encoded sRGB, as Manim's) spread over `reference_colors`."""
    if length_of_output == 0:
        return []
    rgbs = [np.array(c, dtype=float) for c in reference_colors]
    num_colors = len(rgbs)
    if num_colors == 0:
        raise ValueError("Expected 1 or more reference colors. Got 0 colors.")
    if num_colors == 1:
        return rgbs * length_of_output
    alphas = np.linspace(0, (num_colors - 1), length_of_output)
    floors = alphas.astype("int")
    alphas_mod1 = alphas % 1
    alphas_mod1[-1] = 1
    floors[-1] = num_colors - 2
    return [(rgbs[i] * (1 - alpha)) + (rgbs[i + 1] * alpha) for i, alpha in zip(floors, alphas_mod1, strict=True)]


def interpolate_color(c1, c2, alpha: float) -> np.ndarray:
    return np.array(c1, dtype=float) * (1 - alpha) + np.array(c2, dtype=float) * alpha
