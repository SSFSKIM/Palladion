"""Which interval Riemann strips cover, how many a fixed step makes, and when they have width."""

import math
from types import SimpleNamespace

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.plot.graphing import _partition
from palladion.plot.scale import LinearBase, LogBase


def axes(scaling=None, x_range=(0, 2)):
    config = {} if scaling is None else {"x_axis_config": {"scaling": scaling}}
    return P.Axes(x_range=x_range, y_range=(0, 4), x_length=2, y_length=4, tips=False, **config)


def spans(ax, rects):
    """Each strip's [left, right] in the axes' coordinates."""
    return [(ax.p2c(r.get_left())[0], ax.p2c(r.get_right())[0]) for r in rects]


# -- the default interval is the plotted one ----------------------------------------------------
def test_a_scaled_axis_partitions_the_plotted_coordinates_not_the_parameter():
    ax = axes(LinearBase(2))
    g = ax.plot(lambda x: x)
    rects = ax.get_riemann_rectangles(g, count=4, input_sample_type="right")
    np.testing.assert_allclose(spans(ax, rects), [(0, 1), (1, 2), (2, 3), (3, 4)], atol=1e-12)
    assert ax.p2c(rects[-1].get_top())[1] == pytest.approx(4)


def test_a_log_axis_partitions_from_its_first_to_its_last_plotted_value():
    ax = axes(LogBase())
    g = ax.plot(lambda x: x/25)
    rects = ax.get_riemann_rectangles(g, count=3)
    np.testing.assert_allclose(spans(ax, rects), [(1, 34), (34, 67), (67, 100)], rtol=1e-12)


def test_an_explicit_range_is_already_in_coordinates():
    ax = axes(LinearBase(2))
    g = ax.plot(lambda x: x)
    rects = ax.get_riemann_rectangles(g, x_range=(1, 3), count=2)
    np.testing.assert_allclose(spans(ax, rects), [(1, 2), (2, 3)], atol=1e-12)


def test_two_scaled_graphs_meet_in_plotted_coordinates():
    ax = axes(LinearBase(2))
    upper = ax.plot(lambda x: x + 1)
    lower = ax.plot(lambda x: x, x_range=(1, 2))
    rects = ax.get_riemann_rectangles(upper, bounded_graph=lower, count=2)
    np.testing.assert_allclose(spans(ax, rects), [(2, 3), (3, 4)], atol=1e-12)


def test_the_intersection_is_traversed_as_the_main_graph_runs():
    ax = axes()
    upper = ax.plot(lambda x: x + 1, x_range=(2, 0))
    lower = ax.plot(lambda x: 0*x, x_range=(.5, 1.5))
    rects = ax.get_riemann_rectangles(upper, bounded_graph=lower, count=2, input_sample_type="left")
    np.testing.assert_allclose(spans(ax, rects), [(1, 1.5), (.5, 1)], atol=1e-12)
    # Left of a strip run from 1.5 towards .5 is its larger end.
    assert [r.height for r in rects] == pytest.approx([2.5, 2.])


@pytest.mark.parametrize("lower_range", [(1, 2), (1.5, 2)])
def test_touching_or_disjoint_graphs_make_no_fixed_step_strip(lower_range):
    ax = axes()
    upper = ax.plot(lambda x: x + 1, x_range=(0, 1))
    lower = ax.plot(lambda x: x, x_range=lower_range)
    assert len(ax.get_riemann_rectangles(upper, bounded_graph=lower, dx=.25)) == 0


def test_touching_graphs_collapse_a_fixed_count():
    ax = axes()
    upper = ax.plot(lambda x: x + 1, x_range=(0, 1))
    lower = ax.plot(lambda x: x, x_range=(1, 2))
    rects = ax.get_riemann_rectangles(upper, bounded_graph=lower, count=3)
    assert len(rects) == 3
    for r in rects:
        assert r.width == pytest.approx(0.) and r.height == pytest.approx(0.)


# -- a fixed step ------------------------------------------------------------------------------
@pytest.mark.parametrize("start, steps", [(1.2, 1), (0, 3), (.7, 3), (10.1, 3), (1000.2, 1), (-3.3, 3)])
def test_rounding_in_the_range_never_adds_a_strip(start, steps):
    """A decimal range that holds a whole number of decimal steps, wherever it is translated."""
    ax = axes(x_range=(-4, 1001))
    g = ax.plot(lambda x: 1 + 0*x)
    end = round(start + steps * .1, 10)
    rects = ax.get_riemann_rectangles(g, x_range=(start, end), dx=.1, width_scale_factor=1)
    assert len(rects) == steps
    assert ax.p2c(rects[-1].get_right())[0] == pytest.approx(end)


