"""Manim's vector helpers, `from palladion import *` (V3-helpers): numbers give Manim CE
0.20.1's numbers, and expressions give expressions (the coverage ledger's `vectors` row).

Expected numbers are the pinned release's output for the same calls, recorded here.
An expression is checked by evaluating it with its leaves bound, against the numbers the
same call gives on those numbers."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion
from palladion import expr as X
from palladion.expr import Expr
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject.tracker import ComplexValue
from palladion.mobject.values import Vector, point

H = palladion  # the helpers are reached as authors reach them


class _At(X._Eval):
    """An expression's value with time bound to `t`."""

    def __init__(self, t: float):
        super().__init__()
        self.t = t

    def value(self, e, frame):
        if e.op == Op.Time:
            return np.float64(self.t)
        return super().value(e, frame)


def at(v, t: float):
    """`v` (a number, an expression, or an array or list of them) evaluated at time `t`."""
    if isinstance(v, Expr):
        return float(_At(t).value(v, None))
    if isinstance(v, (list, tuple)):
        return [at(x, t) for x in v]
    if not isinstance(v, np.ndarray):
        return float(v)
    a = np.asarray(v, dtype=object)
    return np.array([at(c, t) for c in a.reshape(-1)], dtype=float).reshape(a.shape)


def has_expr(v) -> bool:
    return any(isinstance(c, Expr) for c in np.asarray(v, dtype=object).reshape(-1))


T = X.time()
EXACT = dict(rtol=0, atol=0)


# -- numbers: Manim 0.20.1's results ------------------------------------------------------

def test_normalize() -> None:
    np.testing.assert_array_equal(H.normalize(np.array([3.0, 4.0, 12.0])),
                                  [0.23076923076923078, 0.3076923076923077, 0.9230769230769231])
    np.testing.assert_array_equal(H.normalize(np.zeros(3)), [0.0, 0.0, 0.0])


def test_rotate_vector() -> None:
    np.testing.assert_allclose(H.rotate_vector(np.array([1.0, 2.0, 3.0]), 0.7),
                               [-0.5235931871908936, 2.173902061806668, 3.0], rtol=0, atol=1e-15)
    np.testing.assert_allclose(H.rotate_vector(np.array([1.0, 2.0, 3.0]), 1.3, np.array([1.0, -2.0, 0.5])),
                               [-2.885506101118871, -0.09775841652882278, 2.3799785361224486], rtol=0, atol=1e-15)
    np.testing.assert_allclose(H.rotate_vector(np.array([1.0, 2.0]), math.pi / 3),
                               [-1.232050807568877, 1.866025403784439, 0.0], rtol=0, atol=1e-15)
    with pytest.raises(ValueError):
        H.rotate_vector(np.zeros(4), 1.0)


def test_angles() -> None:
    assert H.angle_of_vector(np.array([-1.0, 1.0, 0.0])) == 2.356194490192345
    np.testing.assert_array_equal(H.angle_of_vector(np.array([[1.0, 0.0, -1.0], [1.0, 1.0, -1.0]])),
                                  [0.7853981633974483, 1.5707963267948966, -2.356194490192345])
    assert H.angle_between_vectors(np.array([1.0, 0.0, 0.0]), np.array([1.0, 1.0, 1.0])) == 0.9553166181245093


def test_rotation_matrices() -> None:
    np.testing.assert_allclose(H.rotation_matrix(0.5, np.array([1.0, 2.0, 2.0])),
                               [[0.8911844994581092, -0.2924131506006626, 0.34682090087160805],
                                [0.34682090087160805, 0.9319903121613183, -0.1054007625971222],
                                [-0.2924131506006626, 0.21421626313901312, 0.9319903121613183]], rtol=0, atol=1e-15)
    h = H.rotation_matrix(0.5, palladion.OUT, homogeneous=True)
    assert h.shape == (4, 4)
    np.testing.assert_allclose(h, [[0.8775825618903726, -0.479425538604203, 0, 0],
                                   [0.479425538604203, 0.8775825618903726, 0, 0],
                                   [0, 0, 0.9999999999999999, 0], [0, 0, 0, 1]], rtol=0, atol=1e-15)
    np.testing.assert_allclose(H.rotation_matrix(1e-4, np.array([0.0, 1.0, 1.0])),
                               [[9.9999999500000003e-01, -7.0710678000803618e-05, 7.0710678000803618e-05],
                                [7.0710678000803618e-05, 9.9999999750000002e-01, 2.4999999979166663e-09],
                                [-7.0710678000803618e-05, 2.4999999979166663e-09, 9.9999999750000002e-01]],
                               rtol=0, atol=1e-15)
    np.testing.assert_array_equal(H.rotation_about_z(0.3), [[0.955336489125606, -0.29552020666133955, 0.0],
                                                            [0.29552020666133955, 0.955336489125606, 0.0],
                                                            [0.0, 0.0, 1.0]])
    np.testing.assert_allclose(H.z_to_vector(np.array([1.0, 2.0, 3.0])),
                               [[0.9636241116594317, 0.0, 0.2672612419124244],
                                [-0.14824986333222026, 0.8320502943378437, 0.5345224838248488],
                                [-0.22237479499833038, -0.5547001962252291, 0.8017837257372732]], rtol=0, atol=1e-15)
    np.testing.assert_array_equal(H.z_to_vector(np.array([2.0, 0.0, 0.0])), [[0, 0, 1], [0, 1, 0], [-1, 0, 0]])


