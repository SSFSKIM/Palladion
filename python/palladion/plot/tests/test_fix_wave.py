"""The coordinate systems' edges found in M1's review (C3 V7): AD12's keyword form of
`c2p`, labels given as values, the label pushed onto the screen as an expression,
lines and axes moved by expressions, batches, two-component points, keyed generated
labels, a linear tick build, and a logarithmic axis whose `p2c` inverts `c2p`."""

from __future__ import annotations

import math
import time

import numpy as np
import pytest

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import RecordedBoxes, Vector, point, using_measure_provider
from palladion.plot import Axes, LogBase, NumberLine
from palladion.theme.constants import RIGHT, UP
from palladion.timeline import Scene

S = Scene()
R = S.core.runtime_input("slider", 0.0, min=-5, max=5)
BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))

_OPS = {Op.Add: lambda a, b: a + b, Op.Sub: lambda a, b: a - b, Op.Mul: lambda a, b: a * b,
        Op.Div: lambda a, b: a / b, Op.Neg: lambda a: -a, Op.Log: math.log, Op.Pow: lambda a, b: a**b,
        Op.Min: min, Op.Max: max}


def ev(e, value: float):
    """`e` with every leaf that varies (an input, a read, time) at `value`."""
    if not isinstance(e, X.Expr):
        return float(e)
    if e.op == Op.Const:
        return e.value
    if e.op in (Op.RuntimeInput, Op.Read, Op.Time):
        return value
    return _OPS[e.op](*(ev(a, value) for a in e.args))


def at(p, value: float) -> np.ndarray:
    return np.vectorize(lambda c: ev(c, value), otypes=[float])(np.asarray(p, dtype=object))


def small_axes(**kw) -> Axes:
    return Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4, **kw)


# 1 -------------------------------------------------------------------------------------
def test_c2p_keeps_ad12s_keyword_form() -> None:
    a = small_axes()
    np.testing.assert_array_equal(a.c2p(x=1, y=2), a.c2p(1, 2))
    np.testing.assert_array_equal(a.c2p(1, y=2), a.c2p(1, 2))
    np.testing.assert_array_equal(a.coords_to_point(x=1, y=2), a.c2p(1, 2))


# 2 -------------------------------------------------------------------------------------
def test_a_varying_value_given_as_a_label_raises_its_diagnostic() -> None:
    a = small_axes()
    with using_measure_provider(BOXES):
        with pytest.raises(DiagnosticError) as e:
            a.get_y_axis_label(X.time())
        assert e.value.code == "TIME_VARYING_READ"
        with pytest.raises(DiagnosticError) as e:
            a.x_axis.add_labels({1: R})
        assert e.value.code == "RUNTIME_INPUT_READ"
        label = a.get_x_axis_label(X.const(2.5))  # a constant is its number
    assert label.node.source == "2.5"


# 3 -------------------------------------------------------------------------------------
def test_an_axis_label_on_moving_axes_follows_them_and_stops_at_the_margin() -> None:
    a = small_axes()
    still = small_axes()
    a.shift(point([R, 0.0, 0.0]))
    with using_measure_provider(BOXES):
        label = a.get_x_axis_label("x")
        for v in (-1.0, 0.0, 0.5, 4.0, 9.0):
            ref = small_axes().shift((v, 0.0, 0.0)).get_x_axis_label("x")
            np.testing.assert_allclose(at(label.get_center(), v), ref.get_center(), rtol=0, atol=1e-12)
        fixed = still.get_x_axis_label("x")  # constants take Manim's branch, as the goldens pin
    assert fixed.get_center().dtype == float
    c = label.get_center()
    # Short of the margin it follows the axes; past it, it holds there.
    assert ev(c[0], 1.0) - ev(c[0], 0.0) == pytest.approx(1.0, abs=1e-12)
    assert ev(c[0], 9.0) == ev(c[0], 12.0)


# 5 -------------------------------------------------------------------------------------
def test_a_line_moved_by_an_expression_keeps_its_angle_and_length() -> None:
    line = NumberLine(x_range=[-3, 3, 1], include_tip=True)
    ref = NumberLine(x_range=[-3, 3, 1], include_tip=True)
    line.shift(point([R, 0.5, 0.0]))
    assert line.get_angle() == ref.get_angle() and line.get_unit_size() == ref.get_unit_size()
    tick = line.get_tick(1)
    np.testing.assert_allclose(at(tick.get_center(), 2.0), ref.get_tick(1).get_center() + (2.0, 0.5, 0.0),
                               rtol=0, atol=1e-12)


