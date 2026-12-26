"""Bars on axes: where they stand, the axis made for them, taking bars by key, and what is on
screen in a built package while they grow, follow a value and change in number."""

from __future__ import annotations

import math
import re

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.animation.tests.ink import outlines
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.layout.areas import Area
from palladion.mobject import using_measure_provider
from palladion.mobject.placement import OWN_READS_LIVE
from palladion.plot.regions import at_base
from palladion.tex.tests.conftest import tool  # noqa: F401
from palladion.timeline import Scene

from .test_fitted_axes import Letters, box, clear, inside, written

AREA = Area(-6.0, -3.0, 5.5, 3.0, "plot")


@pytest.fixture(autouse=True)
def letters(request):
    if "release" in request.fixturenames:  # measured as it is built
        yield
        return
    with using_measure_provider(Letters()):
        yield


def chances(n, p=.5) -> dict:
    return {k: math.comb(n, k) * p**k * (1 - p)**(n - k) for k in range(n + 1)}


def shares(n, p=.5) -> dict:
    return {k / n: v for k, v in chances(n, p).items()}


def axes(*values, trim=0., area=AREA, **kw):
    kw.setdefault("numbers", True)
    return P.Axes(x_range=P.bar_range(list(values), trim=trim), within=area,
                  y_range=P.data_range([v for d in values for v in d.values()], zero=True), **kw)


# -- the axis bars stand along -----------------------------------------------------------
def test_the_range_holds_every_bar_whole_and_the_vertical_axis_stands_clear_of_the_first() -> None:
    d = chances(6)
    ax = axes(d)
    bars = ax.plot_bars(d, width=1)
    assert tuple(ax.x_range[:2]) == (-.5, 6.5)
    assert ax.y_axis.get_start()[0] == pytest.approx(ax.c2p(-.5, 0)[0]) == pytest.approx(box(bars)[0])
    assert written(ax.x_axis) == [str(k) for k in range(7)] and len(ax.x_axis.ticks) == 7
    inside(ax, AREA)
    clear(ax)


@pytest.mark.parametrize("values, ticks", [
    ({k: 1. for k in range(1, 7)}, [1, 2, 3, 4, 5, 6]),             # a die: no tick at .5 or 1.5
    ({k: 1. for k in range(1, 101)}, [10, 20, 30, 40, 50, 60, 70, 80, 90, 100]),        # read from zero, not from 1
    ({k / 25: 1. for k in range(6)}, [0, .04, .08, .12, .16, .2]),  # a step that is not 1, 2 or 5
    ({k + .5: 1. for k in range(4)}, [.5, 1.5, 2.5, 3.5]),          # not whole steps from zero
    ({3: 1.}, [3])])
def test_the_axis_ticks_at_bars(values, ticks) -> None:
    ax = axes(values)
    np.testing.assert_allclose([ax.p2c(t.get_center())[0] for t in ax.x_axis.ticks], ticks, atol=1e-9)


def test_a_range_for_several_sets_has_room_for_the_widest_bar_and_ticks_at_the_coarsest() -> None:
    r = P.bar_range([shares(4), shares(16)])
    assert r[:2] == (-.125, 1.125) and r.step == .25
    assert P.bar_range([shares(25, .04), shares(400, .04)], trim=.0025)[:2] == (-.02, .22)


def test_bars_for_some_of_the_places_an_axis_has_are_as_wide_as_the_rest_would_be() -> None:
    whole = {k: 1. for k in range(1, 20)}
    ax = axes(whole)
    every = box(ax.plot_bars(whole)[3])
    for some in ({k: 1. for k in range(1, 20, 2)}, {3: 1.}, {1: 1., 3: 1., 19: 1.}):  # the odd ones, one, a few
        assert box(ax.plot_bars(some)[3]) == pytest.approx(every)
    both = axes(shares(4), shares(16))  # the coarser set stays as wide as it is
    assert both.plot_bars(shares(4)).step == .25 and both.plot_bars(shares(16)).step == 1 / 16
    fixed = P.Axes((0, 6), (0, 1), within=AREA)
    assert fixed.plot_bars({1: 1., 3: 1., 5: 1.}).step == 2


def test_names_stand_under_their_bars_without_ticks() -> None:
    d = {"red": 3, "green": 5, "blue": 2}
    ax = axes(d, numbers=None)
    assert [m.node.source for m in ax.x_axis.labels] == ["red", "green", "blue"] and not ax.x_axis.include_ticks
    bars = ax.plot_bars(d)
    for m, k in zip(ax.x_axis.labels, d):
        assert m.get_center()[0] == pytest.approx(bars[k].get_center()[0])
    assert bars[1] is bars["green"] and not hasattr(ax.y_axis, "numbers")
    assert not hasattr(axes(d, numbers=(False, True)).x_axis, "labels")


@pytest.mark.parametrize("make, words", [
    (lambda: P.bar_range({}), "no bars"),
    (lambda: P.bar_range({"a": 1, 2: 3}), "all of them alike"),
    (lambda: P.bar_range([{"a": 1}, {1: 1}]), "share no axis"),
    (lambda: P.bar_range(lambda k: k), r"at=range\(11\)"),
    (lambda: P.bar_range([1, 2], at=[3]), "2 values and 1 places"),
    (lambda: P.bar_range([1, 2], at=[3, 3]), "3 is given twice"),
    (lambda: P.bar_range({1: P.ValueTracker(1).value}, trim=.1), "follow a value"),
    (lambda: P.bar_range({1: math.nan}), "bar 1 is nan"),
    (lambda: P.bar_range({2**53: 1, 2**53 + 1: 2}), "9007199254740992 and 9007199254740993 are too near"),
    (lambda: P.Axes((0, 6), (0, 1), within=AREA).plot_bars(chances(6)), r"bar 0, 0.85 wide at 0.*bar_range\(values\)"),
    (lambda: P.Axes((-1, 7), (0, .1), within=AREA).plot_bars(chances(6)), r"bar 2 ends at 0.234.*data_range\(values"),
    (lambda: P.Axes((-1, 7), (.1, 1), within=AREA).plot_bars(chances(6)), "zero=True"),
    (lambda: axes(chances(6)).plot_bars(chances(6), width=1.2), "above 0 and up to 1"),
    (lambda: axes(chances(6)).plot_bars(chances(6), color={9: P.RED}), "names the bar 9"),
    (lambda: axes(chances(6)).plot_bars(chances(6))[9], "no such bar; the bars are 0, 1, 2, 3, ..., 6"),
    (lambda: axes(chances(6)).plot_bars(chances(6))[1:3], "bars.select"),
    (lambda: axes(chances(6)).plot_bars(chances(6)).select(3), r"bars\[key\]"),
])
def test_what_cannot_be_is_said(make, words) -> None:
    with pytest.raises((TypeError, ValueError, LookupError), match=words):
        make()