def test_points() -> None:
    np.testing.assert_array_equal(
        H.center_of_mass([np.array([0.0, 0.0, 0.0]), np.array([1.0, 2.0, 3.0]), np.array([0.1, 0.2, 0.3])]),
        [0.3666666666666667, 0.7333333333333334, 1.0999999999999999])
    np.testing.assert_array_equal(H.midpoint(np.array([0.1, 0.2, 0.3]), np.array([1.0, 2.0, 3.0])), [0.55, 1.1, 1.65])
    np.testing.assert_array_equal(
        H.line_intersection([np.array([0.0, 0.0, 0.0]), np.array([1.0, 1.0, 0.0])],
                            [np.array([0.0, 1.0, 0.0]), np.array([1.0, 0.0, 0.0])]), [0.5, 0.5, 0.0])
    with pytest.raises(ValueError, match="parallel"):
        H.line_intersection([np.zeros(3), np.array([1.0, 0, 0])], [np.array([0, 1.0, 0]), np.array([1.0, 1, 0])])
    with pytest.raises(ValueError, match="xy-plane"):
        H.line_intersection([np.zeros(3), np.array([1.0, 0, 1])], [np.array([0, 1.0, 0]), np.array([1.0, 1, 0])])
    a, b = H.perpendicular_bisector([np.array([0.0, 0.0, 0.0]), np.array([2.0, 1.0, 0.0])])
    np.testing.assert_array_equal(a, [0.0, 2.5, 0.0])
    np.testing.assert_array_equal(b, [2.0, -1.5, 0.0])
    assert H.shoelace(np.array([[0.0, 0.0], [1.0, 0.0], [1.0, 1.0], [0.0, 1.0]])) == -1.0
    np.testing.assert_array_equal(H.complex_to_R3(1.5 - 2j), [1.5, -2.0, 0.0])
    assert H.R3_to_complex(np.array([1.5, -2.0, 7.0])) == 1.5 - 2j


def test_scalars_and_curves() -> None:
    np.testing.assert_array_equal(H.interpolate(np.array([0.0, 1.0, 2.0]), np.array([1.0, 3.0, -2.0]), 0.3),
                                  [0.3, 1.5999999999999999, 0.7999999999999999])
    assert (H.clip(5, 0, 3), H.clip(-1, 0, 3), H.clip(2, 0, 3), H.clip(2, 3, 0)) == (3, 0, 2, 3)
    assert H.sigmoid(0.7) == 0.6681877721681662
    cubic = np.array([[0.0, 0, 0], [1, 2, 0], [3, 2, 0], [4, 0, 0]])
    np.testing.assert_array_equal(H.bezier(cubic)(0.3), [1.1159999999999999, 1.2599999999999998, 0.0])
    np.testing.assert_array_equal(H.bezier(np.array([[0.0, 0, 0], [1, 2, 0], [3, 2, 0], [4, 0, 0], [5, 5, 0]]))(0.3),
                                  [1.5482999999999998, 1.3929, 0.0])
    np.testing.assert_allclose(H.partial_bezier_points(cubic, 0.2, 0.7),
                               [[0.7040000000000002, 0.9600000000000003, 0], [1.3640000000000003, 1.56, 0],
                                [2.174, 1.6600000000000001, 0], [2.8839999999999995, 1.26, 0]], rtol=0, atol=1e-15)
    np.testing.assert_allclose(H.partial_bezier_points(cubic[:3], 0.2, 0.7),
                               [[0.44000000000000006, 0.7200000000000002, 0], [1.04, 1.52, 0],
                                [1.89, 1.8199999999999998, 0]], rtol=0, atol=1e-15)
    np.testing.assert_array_equal(H.partial_bezier_points(cubic[:2], 0.2, 0.7), [[0.2, 0.4, 0], [0.7, 1.4, 0]])


# -- expressions: the same helpers give expressions ----------------------------------------

