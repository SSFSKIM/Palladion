"""Where axes cross (`cross_at=`), numbers written by a function, plots whose edges line up
(`aligned_axes`) and headroom."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.layout.areas import Area
from palladion.mobject import using_measure_provider

from .test_fitted_axes import AREA, Letters, box, clear, inside, labels, written


@pytest.fixture(autouse=True)
def letters():
    with using_measure_provider(Letters()):
        yield


# -- where axes cross -------------------------------------------------------------------------
@pytest.mark.parametrize("cross, at", [
    (None, (0, 0)), (("low", None), (-.02, 0)), ((None, "low"), (0, -1)), ((.1, 2), (.1, 2)), (("high", 0), (.22, 0))])
def test_axes_cross_where_they_are_asked_to_and_everything_follows(cross, at) -> None:
    ax = P.Axes((-.02, .22, .04), (-1, 4, 1), within=AREA, names=("share", "chance"), numbers=True, cross_at=cross,
                axis_config={"font_size": 20})
    np.testing.assert_allclose(ax.y_axis.n2p(0)[0], ax.c2p(at[0], 0)[0], atol=1e-9)
    np.testing.assert_allclose(ax.x_axis.n2p(0)[1], ax.c2p(0, at[1])[1], atol=1e-9)
    for v in ((0, 0), (.1, 3), (.22, -1)):
        np.testing.assert_allclose(ax.p2c(ax.c2p(*v)), v, atol=1e-12)
        assert ax.c2p(*v)[0] == pytest.approx(ax.x_axis.n2p(v[0])[0])
        assert ax.c2p(*v)[1] == pytest.approx(ax.y_axis.n2p(v[1])[1])
        np.testing.assert_allclose(ax.c2p(P.ValueTracker(v[0]).base, v[1]), ax.c2p(*v))
    for axis, i in ((ax.x_axis, 0), (ax.y_axis, 1)):
        for m, v in zip(axis.numbers, map(float, written(axis))):
            assert m.get_center()[i] == pytest.approx(ax.c2p(v, v)[i], abs=.3)
        assert all(abs(ax.p2c(t.get_center())[i] - at[i]) > 1e-6 for t in axis.ticks)  # none where the other line runs
    inside(ax, AREA)
    clear(ax)


def test_an_axis_at_the_far_end_has_its_numbers_outside_the_plot() -> None:
    ax = P.Axes((0, 5), (0, 4), within=AREA, numbers=True, cross_at=("high", "high"))
    edge, top = ax.c2p(5, 4)[:2]
    assert all(box(m)[0] > edge for m in ax.y_axis.numbers) and all(box(m)[1] > top for m in ax.x_axis.numbers)
    kept = P.Axes((0, 5), (0, 4), within=AREA, numbers=True, cross_at=("high", None),
                  y_axis_config={"label_direction": P.LEFT})
    assert all(box(m)[2] < kept.c2p(5, 0)[0] for m in kept.y_axis.numbers)


def test_axes_with_lengths_of_their_own_cross_there_too_and_areas_still_start_from_zero() -> None:
    ax = P.Axes((-1, 4, 1), (-2, 2, 1), x_length=5, y_length=4, cross_at=("low", "low"))
    assert ax.y_axis.n2p(0)[0] == pytest.approx(ax.c2p(-1, 0)[0]) and ax.x_axis.n2p(0)[1] == pytest.approx(ax.c2p(0, -2)[1])
    fill = ax.get_area(ax.plot(lambda x: 1 + 0 * x), x_range=(0, 2))
    np.testing.assert_allclose(box(fill), [*ax.c2p(0, 0)[:2], *ax.c2p(2, 1)[:2]], atol=1e-6)
    strips = ax.get_riemann_rectangles(ax.plot(lambda x: 1 + 0 * x), x_range=(0, 2), dx=1)
    assert box(strips)[1] == pytest.approx(ax.c2p(0, 0)[1], abs=1e-6)


@pytest.mark.parametrize("make, words", [
    (lambda: P.Axes((0, 1), (0, 1), cross_at="low"), r'cross_at=\("low", None\)'),
    (lambda: P.Axes((0, 1), (0, 1), cross_at=(2, None)), r"at 2, outside x_range=\(0, 1\)"),
    (lambda: P.Axes((0, 1), (0, 1), cross_at=("left", None)), "not 'left'"),
    (lambda: P.NumberPlane(cross_at=("low", None)), "is for Axes"),
])
def test_a_crossing_that_cannot_be_is_said(make, words) -> None:
    with pytest.raises((TypeError, ValueError), match=words):
        make()


def test_a_function_writes_the_numbers_the_axis_chooses() -> None:
    say = [P.Axes((0, high), (0, 1), within=AREA, numbers=(lambda v: f"{100 * v:g}%", False)).x_axis.labels
           for high in (.2, 1)]
    assert [m.node.source for m in say[0]][-1] == "20%" and [m.node.source for m in say[1]][-1] == "100%"


# -- plots that share edges --------------------------------------------------------------------
ROWS = [Area(0, 4 * i, 6, 4 * i + 3.8, f"row{i}") for i in (2, 1, 0)]


def ends(ax, i):
    return ax.c2p(ax.x_range[0], ax.y_range[0])[i], ax.c2p(ax.x_range[1], ax.y_range[1])[i]


def test_stacked_plots_begin_and_end_together_whatever_their_numbers() -> None:
    tops = (3, 12000, .004)
    alone = [P.Axes((0, 10), (0, t), within=a, numbers=True) for a, t in zip(ROWS, tops)]
    assert len({round(ends(ax, 0)[0], 3) for ax in alone}) == 3
    rows = P.aligned_axes(ROWS, x_range=(0, 10), y_range=[(0, t) for t in tops], names=[None, None, ("t", None)],
                          numbers=[(False, True), (False, True), True], key="row")
    for i in (0, 1):
        assert np.ptp([ends(ax, 0)[i] for ax in rows]) < 1e-9
    assert len({ends(ax, 1) for ax in rows}) == 3
    assert ends(rows[0], 0)[0] == pytest.approx(max(ends(ax, 0)[0] for ax in alone))
    for ax, area in zip(rows, ROWS):
        inside(ax, area)
        clear(ax)
        np.testing.assert_allclose([ax.p2c(t.get_center())[0] for t in ax.x_axis.ticks],
                                   [rows[0].p2c(t.get_center())[0] for t in rows[0].x_axis.ticks], atol=1e-9)
    assert [ax.key for ax in rows] == ["row0", "row1", "row2"]


def test_a_circle_and_a_graph_stand_on_one_ground_line_at_one_scale() -> None:
    left, right = Area(-6, -2, -1, 2), Area(-.5, -2, 6, 2)
    circle, graph = P.aligned_axes([left, right], x_range=[(-1, 1), (0, 6.3)], y_range=[(-1, 1), (-1.5, 1.5)],
                                   equal_units=[True, False], one_scale=True, numbers=True)
    for v in (-1, 0, 1):
        assert circle.c2p(0, v)[1] == pytest.approx(graph.c2p(0, v)[1])
    assert circle.c2p(1, 0)[0] - circle.c2p(0, 0)[0] == pytest.approx(circle.c2p(0, 1)[1] - circle.c2p(0, 0)[1])
    inside(circle, left)
    inside(graph, right)
    apart = P.aligned_axes([left, right], x_range=(0, 1), y_range=[(-1, 1), (-1.5, 1.5)])
    assert ends(apart[0], 1) == pytest.approx(ends(apart[1], 1)) and apart[0].c2p(0, 1)[1] > apart[1].c2p(0, 1)[1]


def test_one_scale_is_of_the_numbers_the_axes_show() -> None:
    left, right = Area(-6, -2, -1, 2), Area(-.5, -2, 6, 2)
    a, b = P.aligned_axes([left, right], x_range=(0, 1), y_range=[(0, 2), (-1, 3)], one_scale=True, numbers=True,
                          y_axis_config=[{"scaling": P.LinearBase(2)}, None])
    assert a.y_axis.x_max == 4
    for v in (0, 1, 3):
        assert a.c2p(0, v)[1] == pytest.approx(b.c2p(0, v)[1])
    inside(a, left)
    inside(b, right)


def test_one_scale_holds_while_ranges_move_together_and_is_refused_where_they_would_not() -> None:
    areas = [Area(-6, -2, -.5, 2), Area(.5, -2, 6, 2)]
    view = P.LiveRange((0, 1), (0, 4))
    a, b = P.aligned_axes(areas, x_range=(0, 1), y_range=view, one_scale=True, numbers=True)
    assert a.y_axis.get_length() == pytest.approx(b.y_axis.get_length())
    for other in ((0, 1), P.LiveRange((0, 1), (0, 4))):
        with pytest.raises(ValueError, match="y_range does not move alike .* the same LiveRange"):
            P.aligned_axes(areas, x_range=(0, 1), y_range=[view, other], one_scale=True)
        P.aligned_axes(areas, x_range=(0, 1), y_range=[view, other])


def test_plots_with_equal_units_keep_both_the_edges_they_share() -> None:
    areas = [Area(0, 0, 4, 4), Area(1, 5, 4, 9), Area(5, 1, 9, 4)]
    a, b, c = P.aligned_axes(areas, x_range=(0, 1), y_range=(0, 1), equal_units=True)
    assert ends(a, 0) == pytest.approx(ends(b, 0)) and ends(a, 1) == pytest.approx(ends(c, 1))
    for ax in (a, b, c):
        assert ax.c2p(1, 0)[0] - ax.c2p(0, 0)[0] == pytest.approx(ax.c2p(0, 1)[1] - ax.c2p(0, 0)[1])


def test_a_grid_of_plots_shares_edges_both_ways() -> None:
    areas = [Area(x, y, x + 5, y + 3) for y in (3.2, 0) for x in (-5.2, 0)]
    a, b, c, d = P.aligned_axes(areas, x_range=(0, 1), y_range=[(0, 1), (0, 1000), (0, 1), (0, 5)], numbers=True,
                                names=[("x", "a longer name"), None, None, None])
    for p, q, i in ((a, c, 0), (b, d, 0), (a, b, 1), (c, d, 1)):
        assert ends(p, i) == pytest.approx(ends(q, i))
    assert [len(labels(ax)) > 3 for ax in (a, b, c, d)] == [True] * 4


COLUMN = Area(-6, -3.5, 1, 3.5, "plots")


def unit(ax, i) -> float:
    return ax.c2p(*np.eye(2)[i])[i] - ax.c2p(0, 0)[i]


@pytest.mark.parametrize("ranges", [[(-1.3, 1.3), (-.5, .5), (0, .6)], [(0, 4), (-3, 1), (0, 1.5)], [(0, 2), (0, 3)]])
def test_plots_share_out_one_area_by_their_ranges_at_one_unit_of_y(ranges) -> None:
    last = [None] * (len(ranges) - 1)
    rows = P.aligned_axes(COLUMN, x_range=(0, 6), y_range=ranges, one_scale="y", names=[*last, ("t", None)],
                          numbers=[*[(False, True)] * len(last), True], gap=.3)
    assert [unit(ax, 1) for ax in rows] == pytest.approx([unit(rows[0], 1)] * len(rows), rel=1e-9)
    assert ends(rows[0], 0) == pytest.approx(ends(rows[-1], 0))
    boxes = [box(ax) for ax in rows]
    for ax in rows:
        inside(ax, COLUMN)
        clear(ax)
    for above, below in zip(boxes, boxes[1:]):
        assert above[1] - below[3] >= .3 - 1e-6
    # nothing of the height is left over
    assert boxes[0][3] == pytest.approx(3.5, abs=.02) and boxes[-1][1] == pytest.approx(-3.5, abs=.02)
    assert sum(b[3] - b[1] for b in boxes) + .3 * len(last) == pytest.approx(7, abs=.25)


def test_a_short_plot_beside_long_ones_is_numbered_at_its_ends() -> None:
    small = {"font_size": 20}
    both = P.aligned_axes(COLUMN, x_range=(0, 1), y_range=[(-2, 2), (-.3, .3)], one_scale="y", numbers=(False, True),
                          axis_config=small)
    assert written(both[1].y_axis) == ["-0.3", "0.3"]
    one = P.aligned_axes(COLUMN, x_range=(0, 1), y_range=[(-4, 4), (-.3, .3)], one_scale="y", numbers=(False, True),
                         axis_config=small)
    assert written(one[1].y_axis) == ["0.3"]


def test_plots_share_out_one_area_evenly_without_a_common_unit() -> None:
    rows = P.aligned_axes(COLUMN, x_range=(0, 6), y_range=[(0, 1), (0, 1000)], numbers=[(False, True), True])
    assert np.ptp([ax.y_axis.get_length() for ax in rows]) < 1e-9
    for ax in rows:
        inside(ax, COLUMN)


def test_areas_given_one_by_one_keep_their_edges_at_one_unit() -> None:
    a, b = P.aligned_axes(ROWS[:2], x_range=(0, 6), y_range=[(0, 4), (0, 2)], one_scale="y", numbers=True)
    assert unit(a, 1) == pytest.approx(unit(b, 1)) and ends(a, 0) == pytest.approx(ends(b, 0))
    for ax, area in zip((a, b), ROWS):
        inside(ax, area)
    grid = [Area(x, y, x + 5, y + 3) for y in (3.2, 0) for x in (-5.2, 0)]
    plots = P.aligned_axes(grid, x_range=(0, 1), y_range=[(0, 1), (0, 3), (-1, 1), (0, 4)], one_scale="y")
    assert np.ptp([unit(ax, 1) for ax in plots]) < 1e-9
    assert plots[0].c2p(0, 1)[1] == pytest.approx(plots[1].c2p(0, 1)[1])
    beside = [Area(-6, -2, -1, 2), Area(-.5, -2, 6, 2)]
    left, right = P.aligned_axes(beside, x_range=[(0, 2), (0, 5)], y_range=(0, 1), one_scale="x")
    assert unit(left, 0) == pytest.approx(unit(right, 0)) and ends(left, 1) == pytest.approx(ends(right, 1))


@pytest.mark.parametrize("make, words", [
    (lambda: P.aligned_axes(COLUMN, x_range=(0, 1), y_range=[(0, 1), (0, 60)], one_scale="y"),
     r"area 'plots' is 7.00 high.*y_range=\(0.0, 1.0\) 0.1\d high: give it more height, or leave out one_scale="),
    (lambda: P.aligned_axes(ROWS[:2], x_range=(0, 1), y_range=[(0, 1), (0, 40)], one_scale="y"),
     r"y_range=\(0.0, 1.0\) 0.0\d long: .* give the plots one area to share out by their ranges"),
    (lambda: P.aligned_axes(COLUMN, x_range=(0, 1), y_range=(0, 1)), "as many plots as the lists have entries"),
    (lambda: P.aligned_axes(COLUMN, x_range=(0, 1), y_range=[(0, 1)] * 3, names=[None, None]), "y_range= has 3, names= has 2"),
    (lambda: P.aligned_axes(COLUMN, x_range=(0, 1), y_range=[(0, 1)] * 3, gap=4), "gap=4 is the height left between"),
    (lambda: P.aligned_axes(ROWS, x_range=(0, 1), one_scale="z"), 'one_scale= is "x" or "y"'),
    (lambda: P.aligned_axes(COLUMN, x_range=(0, 1), y_range=[(0, 1), P.LiveRange((0, 1), (0, 4))], one_scale="y"),
     "does not move alike"),
])
def test_one_unit_that_cannot_be_is_said(make, words) -> None:
    with pytest.raises((TypeError, ValueError), match=words):
        make()


@pytest.mark.parametrize("make, words", [
    (lambda: P.aligned_axes(ROWS[0]), "a list of areas, or one area to share out"),
    (lambda: P.aligned_axes(ROWS[:1]), "a list of two areas or more"),
    (lambda: P.aligned_axes(ROWS, x_range=[(0, 1), (0, 2)]), "2 entries for 3 plots"),
    (lambda: P.aligned_axes([ROWS[0], Area(10, -9, 12, -8)]), "no edge to share"),
    (lambda: P.aligned_axes(ROWS, names=(P.Text("x"), None)), "stands in one plot"),
    (lambda: P.aligned_axes([Area(0, 0, 4, 3), Area(0, 4, 4, 7), Area(5, 0, 9, 3)], x_range=(0, 1),
                            y_range=[(0, 1), (0, 1), (0, 9)], equal_units=True), "equal_units="),
])
def test_plots_that_cannot_line_up_are_said(make, words) -> None:
    with pytest.raises((TypeError, ValueError), match=words):
        make()


# -- headroom ----------------------------------------------------------------------------------
def test_headroom_leaves_a_share_of_the_data_free_above_it() -> None:
    assert P.data_range([3.92], zero=True) == (0, 4, 1) and P.data_range([3.92], zero=True, headroom=.1) == (0, 5, 1)
    assert P.data_range([1, 2], headroom=.5) == (1, 2.5, .5)  # only above
    low, high, _ = P.data_range([-3.92, 1], zero=True, headroom=.2)
    assert low <= -4.9 and high >= 1.98
    assert P.data_range([1, 5]) == P.data_range([1, 5], headroom=0)
    with pytest.raises(ValueError, match="share of the data"):
        P.data_range([1], headroom=-1)


def test_a_margin_leaves_a_share_free_above_and_below() -> None:
    assert P.data_range(P.expr.sin, over=(0, 6), headroom=.1) == (-1, 1.5, .5)
    assert P.data_range(P.expr.sin, over=(0, 6), margin=.1) == (-1.5, 1.5, .5)
    for values in ([1, 2], [-3, 8], [0, 40], [-9, -2], [5]):
        low, high, _ = P.data_range(values, margin=.25)
        room = .25 * (max(values) - min(values))
        assert low <= min(values) - room and high >= max(values) + room, values
        assert P.data_range(values, zero=True, margin=.25) == P.data_range(values, zero=True, headroom=.25)
        assert P.data_range(values, margin=0) == P.data_range(values)
    with pytest.raises(ValueError, match=r"headroom= leaves room over the data and margin= over and under"):
        P.data_range([1, 2], headroom=.1, margin=.1)
    with pytest.raises(ValueError, match="margin=True"):
        P.data_range([1, 2], margin=True)