@pytest.mark.parametrize("values, ticks", [
    ({0: 1., 2: 1., 5: 1.}, [0, 2, 5]), ({k: 1. for k in (1, 2, 3, 5, 8, 13)}, [1, 2, 3, 5, 8, 13]),
    ({k: 1. for k in range(1, 101) if k != 37}, [10, 20, 30, 40, 50, 60, 70, 80, 90, 100]),
    ({k: 1. for k in range(101) if k != 50}, [0, 10, 20, 30, 40, 51, 61, 71, 81, 91])])
def test_with_gaps_among_the_bars_every_tick_still_stands_at_one(values, ticks) -> None:
    ax = axes(values)
    assert [round(float(ax.p2c(t.get_center())[0]), 9) for t in ax.x_axis.ticks] == ticks
    clear(ax)


def test_sets_of_bars_that_stand_between_each_other_are_ticked_at_bars() -> None:
    a, b = {k + .5: 1. for k in range(4)}, {float(k): 1. for k in range(6)}
    ax = axes(a, b)
    assert [round(float(ax.p2c(t.get_center())[0]), 9) for t in ax.x_axis.ticks] == [0, 1, 2, 3, 4, 5]


def test_a_range_far_from_zero_keeps_its_width() -> None:
    d = {1e12 + k: 1. for k in range(3)}
    r = P.bar_range(d)
    assert tuple(r) == (1e12 - .5, 1e12 + 2.5, 1) and next(r.steps())[1] == list(d)
    ax = P.Axes(r, (0, 1), within=AREA)
    assert len(ax.plot_bars(d)) == 3 and len(ax.x_axis.ticks) == 3


# -- names -----------------------------------------------------------------------------------
WAYS = {"walk": 3., "bus": 5., "car": 2.}


@pytest.mark.parametrize("give", [
    lambda: axes(WAYS), lambda: P.BarChart(WAYS, within=AREA),
    lambda: P.Axes((-.5, 2.5), (0, 6), within=AREA, numbers=({0: "walk", 1: "bus", 2: "car"}, True)),
    lambda: P.Axes((-.5, 2.5), (0, 6), within=AREA)])
@pytest.mark.parametrize("later", [
    dict(reversed(WAYS.items())), dict(sorted(WAYS.items())), {"car": 1., "walk": 4.}, {"bus": 1.}])
def test_a_name_keeps_its_place_in_whatever_order_and_company_it_is_given(give, later) -> None:
    ax = give()
    first = ax.plot_bars(WAYS)
    second = ax.plot_bars(later)
    assert list(second.keys) == [k for k in WAYS if k in later] and dict(second.values) == later
    for k, v in later.items():
        np.testing.assert_allclose(box(second[k])[[0, 2]], box(first[k])[[0, 2]], atol=1e-9)
        assert box(second[k])[3] == pytest.approx(ax.c2p(0, v)[1])
    for m in ax.x_axis.labels if hasattr(ax.x_axis, "labels") else ():
        assert m.get_center()[0] == pytest.approx(first[m.node.source].get_center()[0])


def test_labels_by_value_say_where_the_first_bars_stand_too() -> None:
    ax = P.Axes((-.5, 2.5), (0, 6), within=AREA, numbers=({0: "walk", 1: "bus", 2: "car"}, True))
    bars = ax.plot_bars({"car": 2., "walk": 3.})
    assert [bars[k].get_center()[0] for k in ("walk", "car")] == pytest.approx([ax.c2p(0, 0)[0], ax.c2p(2, 0)[0]])


def test_an_axis_for_names_that_come_and_go_has_a_place_for_each() -> None:
    before, after = WAYS, {"tram": 4., "car": 1., "bus": 2.}
    ax = axes(before, after, numbers=None)
    assert [m.node.source for m in ax.x_axis.labels] == ["walk", "bus", "car", "tram"]
    first, second = ax.plot_bars(before), ax.plot_bars(after)
    assert list(first.keys) == ["walk", "bus", "car"] and list(second.keys) == ["bus", "car", "tram"]
    for m in ax.x_axis.labels:
        for bars in (first, second):
            if m.node.source in bars.keys:
                assert bars[m.node.source].get_center()[0] == pytest.approx(m.get_center()[0])


@pytest.mark.parametrize("make, words", [
    (lambda: axes(WAYS).plot_bars({"walk": 1., "tram": 2.}), r"no place for the bar 'tram': their bars are 'walk', 'bus', "
                                                            r"'car'.*bar_range\(\[first, second\]\)"),
    (lambda: P.BarChart(WAYS).plot_bars({"on foot": 1.}), "no place for the bar 'on foot'.*0 where there is no value yet"),
    (lambda: P.BarChart([2, 4, 3], bar_names=["a", "b", "a"]), "bar 'a' is given twice")])
def test_a_name_the_axis_does_not_have_is_said(make, words) -> None:
    with pytest.raises(ValueError, match=words):
        make()


def test_a_name_keeps_its_color_in_a_smaller_set() -> None:
    chart = P.BarChart({k: 1. for k in "abcd"}, y_range=(0, 3))
    look = {k: chart.bars[k].get_color() for k in "abcd"}
    assert len(set(look.values())) == 4
    fewer = chart.plot_bars({"d": 1., "b": 2.})
    assert {k: fewer[k].get_color() for k in "bd"} == {k: look[k] for k in "bd"}
    given = chart.ax.plot_bars({"b": 1.}, color={"a": P.RED, "b": P.GREEN})  # one dict of colours for every set
    assert given["b"].get_color() == P.Text("a", color=P.GREEN).get_color()
    chart.change_bar_values({"d": 1., "b": 2.}, update_colors=False)
    assert chart.bars["d"].get_color() == look["d"]


def test_names_a_trimmed_range_leaves_out_are_not_on_the_axis() -> None:
    d = {"none": .001, "some": 1., "many": 3., "all": .001}
    ax = axes(d, trim=.1, numbers=None)
    assert [m.node.source for m in ax.x_axis.labels] == ["some", "many"]
    bars = ax.plot_bars(dict(reversed(d.items())))
    assert len(bars) == 2
    for m in ax.x_axis.labels:
        assert m.get_center()[0] == pytest.approx(bars[m.node.source].get_center()[0])