def check(fn, args_at, t: float = 0.8, **tol):
    """`fn(*args_at(T))` holds expressions, and evaluated at `t` equals `fn(*args_at(t))`."""
    got = fn(*args_at(T))
    assert has_expr(got) if not isinstance(got, (list, ComplexValue)) else True
    want = fn(*args_at(t))
    if isinstance(got, ComplexValue):
        assert complex(at(got.real, t), at(got.imag, t)) == pytest.approx(want, abs=1e-12)
        return got
    np.testing.assert_allclose(at(got, t), want, rtol=0, atol=tol.get("atol", 1e-12))
    return got


def test_vector_helpers_take_expressions() -> None:
    check(H.normalize, lambda s: (point([s, 2.0, -1.0]),))
    check(lambda v: H.normalize(v), lambda s: (point([s - 0.8, 0.0, 0.0]),))  # zero at t: falls back
    check(H.rotate_vector, lambda s: (np.array([1.0, 2.0, 3.0]), s))
    check(H.rotate_vector, lambda s: (point([s, 2.0, 3.0]), 1.3, np.array([1.0, -2.0, 0.5])))
    check(H.rotate_vector, lambda s: (point([s, 2.0]), 0.4))
    check(H.angle_of_vector, lambda s: (point([-1.0, s, 0.0]),))
    check(H.angle_between_vectors, lambda s: (point([s, 0.0, 0.0]), np.array([1.0, 1.0, 1.0])))
    check(H.rotation_matrix, lambda s: (s, np.array([1.0, 2.0, 2.0])))
    check(H.rotation_matrix, lambda s: (s * 1e-4, np.array([0.0, 1.0, 1.0])))  # SciPy's small-angle series
    check(lambda a: H.rotation_matrix(a, palladion.OUT, homogeneous=True), lambda s: (s,))
    check(H.rotation_about_z, lambda s: (s,))
    check(H.center_of_mass, lambda s: ([point([s, 0.0, 0.0]), np.array([1.0, 2.0, 3.0])],))
    check(H.midpoint, lambda s: (point([s, 0.2, 0.3]), np.array([1.0, 2.0, 3.0])))
    check(H.line_intersection, lambda s: ([point([0.0, s, 0.0]), np.array([1.0, 1.0, 0.0])],
                                          [np.array([0.0, 1.0, 0.0]), np.array([1.0, 0.0, 0.0])]))
    check(H.shoelace, lambda s: (np.array([[0.0, 0.0], [1.0, 0.0], [1.0, s], [0.0, 1.0]], dtype=object),))
    check(H.complex_to_R3, lambda s: (ComplexValue(s, -2.0) if isinstance(s, Expr) else complex(s, -2.0),))
    check(H.R3_to_complex, lambda s: (point([1.5, s, 7.0]),))
    check(H.interpolate, lambda s: (np.array([0.0, 1.0, 2.0]), np.array([1.0, 3.0, -2.0]), s))
    check(H.interpolate, lambda s: (1.0, 4.0, s))
    check(H.sigmoid, lambda s: (s,))
    cubic = np.array([[0.0, 0, 0], [1, 2, 0], [3, 2, 0], [4, 0, 0]])
    check(lambda t: H.bezier(cubic)(t), lambda s: (s,))
    check(lambda t: H.bezier(cubic[:3])(t), lambda s: (s,))
    check(lambda t: H.bezier(np.vstack([cubic, [[5.0, 5, 0]]]))(t), lambda s: (s,))
    check(H.partial_bezier_points, lambda s: (cubic, 0.2, s))
    for got in H.perpendicular_bisector([point([0.0, T, 0.0]), np.array([2.0, 1.0, 0.0])]):
        assert has_expr(got)
    want = H.perpendicular_bisector([np.array([0.0, 0.8, 0.0]), np.array([2.0, 1.0, 0.0])])
    np.testing.assert_allclose([at(g, 0.8) for g in H.perpendicular_bisector(
        [point([0.0, T, 0.0]), np.array([2.0, 1.0, 0.0])])], want, rtol=0, atol=1e-12)


@pytest.mark.parametrize("t", [-1.0, 0.5, 4.0])
def test_clip_of_an_expression_is_manims_choice(t: float) -> None:
    for lo, hi in ((0.0, 3.0), (3.0, 0.0)):  # Manim's branches, also when the bounds are crossed
        assert at(H.clip(T, lo, hi), t) == H.clip(t, lo, hi)
    assert at(H.clip(2.0, T, 3.0), t) == H.clip(2.0, t, 3.0)


def test_a_tracker_value_reaches_the_helpers() -> None:
    a = palladion.ValueTracker(0.5).get_value()
    v = H.rotate_vector(palladion.RIGHT, a)
    assert isinstance(v, Vector) and has_expr(v)
    assert isinstance(H.angle_of_vector(v), Expr)


def test_a_helper_that_cannot_take_an_expression_names_what_to_write() -> None:
    with pytest.raises(TypeError, match="rotation_matrix"):
        H.z_to_vector(point([T, 0.0, 1.0]))