def test_a_short_last_strip_above_rounding_is_kept():
    ax = axes()
    g = ax.plot(lambda x: 1 + 0*x)
    rects = ax.get_riemann_rectangles(g, x_range=(0, 1 + 1e-9), dx=.1, width_scale_factor=1)
    assert len(rects) == 11
    assert rects[-1].width == pytest.approx(1e-9, rel=1e-3)


@pytest.mark.parametrize("ends, dx", [((1e15, 1e15 + 1), .001), ((1e15, 1e15 + 1), .2), ((1., 1. + 2**-50), 2**-52)])
def test_a_step_finer_than_the_range_can_hold_is_refused(ends, dx):
    g = SimpleNamespace(t_min=0., t_max=1., scaling=LinearBase())
    with pytest.raises(ValueError, match="dx.*precision"):
        _partition(g, None, ends, dx, None)


@pytest.mark.parametrize("dx", [0, math.inf, math.nan])
def test_a_step_is_finite_and_nonzero(dx):
    ax = axes()
    with pytest.raises(ValueError, match="finite and nonzero"):
        ax.get_riemann_rectangles(ax.plot(lambda x: x), dx=dx)


def test_a_fixed_step_needs_a_fixed_range():
    ax = axes()
    end = P.ValueTracker(1.).value
    with pytest.raises(TypeError, match="count="):
        ax.get_riemann_rectangles(ax.plot(lambda x: x), x_range=(0, end), dx=.5)


def test_a_fixed_step_against_the_direction_makes_no_strip():
    edges, active = _partition(SimpleNamespace(t_min=2., t_max=0., scaling=LinearBase()), None, None, .5, None)
    assert edges == [2.] and active is False


# -- whether the strips have width (the pure helper, before and after it moves) -----------------
def graph(t_min, t_max, scaling=None):
    return SimpleNamespace(t_min=t_min, t_max=t_max, scaling=LinearBase() if scaling is None else scaling)


def at(v, p):
    """`v` with the moving end at `p`."""
    if not isinstance(v, X.Expr):
        return v
    e, = X.substitute((v,), {0: p})
    return bool(e) if e.type == X.Type.Bool else float(e)


def test_a_static_partition_says_so_literally():
    assert _partition(graph(0., 2.), None, None, None, 4)[1] is True
    assert _partition(graph(0., 2.), graph(.5, 3.), None, None, 4)[1] is True
    assert _partition(graph(0., 1.), graph(1., 2.), None, None, 4)[1] is False
    assert _partition(graph(0., 2.), None, (1., 1.), None, 4)[1] is False


@pytest.mark.parametrize("end, edges, active", [
    (1.5, [1., 1.25, 1.5], True),
    (1., [1., 1., 1.], False),  # just touching
    (.5, [1., 1., 1.], False),  # disjoint: collapsed, never reversed
])
def test_a_moving_intersection_turns_off_when_it_empties(end, edges, active):
    out, on = _partition(graph(0., X.param(0)), graph(1., 2.), None, None, 2)
    assert isinstance(on, X.Expr)
    assert [at(e, end) for e in out] == pytest.approx(edges)
    assert at(on, end) is active


@pytest.mark.parametrize("end, edges", [(.5, [2., 1.25, .5]), (2.5, [2., 2.25, 2.5])])
def test_a_moving_main_graph_keeps_its_direction_through_the_intersection(end, edges):
    out, on = _partition(graph(2., X.param(0)), graph(0., 3.), None, None, 2)
    assert [at(e, end) for e in out] == pytest.approx(edges)
    assert at(on, end) is True


def test_a_moving_graph_alone_turns_off_when_its_ends_meet():
    out, on = _partition(graph(1., X.param(0)), None, None, None, 2)
    assert at(on, 1.) is False and at(on, 1.5) is True
    assert [at(e, 1.5) for e in out] == pytest.approx([1., 1.25, 1.5])


def test_a_moving_log_graph_partitions_its_plotted_values():
    out, on = _partition(graph(0., X.param(0), LogBase()), graph(1., 1.5, LogBase()), None, None, 2)
    assert [at(e, 1.) for e in out] == pytest.approx([10., 10., 10.])
    assert at(on, 1.) is False
    assert [at(e, 2.) for e in out] == pytest.approx([10., 10 + (10**1.5 - 10)/2, 10**1.5])
    assert at(on, 2.) is True


def test_an_explicit_moving_range_turns_off_when_its_ends_meet():
    out, on = _partition(graph(0., 2.), graph(0., 2.), (X.param(0), 1.), None, 2)
    assert at(on, 1.) is False and at(on, 0.) is True
    assert [at(e, 1.5) for e in out] == pytest.approx([1.5, 1.25, 1.])