# -- the bars --------------------------------------------------------------------------------
@pytest.mark.parametrize("give", [
    lambda ax, d: ax.plot_bars(d), lambda ax, d: ax.plot_bars(d.get, range(5)),
    lambda ax, d: ax.plot_bars(list(d.values())), lambda ax, d: ax.plot_bars(np.array(list(d.values())), np.arange(5)),
    lambda ax, d: ax.plot_bars(dict(reversed(d.items())))])
def test_each_bar_stands_at_its_value_in_every_form(give) -> None:
    d = chances(4)
    ax = axes(d)
    bars = give(ax, d)
    assert len(bars) == 5 and list(bars.keys) == [0, 1, 2, 3, 4]
    for k, v in d.items():
        np.testing.assert_allclose(box(bars[k]), [*ax.c2p(k - .425, 0)[:2], *ax.c2p(k + .425, v)[:2]], atol=1e-9)
        np.testing.assert_allclose(bars.top(k), ax.c2p(k, v))
        assert bars.values[k] == v


def test_bars_go_down_from_a_baseline_and_are_found_by_a_rounded_key() -> None:
    d = {.1: 2., .2: -1., .3: 3.}
    ax = axes(d)
    bars = ax.plot_bars(d, baseline=.5)
    assert box(bars[.2])[3] == pytest.approx(ax.c2p(0, .5)[1]) and box(bars[.2])[1] == pytest.approx(ax.c2p(0, -1)[1])
    assert bars[3 * .1] is bars[.3]


def test_colors_by_key_by_a_function_or_as_a_gradient() -> None:
    d = chances(2)
    ax = axes(d)
    red, blue = (P.Text("a", color=c).get_color() for c in (P.RED, P.BLUE))
    assert [b.get_color() for b in ax.plot_bars(d, color=lambda k: P.RED if k else P.BLUE)] == [blue, red, red]
    assert [b.get_color() for b in ax.plot_bars(d, color={1: P.RED})] == [blue, red, blue]
    grade = [b.get_color() for b in ax.plot_bars(d, color=[P.RED, P.BLUE])]
    assert grade[0] == red and grade[2] == blue and grade[1] not in (red, blue)


def test_what_a_trimmed_range_leaves_out_is_not_drawn_and_not_an_error() -> None:
    d = chances(10)
    ax = axes(d, trim=.2)
    bars = ax.plot_bars(d)
    assert tuple(ax.x_range[:2]) == (2.5, 7.5) and len(bars) == 5
    assert list(bars.select(lambda k: k < 4)) == [bars[3]]
    with pytest.raises(LookupError, match="bar lies outside the axis's range"):
        bars[1]


def test_a_selection_is_a_group_of_the_bars_themselves() -> None:
    d = chances(6)
    bars = axes(d).plot_bars(d)
    assert list(bars.select(lambda k: k > 4)) == [bars[5], bars[6]] == list(bars.select([5, 6]))
    with pytest.raises(ValueError, match="no bar"):
        bars.select(lambda k: k > 9)


# -- one outline -------------------------------------------------------------------------------
def test_bars_finer_than_their_gaps_can_show_are_one_outline_of_the_same_heights() -> None:
    d = shares(1000)
    ax = axes(d, trim=.001)
    bars = ax.plot_bars(d, key="b")
    assert bars.outlined and len(bars) == 1
    drawn = [k for k in d if ax.x_range[0] < k < ax.x_range[1]]
    corners = next(iter(bars)).get_start_anchors()
    assert len(corners) == 2 * len(drawn) + 2
    for k, (l, r) in zip(drawn, corners[1:-1].reshape(-1, 2, 3)):
        np.testing.assert_allclose(l, ax.c2p(k - .0005, d[k]), atol=1e-9)
        np.testing.assert_allclose(r, ax.c2p(k + .0005, d[k]), atol=1e-9)


def test_bars_are_still_taken_by_key_from_an_outline() -> None:
    d = shares(1000)
    ax = axes(d, trim=.001)
    bars = ax.plot_bars(d, color=P.RED)
    P.VGroup(ax, bars).shift(P.UP)
    before = box(bars)
    near = bars.select(lambda k: abs(k - .5) < .0305)
    one = bars[.5]
    np.testing.assert_allclose(box(one), [*ax.c2p(.4995, 0)[:2], *ax.c2p(.5005, d[.5])[:2]], atol=1e-9)
    assert one in near and len(near) == 3 and len(bars) == 5  # cut again, the selection holds all its parts
    np.testing.assert_allclose(box(near)[[0, 2]], [ax.c2p(.4695, 0)[0], ax.c2p(.5305, 0)[0]], atol=1e-9)
    np.testing.assert_allclose(box(bars), before, atol=1e-9)
    assert one.get_color() == P.Text("a", color=P.RED).get_color()
    copy = bars.copy()
    assert copy[.5] is not one and copy[.51] in copy


def test_an_outline_an_animation_has_is_not_cut() -> None:
    d = shares(1000)
    bars = axes(d, trim=.001).plot_bars(d)
    s = Scene(fps=30)
    s.play(P.FadeIn(bars))
    with pytest.raises(ValueError, match="drawn as one outline.*before the first animation"):
        bars[.5]


def test_touching_bars_and_outlined_bars_keep_what_the_author_drew() -> None:
    d = chances(6)
    ax = axes(d)
    assert len(ax.plot_bars(d, width=1)) == 1                    # no gap: no seams either
    assert len(ax.plot_bars(d, width=1, stroke_width=2)) == 7    # the stroke parts them
    assert len(ax.plot_bars(d, width=1, color=lambda k: P.RED if k > 3 else P.BLUE)) == 2


def test_bars_near_each_other_far_from_zero_have_keys_of_their_own() -> None:
    d = {1_000_000: 1., 1_000_001: 2.}
    bars = axes(d).plot_bars(d, key="b")
    assert [m.key for m in bars] == ["b.bar.1000000", "b.bar.1000001"]
    thirds = shares(3)
    assert [m.key for m in axes(thirds).plot_bars(thirds, key="b")] == [
        "b.bar.0", "b.bar.0.333333", "b.bar.0.666667", "b.bar.1"]


def test_a_live_range_is_refused_and_moving_values_ask_for_the_axis() -> None:
    view = P.LiveRange((0, 5), (0, 50))
    with pytest.raises(ValueError, match=r"not a LiveRange.*x_range=P.bar_range\(values\)"):
        P.Axes((-.5, 2.5), view, within=AREA).plot_bars([1, 2, 3])
    v = P.ValueTracker(3.)
    with pytest.raises(ValueError, match=r"bar 'a' moves, and the axis stays.*y_range=\(0, 15\)"):
        P.BarChart({"a": v.value, "b": 2.})
    assert len(P.BarChart({"a": v.value, "b": 2.}, y_range=(0, 15)).bars) == 2
    with pytest.raises(ValueError, match="the least and the greatest it reaches"):
        P.data_range([v.value, 2.], zero=True)