# -- the HIGH review's cases ----------------------------------------------------------------

def test_interpolate_between_expressions_and_numbers() -> None:
    assert at(H.interpolate(T, 1.0, T), 0.25) == H.interpolate(0.25, 1.0, 0.25)
    assert at(H.interpolate(0.0, T, T), 0.5) == H.interpolate(0.0, 0.5, 0.5)
    np.testing.assert_array_equal(at(H.interpolate(np.array([0.0, 1.0]), 2.0, T), 0.5), [1.0, 1.5])
    np.testing.assert_array_equal(at(H.interpolate(T, np.array([1.0, 2.0]), 0.5), 3.0), [2.0, 2.5])


def test_partial_bezier_points_of_expression_bounds_takes_no_python_branch() -> None:
    cubic = np.array([[0.0, 0, 0], [1, 2, 0], [3, 2, 0], [4, 0, 0]])
    got = H.partial_bezier_points(cubic, T, 1.0)
    np.testing.assert_allclose(at(got, 0.2), H.partial_bezier_points(cubic, 0.2, 1.0), rtol=0, atol=1e-12)
    np.testing.assert_allclose(at(got, 1.0), [[4.0, 0, 0]] * 4, rtol=0, atol=1e-12)
    # a constant expression is its number, endpoint shortcut included
    np.testing.assert_array_equal(H.partial_bezier_points(cubic, X.const(1.0), 1.0), [[4.0, 0, 0]] * 4)


def test_higher_degree_bezier_over_a_column_of_times() -> None:
    quartic = np.array([[0.0, 0, 0], [1, 2, 0], [3, 2, 0], [4, 0, 0], [5, 5, 0]])
    np.testing.assert_array_equal(H.bezier(quartic)(np.array([[0.3], [0.6]])),
                                  [[1.5482999999999998, 1.3929, 0.0], [3.2208, 1.6464, 0.0]])
    times = np.array([[T], [0.6]], dtype=object)
    np.testing.assert_allclose(at(H.bezier(quartic)(times), 0.3), [[1.5482999999999998, 1.3929, 0.0],
                                                                    [3.2208, 1.6464, 0.0]], rtol=0, atol=1e-12)
    moving = quartic.astype(object)
    moving[4, 1] = T
    np.testing.assert_allclose(at(H.bezier(moving)(np.array([[0.3], [0.6]])), 5.0),
                               [[1.5482999999999998, 1.3929, 0.0], [3.2208, 1.6464, 0.0]], rtol=0, atol=1e-12)


def test_helpers_keep_the_numeric_shapes() -> None:
    assert isinstance(H.midpoint(T, 3.0), Expr) and at(H.midpoint(T, 3.0), 1.0) == H.midpoint(1.0, 3.0) == 2.0
    assert at(H.center_of_mass([T, 2.0, 4.0]), 1.0) == pytest.approx(2.3333333333333335, abs=1e-15)
    square = np.array([[T, 4.0], [0.0, 12.0]], dtype=object)
    got = H.normalize(square)
    assert np.shape(got) == (2, 2)
    np.testing.assert_allclose(at(got, 3.0), [[0.23076923076923078, 0.3076923076923077], [0.0, 0.9230769230769231]],
                               rtol=0, atol=1e-15)


def test_line_intersection_of_an_expression_z() -> None:
    line2 = [np.array([0.0, 1.0, 0.0]), np.array([1.0, 0.0, 0.0])]
    got = H.line_intersection([point([0.0, T, X.const(0.0)]), np.array([1.0, 1.0, 0.0])], line2)
    assert has_expr(got)
    with pytest.raises(ValueError, match="xy-plane"):
        H.line_intersection([point([0.0, T, X.const(1.0)]), np.array([1.0, 1.0, 0.0])], line2)
    with pytest.raises(TypeError, match="z"):
        H.line_intersection([point([0.0, 0.0, T]), np.array([1.0, 1.0, 0.0])], line2)


def test_R3_to_complex_takes_manims_keyword() -> None:
    assert H.R3_to_complex(point=np.array([1.5, -2.0, 7.0])) == 1.5 - 2j


def test_partial_bezier_points_of_scalar_control_values() -> None:
    got = H.partial_bezier_points(np.arange(4.0), T, 1.0)
    assert np.shape(got) == (4,) and all(isinstance(g, Expr) or isinstance(g, float) for g in got)
    np.testing.assert_allclose(at(got, 0.2), H.partial_bezier_points(np.arange(4.0), 0.2, 1.0), rtol=0, atol=1e-12)
    quad = H.partial_bezier_points(np.arange(3.0), T, 1.0)
    np.testing.assert_allclose(at(quad, 0.2), H.partial_bezier_points(np.arange(3.0), 0.2, 1.0), rtol=0, atol=1e-12)