# 6 -------------------------------------------------------------------------------------
def test_batches_with_expressions_keep_manims_shapes() -> None:
    a, ref = small_axes(), small_axes()
    t = X.time()
    pts = a.c2p([0, t], [1, 2])
    assert pts.shape == (3, 2)  # by axis, as Manim returns lists of coordinates
    np.testing.assert_allclose(at(pts, 3.0), ref.c2p([0.0, 3.0], [1.0, 2.0]), rtol=0, atol=1e-12)
    rows = a.c2p([[0, 1, 0], [t, 2, 0]])
    assert rows.shape == (2, 3)
    np.testing.assert_allclose(at(rows, 3.0), ref.c2p([[0, 1, 0], [3.0, 2, 0]]), rtol=0, atol=1e-12)
    a.shift(point([R, 0.0, 0.0]))
    moved = a.c2p([0, 1, 2], [2, 1, 0])
    assert moved.shape == (3, 3)
    np.testing.assert_allclose(at(moved, 1.5), ref.c2p([0, 1, 2], [2, 1, 0]) + [[1.5], [0], [0]], rtol=0,
                               atol=1e-12)
    coords = a.p2c([[1.0, 0.0, 0.0], [t, 1.0, 0.0]])
    assert coords.shape == (2, 2)
    np.testing.assert_allclose(at(coords, 1.5), ref.p2c([[-0.5, 0.0, 0.0], [0.0, 1.0, 0.0]]), rtol=0, atol=1e-12)


# 7 -------------------------------------------------------------------------------------
def test_p2c_takes_a_two_component_point() -> None:
    a = small_axes()
    np.testing.assert_array_equal(a.p2c((1, 2)), a.p2c((1, 2, 0)))
    xy = a.p2c((X.time(), 2))
    np.testing.assert_allclose(at(xy, 1.0), a.p2c((1.0, 2.0, 0.0)), rtol=0, atol=1e-12)


# 8 and 9 -------------------------------------------------------------------------------
def test_coordinates_on_moving_axes_are_a_vector() -> None:
    a = small_axes()
    a.shift(point([R, 0.0, 0.0]))
    xy = a.p2c([1, 1, 0])
    assert isinstance(xy, Vector)
    np.sin(xy)  # numpy's ufuncs work on it, as on any value of the SDK


def test_an_axis_whose_tip_alone_moved_converts_symbolically() -> None:
    a, ref = small_axes(), small_axes()
    a.y_axis.tip.shift(point([R, 0.0, 0.0]))
    np.testing.assert_allclose(at(a.c2p(1, 1), 0.0), ref.c2p(1, 1), rtol=0, atol=1e-12)


# 10 ------------------------------------------------------------------------------------
def test_add_numbers_takes_a_direction_and_a_buff() -> None:
    with using_measure_provider(BOXES):
        line = NumberLine(x_range=[-3, 3, 1])
        line.add_numbers([1.0], direction=UP, buff=0.5)
        ref = NumberLine(x_range=[-3, 3, 1]).get_number_mobject(1.0, direction=UP, buff=0.5)
        np.testing.assert_array_equal(line.numbers[0].get_center(), ref.get_center())
        a = small_axes()
        a.add_coordinates(None, None, direction=RIGHT)
    assert len(a.coordinate_labels) == 2


# 12 ------------------------------------------------------------------------------------
def _member_keys(mob) -> list:
    """The keys of every member the system holds (its handles, walked: an owner's
    `family_nodes` gives only its own node)."""
    return [m.node.key for m in mob.get_family()[1:] if m.node is not None]


def test_generated_logarithmic_labels_are_keyed() -> None:
    with using_measure_provider(BOXES):
        a = Axes(x_range=(0, 4, 1), y_range=(0, 3, 1), y_axis_config={"scaling": LogBase()}, key="a")
        a.add_coordinates()
    keys = _member_keys(a)
    assert all(k is not None for k in keys), keys
    assert len(set(keys)) == len(keys) and "y_axis.label0" in keys


# 13 ------------------------------------------------------------------------------------
def _build_time(n: int) -> float:
    """This process's CPU time for one build, the best of five: a clock that other
    processes do not move, and a minimum that a cold cache or a slowed core does not
    raise, so a loaded host cannot make a linear build look quadratic (which is 64x)."""
    best = math.inf
    for _ in range(5):
        start = time.process_time()
        Axes(x_range=(0, n, 1))
        best = min(best, time.process_time() - start)
    return best


def test_the_tick_build_is_linear() -> None:
    small, large = _build_time(250), _build_time(2000)
    assert large / small < 16, f"8x the ticks took {large / small:.1f}x the time ({small:.2f} s, {large:.2f} s)"


# B: logarithmic p2c ----------------------------------------------------------------------
def test_p2c_on_a_logarithmic_axis_inverts_c2p() -> None:
    a = Axes(x_range=(0, 10, 1), y_range=(-2, 6, 1), y_axis_config={"scaling": LogBase()})
    # The pinned Manim gives (5, 500000.5) here: it interpolates linearly between 10^-2 and 10^6.
    np.testing.assert_allclose(a.p2c(a.c2p(5, 100)), (5, 100), rtol=1e-12)
    line = NumberLine(x_range=[0, 3, 1], scaling=LogBase())
    assert line.p2n(line.n2p(250.0)) == pytest.approx(250.0, rel=1e-12)
    assert ev(line.p2n(line.n2p(R)), 40.0) == pytest.approx(40.0, rel=1e-12)