@pytest.mark.parametrize("values, at, kw", [
    ([1, 2], [10, 20], {}), (lambda k: k / 10, range(5, 9), {}), ({30: 4., 40: 5.}, None, {}), ([7, 9], None, {}),
    ([7, 9], [3, 4], {"baseline": 6.}), (lambda k: k + 6, range(5, 9), {"baseline": 6.})])
def test_the_ranges_a_refusal_writes_hold_the_bars(values, at, kw) -> None:
    given = {"x": (0, 3), "y": (.1, .2)}
    for _ in range(4):
        ax = P.Axes(given["x"], given["y"], within=AREA)
        try:
            ax.plot_bars(values, at, **kw)
            return
        except ValueError as e:
            axis, form = re.search(r"\b([xy])_range=(P\..*?\))(?: holds|, or|$)", str(e)).groups()
            given[axis] = eval(form, {"P": P, "values": values, "at": at})
    raise AssertionError(given)


# -- labels ------------------------------------------------------------------------------------
def test_labels_stand_over_their_bars_and_those_that_touch_are_refused() -> None:
    d = {1: 3., 2: -2., 3: 12.5}
    ax = P.Axes(P.bar_range(d), P.data_range(d, zero=True, headroom=.2), within=AREA, numbers=True)
    bars = ax.plot_bars(d)
    made = bars.get_bar_labels()
    assert [m.node.source for m in made] == ["3.0", "-2.0", "12.5"]
    assert box(made[0])[1] > ax.c2p(1, 3)[1] and box(made[1])[3] < ax.c2p(2, -2)[1]
    assert [m.node.source for m in bars.get_bar_labels([3], write=lambda v: f"{v:.0f} kg")] == ["12 kg"]
    fine = chances(60)
    with pytest.raises(ValueError, match="touch: label fewer"):
        axes(fine).plot_bars(fine).get_bar_labels()


def test_labels_are_compared_with_every_label_they_reach(tool) -> None:
    d = {1: 1000000., 2: 3000000., 3: 1000000.}
    bars = P.Axes(P.bar_range(d), P.data_range(d, zero=True, headroom=.3), within=Area(-6, -3, -4, 3)).plot_bars(d)
    with pytest.raises(ValueError, match="bars 1 and 3 touch"):
        bars.get_bar_labels()
    with pytest.raises(ValueError, match="touch"):
        bars.get_bar_labels([3, 1])


@pytest.mark.parametrize("case", ["apart", "touch", "one shown", "still", "to and fro"])
def test_labels_of_bars_that_grow_are_compared_where_the_values_come_to_rest(case, tool) -> None:
    v = P.ValueTracker(0.)
    heights = {1: 1., 2: 3., 3: 1.} if case != "apart" else {1: 1., 2: 2., 3: 3.}
    ax = P.Axes((.5, 3.5), (0, 4), within=Area(-6, -3, -4, 3))
    bars = ax.plot_bars({k: h * v.value for k, h in heights.items()})
    labels = bars.get_bar_labels(num_decimal_places=8)  # side by side at 0, where they start
    s = P.Scene(fps=10)
    s.add(ax, v, bars)
    if case != "still":
        s.play(v.animate(rate_func=P.there_and_back if case == "to and fro" else P.smooth).set_value(1.))
    s.play(P.FadeIn(labels[1] if case == "one shown" else labels))
    if case in ("apart", "one shown"):
        s.to_wire()
        return
    said = {"touch": "bars 1 and 3 touch", "still": "touch: label fewer", "to and fro": "touch as they start, and .* rest"}
    with pytest.raises(ValueError, match=said[case]):
        s.to_wire()


@pytest.mark.parametrize("case, said", [("meet", "2 touch"), ("wider", "2 touch"), ("gone", None), ("apart", None)])
def test_labels_that_start_apart_are_compared_at_rest_as_wide_as_they_are_then(case, said, tool) -> None:
    v = P.ValueTracker(1.)
    given = {"meet": ({1: 3 * v.value, 2: 9.}, 3, 3), "gone": ({1: 3 * v.value, 2: 9.}, 3, 3),
             "wider": ({1: v.value, 2: v.value}, 0, 2000), "apart": ({1: 3 * v.value, 2: 9.}, 2, 3)}[case]
    values, places, end = given
    ax = P.Axes((.5, 2.5), (0, max(12, 1.2 * end)), within=Area(-6, -3, -4.4, 3))
    bars = ax.plot_bars(values)
    labels = bars.get_bar_labels(num_decimal_places=places if case != "apart" else 0)
    s = P.Scene(fps=10)
    s.add(ax, v, bars, labels)
    if case == "gone":
        s.play(P.FadeOut(labels))
    s.play(v.animate.set_value(float(end)))
    if said is None:
        s.to_wire()
        return
    with pytest.raises(ValueError, match=said):
        s.to_wire()


def test_a_top_and_a_label_go_where_the_bar_has_gone(tool) -> None:
    d = {1: 3., 2: -2.}
    v = P.ValueTracker(3.)
    for values in (d, {1: v.value, 2: -2.}):
        ax = P.Axes((.5, 2.5), (-4, 5), within=AREA)
        bars = ax.plot_bars(values)
        np.testing.assert_allclose(at_base(bars.top(1), ""), ax.c2p(1, 3), atol=1e-9)
        bars.shift(P.UP + P.RIGHT)
        bars[2].shift(P.LEFT)
        np.testing.assert_allclose(at_base(bars.top(1), ""), ax.c2p(1, 3) + P.UP + P.RIGHT, atol=1e-9)
        np.testing.assert_allclose(at_base(bars.top(2), ""), ax.c2p(2, -2) + P.UP, atol=1e-9)
        assert at_base(bars.get_bar_labels([1])[0].get_center(), "")[0] == pytest.approx(ax.c2p(1, 0)[0] + 1, abs=.06)
        P.VGroup(ax, bars).scale(.5).rotate(-P.PI / 2)
        x0, y0, x1, y1 = box(bars[1])
        np.testing.assert_allclose(at_base(bars.top(1), ""), (x1, (y0 + y1) / 2, 0), atol=1e-9)


def test_labels_of_a_plot_on_its_side_stand_past_the_ends_of_its_bars() -> None:
    d = {1: 3., 2: -2.}
    ax = P.Axes((.5, 2.5), (-4, 5), within=AREA)
    bars = ax.plot_bars(d)
    P.VGroup(ax, bars).rotate(-P.PI / 2)
    up, down = bars.get_bar_labels()
    assert box(up)[0] > box(bars[1])[2] and box(down)[2] < box(bars[2])[0]
    assert up.get_center()[1] == pytest.approx(bars[1].get_center()[1])


