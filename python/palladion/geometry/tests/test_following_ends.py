"""Shapes between points built with a changing multiple of a direction: `start + v.value * UP` is a point of the
plane of the screen as `(x, y, 0)` is, though its z holds a 0 times the value."""

import numpy as np
import pytest

import palladion as P
from palladion.mobject.values import settled
from palladion.plot.regions import at_base

A = P.LEFT
O = np.array([2.5, -.25, 0])  # noqa: E741
ENDS = {"up": lambda x: O + x * P.UP, "right": lambda x: O + P.UP + x * P.RIGHT,
        "slope": lambda x: O + x * (2 * P.RIGHT + P.UP), "both": lambda x: O + x * P.RIGHT - P.UP * x / 2}
SHAPES = {
    "Arrow": lambda q: P.Arrow(A, q), "its start": lambda q: P.Arrow(q, A), "DoubleArrow": lambda q: P.DoubleArrow(A, q),
    "Vector": lambda q: P.Vector(q), "Line.add_tip": lambda q: P.Line(A, q).add_tip(),
    "Line(path_arc=)": lambda q: P.Line(A, q, path_arc=1), "CurvedArrow": lambda q: P.CurvedArrow(A, q),
    "CurvedArrow(angle=)": lambda q: P.CurvedArrow(A, q, angle=-1),
    "CurvedDoubleArrow": lambda q: P.CurvedDoubleArrow(A, q),
    "ArcBetweenPoints": lambda q: P.ArcBetweenPoints(A, q, angle=1),
    "Angle": lambda q: P.Angle(P.Line(A, q), P.Line(A, 3 * P.UP)),
    "RightAngle": lambda q: P.RightAngle(P.Line(A, q), P.Line(A, 3 * P.UP)),
    "get_vector": lambda q: P.NumberPlane().get_vector(q),
    "put_start_and_end_on": lambda q: P.VMobject(expression_points=True).set_points_as_corners(
        [P.LEFT, P.UP, P.RIGHT]).put_start_and_end_on(A, q),
}


def _points(m) -> np.ndarray:
    return np.concatenate([np.asarray(at_base(p.points, "x"), dtype=float) for p in m.family_members_with_points()])


@pytest.mark.parametrize("end", ENDS)
@pytest.mark.parametrize("shape", SHAPES)
def test_a_shape_ends_on_a_changing_multiple_of_a_direction(shape, end) -> None:
    v = P.ValueTracker(1.3)
    q = ENDS[end](v.value)
    got, want = SHAPES[shape](q), SHAPES[shape](ENDS[end](1.3))
    assert np.allclose(_points(got), _points(want), atol=1e-9)
    s = P.Scene()
    s.play(P.Create(got) if not isinstance(got, P.Arrow) else P.GrowArrow(got), v.animate.set_value(2))
    s.to_wire()


def test_a_curve_of_such_points_is_one_of_the_plane() -> None:
    v = P.ValueTracker(1.0)
    s = P.Scene()
    s.add(P.ParametricFunction(lambda t: A + t * v.value * P.UP, t_range=[0, 1]))
    s.to_wire()


def test_a_point_off_the_plane_is_still_refused() -> None:
    v = P.ValueTracker(1.0)
    with pytest.raises((TypeError, ValueError, NotImplementedError)):
        P.CurvedArrow(A, 2 * P.RIGHT + v.value * P.OUT)


def test_settled_takes_only_what_no_value_changes() -> None:
    v = P.ValueTracker(1.0).value
    assert settled(0 * v) == 0 and settled(3 - 0 * v) == 3 and settled((0 * v) / v) == 0
    assert settled(v) is v
    live = v + 0 * v
    assert settled(live) is not None and not isinstance(settled(live), float)