def test_the_origin_of_a_logarithmic_axis_says_why_it_has_none() -> None:
    a = Axes(x_range=(0, 10, 1), y_range=(-2, 6, 1), y_axis_config={"scaling": LogBase()})
    with pytest.raises(ValueError, match="0 has no place on a logarithmic axis"):
        a.get_origin()


# Fix wave 2 ------------------------------------------------------------------------------
def test_c2p_binds_its_keywords_as_parameters() -> None:
    a = small_axes()
    np.testing.assert_array_equal(a.c2p(y=2, x=1), a.c2p(1, 2))
    with pytest.raises(TypeError, match="multiple values for argument 'x'"):
        a.c2p(1, x=2, y=3)
    with pytest.raises(TypeError, match="missing coordinate 'x'"):
        a.c2p(y=3)


def test_custom_labels_given_as_an_iterator_are_all_added() -> None:
    class Halves(LogBase):
        def get_custom_labels(self, val_range, **kw):
            from palladion.plot.numbers import decimal_number

            return (decimal_number(v / 2) for v in val_range)

    with using_measure_provider(BOXES):
        a = Axes(x_range=(0, 3, 1), y_range=(0, 2, 1), y_axis_config={"scaling": Halves()}, key="a")
        a.add_coordinates()
    assert len(a.y_axis.labels) == len(a.y_axis.get_tick_range())


def test_p2c_takes_a_batch_of_two_component_points() -> None:
    a = small_axes()
    np.testing.assert_array_equal(a.p2c([[1, 2], [3, 4]]), a.p2c([[1, 2, 0], [3, 4, 0]]))


def test_a_number_line_converts_batches_holding_an_expression() -> None:
    line = NumberLine(x_range=[-3, 3, 1])
    t = X.time()
    pts = line.n2p([1, t])
    assert pts.shape == (2, 3)
    np.testing.assert_allclose(at(pts, 2.0), line.n2p([1.0, 2.0]), rtol=0, atol=1e-12)
    nums = line.p2n([[1, 2, 3], [t, 1, 0]])
    assert nums.shape == (2,)
    np.testing.assert_allclose(at(nums, 0.5), line.p2n([[1, 2, 3], [0.5, 1, 0]]), rtol=0, atol=1e-12)


def test_every_element_of_a_reactive_batch_is_an_expression() -> None:
    a = small_axes()
    pts = a.c2p([1, X.time()], [2, 3])
    assert all(isinstance(e, X.Expr) for e in pts.flat)
    np.sin(pts)  # elementwise, as on a reactive point
    assert float(pts[2, 0]) == 0.0  # a constant element still reads as its number


def test_get_labels_shows_the_default_numbers() -> None:
    # The pinned Manim raises AttributeError here: it calls default_numbers_to_display and defines it nowhere.
    with using_measure_provider(BOXES):
        line = NumberLine(x_range=[-2, 2, 1], numbers_to_exclude=[0])
        labels = line.get_labels()
    assert [m.node.source for m in labels] == ["-2", "-1", "1", "2"]


# A negative number's minus sign is measured without the number's members --------------------
class InkBoxesOnly:
    """A provider that answers ink boxes and nothing else, recording what it was asked."""

    def __init__(self):
        self.asked = []

    def ink_box(self, request):
        self.asked.append(request.source)
        w = 0.25 * len(request.source)
        return (-w, -0.35, w, 0.35)


def test_a_negative_number_is_placed_from_ink_boxes_alone() -> None:
    p = InkBoxesOnly()
    with using_measure_provider(p):
        line = NumberLine(x_range=[-2, 2, 1], include_numbers=True)
        ref = NumberLine(x_range=[-2, 2, 1]).get_number_mobject(-2.0)
    assert set(p.asked) == {"-2", "-1", "0", "1", "2", "-"}  # the sign alone: a box, never a structure
    np.testing.assert_array_equal(line.numbers[0].get_center(), ref.get_center())


def test_a_number_whose_members_exist_is_aligned_by_its_first_member() -> None:
    from palladion.mobject import VGroup, VMobject

    def square(side):
        return VMobject().set_points_as_corners([(0, 0, 0), (side, 0, 0), (side, side, 0), (0, side, 0), (0, 0, 0)])

    class Glyphs(VGroup):  # an author's constructor whose members are made with it
        def __init__(self, text, font_size=48, key=None):
            super().__init__(*(square(0.3 if c == "-" else 0.2) for c in text))
            self.arrange(RIGHT, buff=0.05)

    line = NumberLine(x_range=[-2, 2, 1])
    num = line.get_number_mobject(-1.0, label_constructor=Glyphs)
    plain = Glyphs("-1").next_to(line.n2p(-1.0), direction=line.label_direction, buff=line.line_to_number_buff)
    np.testing.assert_allclose(num.get_center(), plain.get_center() - (0.15, 0, 0), rtol=0, atol=1e-12)