def test_the_label_of_a_moving_value_is_on_the_side_its_bar_goes(tool) -> None:
    ax = P.Axes((.5, 2.5), (-4, 5), within=AREA)
    for start in (3., -2., 0.):
        v = P.ValueTracker(start)
        moving, fixed = ax.plot_bars({1: v.value}), ax.plot_bars({1: start})
        a, b = (at_base([*m.get_corner(P.DL)[:2], *m.get_corner(P.UR)[:2]], "") for m in (
            moving.get_bar_labels(num_decimal_places=1)[0], fixed.get_bar_labels(num_decimal_places=1)[0]))
        assert (a[1], a[3]) == pytest.approx((b[1], b[3]), abs=1e-6)


@pytest.mark.parametrize("turned", [False, True])
def test_a_label_under_a_bar_that_goes_below_the_line_is_as_far_from_it_as_its_size_then(turned, release, pld_ir, tmp_path) -> None:
    v = P.ValueTracker(2500.)  # with a comma, which hangs lower, and more digits than it comes to
    ax = P.Axes((.5, 1.5), (-3000, 3000), within=AREA)
    bars = ax.plot_bars({1: v.value})
    if turned:
        P.VGroup(ax, bars).rotate(-P.PI / 2)
    label, = bars.get_bar_labels(num_decimal_places=0, buff=.1)
    low, high = P.Dot(label.live.get_corner(P.DL), key="low"), P.Dot(label.live.get_corner(P.UR), key="high")
    bars[1].node.key = "bar"
    s = Scene(fps=10)
    s.add(v, ax, bars, label, low, high)
    s.play(v.animate(run_time=.5).set_value(-75.))
    ev, k = _built(s, tmp_path, pld_ir), 0 if turned else 1
    for f, side in ((0, 1), (5, -1)):
        bar, near = _extent(ev, "bar", f), ev.points("low" if side > 0 else "high", f).mean(0)
        assert side * (near[k] - bar[k + 2 if side > 0 else k]) == pytest.approx(.1, abs=1e-3)


def test_the_places_asked_for_are_the_places_shown(tool) -> None:
    v = P.ValueTracker(3.)
    bars = P.Axes((.5, 2.5), (0, 5), within=AREA).plot_bars({1: v.value, 2: 4.})
    assert [m.num_decimal_places for m in bars.get_bar_labels([1], num_decimal_places=0)] == [0]
    assert [m.num_decimal_places for m in bars.get_bar_labels([1])] == [2]


# -- labels near the axes ------------------------------------------------------------------------
SMALL = {1: .9, 2: -.02, 3: .01, 4: -.4, 5: 0.}
SAW = {n: 2 / (math.pi * n) * (1 if n % 2 else -1) for n in range(1, 9)}
ROOMY = Area(-6.0, -3.0, 0.5, 1.0, "plot")


def drawn(ax) -> list:
    """The boxes of the lines, ticks and numbers of both axes."""
    lines = [np.array([*a.get_start()[:2], *a.get_end()[:2]], dtype=float) for a in (ax.x_axis, ax.y_axis)]
    return lines + [box(m) for a in (ax.x_axis, ax.y_axis) for m in (*a.ticks, *getattr(a, "numbers", ()))]


def meets(a, b, room=0.) -> bool:
    return all(a[i] < b[i + 2] + room and b[i] < a[i + 2] + room for i in (0, 1))


def struck(label, ax) -> bool:
    return any(meets(label, part, .019) for part in drawn(ax))


@pytest.mark.parametrize("turned", [False, True])
def test_a_label_near_the_axes_is_not_struck_by_them(turned) -> None:
    for d, x, y in ((SMALL, (0, 6), (-1, 1)), (SAW, P.bar_range(SAW), P.data_range(SAW, zero=True, headroom=.4)),
                    ({k: -v for k, v in SAW.items()}, P.bar_range(SAW), (-1, 1))):
        ax = P.Axes(x, y, within=ROOMY, numbers=True)
        bars = ax.plot_bars(d)
        if turned:
            P.VGroup(ax, bars).rotate(-P.PI / 2)
        made = bars.get_bar_labels(list(d)[:4], font_size=18)
        assert not any(struck(box(m), ax) for m in made)
        k = 1 if turned else 0
        for key, m in zip(d, made):  # over its bar still, and a wide bar's is over its middle
            assert abs(m.get_center()[k] - bars[key].get_center()[k]) < m.length_over_dim(k) / 2


def test_a_label_that_meets_nothing_is_over_the_middle_of_its_bar() -> None:
    d = {1: .5, 2: -.4, 3: .8}
    ax = P.Axes((0, 4), (-1, 1), within=AREA, numbers=True)
    bars = ax.plot_bars(d)
    for key, m in zip(d, bars.get_bar_labels(buff=.13)):
        assert m.get_center()[0] == pytest.approx(ax.c2p(key, 0)[0], abs=1e-9)
        near = box(m)[1] - ax.c2p(key, d[key])[1] if d[key] > 0 else ax.c2p(key, d[key])[1] - box(m)[3]
        assert near == pytest.approx(.13, abs=1e-9)


@pytest.mark.parametrize("key, values", [(1, np.linspace(-1, 1, 21)), (2, (.9, .2, .05, .01, 0., -.01, -.1, -.3, -.6, -.95))])
def test_a_label_that_follows_a_value_is_clear_of_the_axes_all_the_way(key, values, tool) -> None:
    v = P.ValueTracker(.6)
    ax = P.Axes((.5, 8.5), (-1.2, 1.2), within=ROOMY, numbers=True) if key == 1 else P.Axes(
        (0, 6), (-1.2, 1.2), within=ROOMY, numbers=True)
    label, = ax.plot_bars({key: v.value}).get_bar_labels()
    token = OWN_READS_LIVE.set(True)
    try:
        edges = [*label.get_corner(P.DL)[:2], *label.get_corner(P.UR)[:2]]
    finally:
        OWN_READS_LIVE.reset(token)
    for at in values:
        now = at_base(edges, "", lambda node, prop, at=at: (at, *node.current(prop)[1:]) if node is v.node else node.current(prop))
        assert not struck(now, ax), at
        end = ax.c2p(key, at)[1]
        assert now[1] > end - 1e-9 if at >= 0 else now[3] < end + 1e-9


def test_a_label_a_line_would_strike_is_refused_where_the_scene_shows_both() -> None:
    def made(axes: bool):
        ax = P.Axes(P.bar_range(SMALL), P.data_range(SMALL, zero=True), within=ROOMY, numbers=True)
        bars = ax.plot_bars(SMALL)
        s = P.Scene(fps=10)
        s.add(*[ax] * axes, bars, bars.get_bar_labels())
        return s

    made(False).to_wire()
    both = made(True)
    with pytest.raises(ValueError, match=r"the label of the bar 4 is struck by the x axis: leave more room for it, y_range=P\.data_"):
        both.to_wire()


def test_a_label_wider_than_its_bar_keeps_off_a_taller_one_beside_it() -> None:
    d = {k: k / 3 for k in range(-3, 0)}
    ax = P.Axes((-4, 0), (-1.5, 1.5), within=ROOMY)
    bars = ax.plot_bars(d)
    for m, left in zip(bars.get_bar_labels(font_size=26)[1:], (-3, -2)):
        assert not meets(box(m), box(bars[left]))

    def crowded(color):
        bars = P.Axes((-4, 0), (-1.5, 1.5), within=ROOMY).plot_bars({-3: -1., -2: -.5, -1: -1.})
        s = P.Scene(fps=10)
        s.add(bars, bars.get_bar_labels([-2], font_size=80, num_decimal_places=3, color=color))
        return s

    crowded(P.WHITE).to_wire()
    with pytest.raises(ValueError, match="bar -2 is hidden in part by the bar -3, of its own colour: make it smaller"):
        crowded(None).to_wire()


# -- in the built package ------------------------------------------------------------------------
def _built(s, tmp_path, pld_ir):
    from palladion.animation.tests.test_transform_owned_build import _run

    return _run(s, tmp_path, pld_ir)


def _extent(ev, key, frame):
    p = ev.points(key, frame)
    return np.array([*p.min(axis=0)[:2], *p.max(axis=0)[:2]])


def test_bars_follow_a_value_and_grow_from_the_line_they_stand_on(release, pld_ir, tmp_path) -> None:
    p = P.ValueTracker(.2, key="p")
    live = {k: P.expr.exp(math.log(math.comb(6, k)) + k * P.expr.log(p.value) + (6 - k) * P.expr.log(1 - p.value))
            for k in range(7)}
    d = {1: 2., 2: -1.}
    ax, low = axes(chances(6, .2), chances(6, .8)), axes(d)
    bars, fixed = ax.plot_bars(live, key="b"), low.plot_bars(d, key="f")
    tag = P.Dot(key="tag").move_to(bars.top(3))
    s = Scene(fps=30)
    s.add(p, ax, low)
    s.play(P.GrowBars(bars, run_time=.5, rate_func=P.linear), P.GrowBars(fixed, run_time=.5, rate_func=P.linear))
    s.play(p.animate(run_time=.5, rate_func=P.linear).set_value(.8), P.FadeIn(tag))
    s.wait(.1)
    ev = _built(s, tmp_path, pld_ir)
    for f, u in ((0, 0.), (6, .4), (15, 1.)):
        for k in (1, 2):
            a, b = low.c2p(k - .425, 0)[:2], low.c2p(k + .425, u * d[k])[:2]
            np.testing.assert_allclose(_extent(ev, f"f.bar.{k}", f), [*np.minimum(a, b), *np.maximum(a, b)], atol=1e-4)
    for f, q in ((15, .2), (20, .4), (31, .8)):
        for k, v in chances(6, q).items():
            np.testing.assert_allclose(_extent(ev, f"b.bar.{k}", f), [*ax.c2p(k - .425, 0)[:2], *ax.c2p(k + .425, v)[:2]],
                                       atol=1e-4)
        np.testing.assert_allclose(ev.points("tag", f).mean(0)[:2], ax.c2p(3, chances(6, q)[3])[:2], atol=1e-3)


def _skyline(ev, prefix, frame, ax):
    """The height drawn over the axis at x, in the axes' units, from the shapes themselves."""
    shapes = []
    for key, node in ev.ids.items():
        if key.startswith(prefix):
            pts = ev.points(key, frame)[:, :2]
            shapes.append(pts)

    def at(x):
        X = ax.c2p(x, 0)[0]
        tops = [0.]
        for pts in shapes:
            for a, b in zip(pts, pts[1:]):
                if min(a[0], b[0]) <= X <= max(a[0], b[0]) and abs(a[0] - b[0]) > 1e-9:
                    tops.append(float(ax.p2c((X, a[1] + (b[1] - a[1]) * (X - a[0]) / (b[0] - a[0]), 0))[1]))
        return max(tops)

    return at


@pytest.mark.parametrize("n, m", [(10, 40), (40, 10), (10, 1000), (900, 1000), (4, 6)])
def test_a_change_of_number_goes_from_one_picture_to_the_other_in_place(n, m, release, pld_ir, tmp_path) -> None:
    """At its first frame the drawn change is the first bars, at its last the second, and each
    piece stands over its own part of the axis all the way."""
    a, b = shares(n, .4), shares(m, .4)
    ax = axes(a, b, trim=.002)
    first, second = ax.plot_bars(a, color=P.RED, key="a"), ax.plot_bars(b, color=P.BLUE, fill_opacity=.5, key="b")
    plot = P.VGroup(ax, first, second)
    s = Scene(fps=30)
    s.add(ax, first)
    s.play(plot.animate(run_time=.2).shift(.5 * P.RIGHT))
    change = P.ReplacementTransform(first, second, run_time=1, rate_func=P.linear, key="c")
    s.play(change)
    s.wait(.1)
    ev = _built(s, tmp_path, pld_ir)
    moved = axes(a, b, trim=.002).shift(.5 * P.RIGHT)
    look = np.linspace(ax.x_range[0], ax.x_range[1], 397)[1:-1]

    def heights(d, x):
        step = 1 / (len(d) - 1)
        k = round(x / step) * step
        w = 1. if len(d) > 300 else .85
        return next((v for q, v in d.items() if abs(q - k) < 1e-9 and abs(x - q) < w * step / 2 - 1e-6), 0.)

    start, end = _skyline(ev, "c.morph.", 6, moved), _skyline(ev, "c.morph.", 36, moved)
    clear_of_edges = [x for x in look if all(abs(abs(x / st - round(x / st)) - e) > .02 for st in (1 / n, 1 / m)
                                            for e in (.425, .5))]
    assert len(clear_of_edges) > 40
    for x in clear_of_edges:
        assert start(x) == pytest.approx(heights(a, x), abs=2e-3), x
        assert end(x) == pytest.approx(heights(b, x), abs=2e-3), x
    middle = _extent(ev, next(k for k in ev.ids if k.startswith("c.morph.")), 20)
    assert middle[0] >= moved.c2p(ax.x_range[0], 0)[0] - 1e-3


def test_changes_follow_one_another_and_a_group_that_held_the_old_bars_moves_the_new(release, pld_ir, tmp_path) -> None:
    """A dimmed bar is dimmed where its pieces begin; the next change starts from the bars the
    last one left; a move of the plot takes the bars now in it."""
    sets = [shares(n, .4) for n in (5, 20, 10)]
    ax = axes(*sets)
    a, b, c = (ax.plot_bars(d, key=k) for d, k in zip(sets, "abc"))
    plot = P.VGroup(ax, a)
    s = Scene(fps=30)
    s.timeline = P.Sequential(
        P.Add(plot), P.GrowBars(a, run_time=.2), a.select(lambda k: k > .5).animate(run_time=.2).set_opacity(.3),
        P.ReplacementTransform(a, b, run_time=.5, key="first"), P.ReplacementTransform(b, c, run_time=.5, key="second"),
        plot.animate(run_time=.2).shift(P.UP), P.Wait(.1))
    ev = _built(s, tmp_path, pld_ir)
    dim = {round(ev.style(k, 13)[3], 2) for k in ev.ids if k.startswith("first.morph.") and
           _extent(ev, k, 12)[0] > ax.c2p(.5, 0)[0]}
    assert dim and max(dim) < .5
    tops = {round(float(_extent(ev, k, 27)[3]), 3) for k in ev.ids if k.startswith("second.morph.")}
    assert round(float(ax.c2p(0, max(sets[1].values()))[1]), 3) in tops
    end = len(ev.frames) - 1
    top = ax.c2p(.4, sets[2][.4])
    assert ev.visible("c.bar.0.4", end) and not ev.visible("a.bar.0.4", end) and not ev.visible("b.bar.0.4", end)
    np.testing.assert_allclose(_extent(ev, "c.bar.0.4", end)[3], top[1] + 1, atol=1e-4)


def test_plain_reads_after_the_plays_answer_where_the_bars_are() -> None:
    a, b = shares(4), shares(8)
    ax = axes(a, b)
    first, second = ax.plot_bars(a), ax.plot_bars(b)
    want = box(second[.5])
    s = Scene(fps=30)
    s.add(ax)
    s.play(P.GrowBars(first))
    np.testing.assert_allclose(box(first[.5])[2:], ax.c2p(.5 + .85 / 8, a[.5])[:2], atol=1e-9)
    s.play(P.ReplacementTransform(first, second))
    np.testing.assert_allclose(box(second[.5]), want, atol=1e-9)
    np.testing.assert_allclose(second.top(.5), ax.c2p(.5, b[.5]))


def test_named_bars_change_by_name(release, pld_ir, tmp_path) -> None:
    a, b = {"red": 3., "green": 2., "blue": 1.}, {"red": 1., "blue": 3.}
    ax = P.Axes(P.bar_range(a), (0, 3), within=AREA)
    bx = P.Axes(P.bar_range(b), (0, 3), within=AREA)
    first, second = ax.plot_bars(a, key="a"), bx.plot_bars(b, key="b")
    s = Scene(fps=30)
    s.add(first)
    s.play(P.ReplacementTransform(first, second, run_time=.5, rate_func=P.linear, key="c"))
    s.wait(.1)
    ev = _built(s, tmp_path, pld_ir)
    ends = {tuple(np.round([*_extent(ev, k, 0), *_extent(ev, k, 15)], 2)) for k in ev.ids if k.startswith("c.morph.")}
    want = {tuple(np.round([*box(first[k]), *(box(second[k]) if k in b else [*box(first[k])[:3], box(first[k])[1]])], 2))
            for k in a}
    assert ends == want


def test_names_in_another_order_come_and_go_each_in_its_place(release, pld_ir, tmp_path) -> None:
    a, b = {"walk": 3., "bus": 2., "car": 1.}, {"tram": 2., "car": 3., "walk": 1.}
    ax = P.Axes(P.bar_range([a, b]), (0, 3), within=AREA)
    first, second = ax.plot_bars(a, key="a"), ax.plot_bars(b, key="b")
    s = Scene(fps=30)
    s.add(first)
    s.play(P.ReplacementTransform(first, second, run_time=.5, rate_func=P.linear, key="c"))
    s.wait(.1)
    ev = _built(s, tmp_path, pld_ir)
    seen = {}
    for k in ev.ids:
        if k.startswith("c.morph."):
            e = [_extent(ev, k, f) for f in (0, 7, 15)]
            np.testing.assert_allclose([v[[0, 2]] for v in e], [e[0][[0, 2]]] * 3, atol=1e-4)  # none goes along the axis
            seen[round(float(ax.p2c((e[0][[0, 2]].mean(), 0, 0))[0]))] = [
                round(float(ax.p2c((0, v[3], 0))[1]), 3) for v in (e[0], e[2])]
    assert seen == {0: [3, 1], 1: [2, 0], 2: [1, 3], 3: [0, 2]}


@pytest.mark.parametrize("counts", [(2, 2), (2, 3)])
@pytest.mark.parametrize("how", ["between", "in front", "over it by z_index"])
def test_what_lies_between_bars_stays_between_them_as_they_change(counts, how, pld_ir, tmp_path) -> None:  # noqa: F811
    """What draws the leftmost bar lies where the first old one lay, the rightmost where the last lay."""
    a, b = ({(k + .5) / n: 1. for k in range(n)} for n in counts)
    ax = axes(a, b)
    first, second, dot = ax.plot_bars(a), ax.plot_bars(b), P.Dot(key="dot")
    s = Scene(fps=30)
    if how == "over it by z_index":
        dot.set_z_index(2), first[.75].set_z_index(4)
    s.add(*((first[.25], dot, first[.75]) if how == "between" else (first, dot)))
    s.play(P.ReplacementTransform(first, second))
    ev = Evaluated(pld_ir, s, tmp_path)
    for f in (0, 15, 30):
        drawn = outlines(ev, f)
        x = [points[:, 0].mean() for _, points, _ in drawn]
        over = [i for i, *_ in drawn].index(ev.index[id(dot.node)])
        assert x.index(min(x)) < over and (x.index(max(x)) > over) == (how != "in front"), (f, x, over)


def test_bars_of_another_number_change_one_after_another_where_asked(release, pld_ir, tmp_path) -> None:
    ax = P.Axes((-.5, 1.5), (0, 4), within=AREA)
    first, second = ax.plot_bars({0: 1., 1: 1.}, key="a"), ax.plot_bars({-.25: 3., .25: 3., .75: 3., 1.25: 3.}, key="b")
    s = Scene(fps=30)
    s.add(first)
    s.play(P.ReplacementTransform(first, second, run_time=1, rate_func=P.linear, lag_ratio=1, key="c"))
    s.wait(.1)
    ev = _built(s, tmp_path, pld_ir)
    tops = [[round(float(ax.p2c((0, _extent(ev, k, f)[3], 0))[1]), 2) for f in (0, 15, 30)]
            for k in sorted(k for k in ev.ids if k.startswith("c.morph."))]
    n = len(tops)
    assert n == 4
    assert tops == [[1, round(1 + 2 * min(max(.5 * n - i, 0), 1), 2), 3] for i in range(n)]


def test_bars_of_a_plot_on_its_side_grow_from_the_line_they_stand_on(release, pld_ir, tmp_path) -> None:
    ax = P.Axes((.5, 2.5), (0, 4), within=AREA)
    made = ax.plot_bars({1: 3., 2: 2.}, key="before")
    P.VGroup(ax, made).rotate(-P.PI / 2)
    after = ax.plot_bars({1: 3., 2: 2.}, key="after")
    s = Scene(fps=30)
    s.play(P.GrowBars(made, run_time=.5, rate_func=P.linear), P.GrowBars(after, run_time=.5, rate_func=P.linear))
    s.wait(.1)
    ev = _built(s, tmp_path, pld_ir)
    for name in ("before", "after"):
        for f, u in ((0, 0.), (6, .4), (15, 1.)):
            for k, v in ((1, 3.), (2, 2.)):
                a, b = ax.c2p(k - .425, 0)[:2], ax.c2p(k + .425, u * v)[:2]
                np.testing.assert_allclose(_extent(ev, f"{name}.bar.{k}", f), [*np.minimum(a, b), *np.maximum(a, b)],
                                           atol=1e-4)
    slanting = ax.plot_bars({1: 3.}).rotate(.3)
    s = Scene(fps=30)
    s.play(P.GrowBars(slanting))
    with pytest.raises(ValueError, match="slanting line: grow them first"):
        s.to_wire()


def test_with_bars_below_zero_the_numbers_lie_along_the_bottom_and_a_line_marks_zero() -> None:
    d = {-2: -1., -1: .5, 0: 2., 1: -1.5}
    ax = axes(d)
    bars = ax.plot_bars(d)
    low = ax.y_range[0]
    assert ax.x_axis.n2p(0)[1] == pytest.approx(ax.c2p(0, low)[1])
    np.testing.assert_allclose(box(ax.zero_line), [*ax.c2p(-2.5, 0)[:2], *ax.c2p(1.5, 0)[:2]], atol=1e-9)
    assert box(bars[-2])[3] == pytest.approx(ax.c2p(0, 0)[1])
    for m in ax.x_axis.numbers:
        assert box(m)[3] < box(bars)[1]
    down = axes({1: -1., 2: -3.})
    assert all(box(m)[1] > down.c2p(1, 0)[1] for m in down.x_axis.numbers) and not hasattr(down, "zero_line")
    assert not hasattr(axes(chances(4)), "zero_line")


def test_names_stand_on_one_line_whatever_their_letters() -> None:
    class Tall(Letters):
        def ink_box(self, request):
            x0, _, x1, _ = super().ink_box(request)
            return x0, -.2 if "g" in request.source else 0., x1, .7 if "k" in request.source else .5

    d = {"walk": 1, "car": 2, "grown": 3}
    with using_measure_provider(Tall()):
        ax = P.Axes(P.bar_range(d), P.data_range(d, zero=True), within=AREA, axis_config={"font_size": 20})
        bases = [box(m)[1] - m.ink_box()[1] for m in ax.x_axis.labels]
        assert max(bases) - min(bases) < 1e-9 and max(box(m)[3] for m in ax.x_axis.labels) < ax.c2p(0, 0)[1] - .1


def test_a_bar_chart_takes_manims_arguments_and_is_axes_with_bars() -> None:
    chart = P.BarChart([3, 5, 2], bar_names=["a", "b", "c"], y_range=[0, 6, 2], x_length=6, y_length=4, key="chart")
    assert chart.bars["b"] is chart.bars[1] and [m.node.source for m in chart.x_axis.labels] == ["a", "b", "c"]
    np.testing.assert_allclose(box(chart.bars["b"]), [*chart.c2p(.7, 0)[:2], *chart.c2p(1.3, 5)[:2]], atol=1e-9)
    assert written(chart.y_axis) == ["0", "2", "4", "6"] and len({b.get_color() for b in chart.bars}) == 3
    assert [m.node.source for m in chart.get_bar_labels()] == ["3", "5", "2"]
    more = chart.plot_bars([1, 6, 4])
    assert more.values == {"a": 1, "b": 6, "c": 4} and [b.get_color() for b in more] == [b.get_color() for b in chart.bars]
    chart.change_bar_values([1, 6, 4])
    assert box(chart.bars["c"])[3] == pytest.approx(chart.c2p(2, 4)[1]) and chart.bars in chart.submobjects
    with pytest.raises(NotImplementedError, match="ReplacementTransform"):
        chart.animate.change_bar_values([1, 1, 1])
    fitted = P.BarChart({"a": 1, "b": -2}, within=AREA)
    inside(fitted, AREA)
    assert fitted.y_range[0] == -2 and P.BarChart([1, 2]).bars[1].height > 0
    with pytest.raises(ValueError, match="2 values for 3 names"):
        chart.plot_bars([1, 2])


def test_a_chart_on_screen_changes_its_bars_twice_moves_and_leaves(release, pld_ir, tmp_path) -> None:
    chart = P.BarChart({"walk": 12, "bus": 7, "car": 3}, y_range=(0, 15), within=AREA, key="chart")
    labels = chart.get_bar_labels()
    s = Scene(fps=30)
    s.add(chart, labels)
    more = chart.plot_bars({"walk": 14, "bus": 9, "car": 2}, key="more")
    last = chart.plot_bars({"walk": 5, "bus": 6, "car": 7}, key="last")
    s.play(P.ReplacementTransform(chart.bars, more), P.ReplacementTransform(labels, more.get_bar_labels(font_size=24)))
    s.play(P.ReplacementTransform(more, last))
    s.play(chart.animate(run_time=.2).shift(.5 * P.DOWN))
    s.wait(.1)
    s.play(P.FadeOut(chart, run_time=.2))
    ev = _built(s, tmp_path, pld_ir)
    np.testing.assert_allclose(_extent(ev, "last.bar.walk", len(ev.frames) - 8)[3], chart.c2p(1, 5)[1] - .5, atol=1e-4)
    assert not ev.visible("last.bar.walk", len(ev.frames) - 1)
