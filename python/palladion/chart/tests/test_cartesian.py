"""Coordinates and spacing read from built geometry, not the layout planner."""

from itertools import combinations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.rate import linear


def projected(chart, xy):
    bounds = [chart.x_ticks, chart.y_ticks]
    return np.array([size * ((v - ticks[0]) / (ticks[-1] - ticks[0]) - .5)
                     for size, ticks, v in zip((8, 5), bounds, xy)])


def evaluate(chart, tmp, pld_ir):
    scene = P.Scene(fps=30)
    scene.add(chart)
    for k, label in chart.labels.items():
        for side, direction in (("lo", P.DL), ("hi", P.UR)):
            scene.add(P.Dot(key=f"{side}.{k}").move_to(label.live.get_corner(direction)))
    scene.timeline = P.Sequential(chart.advance(), chart.advance(),
                                  chart.phase.animate(run_time=2, rate_func=linear).set_value(0), P.Wait(.2))
    return _run(scene, tmp, pld_ir)


def check_labels(ev, chart, frame):
    boxes = []
    for key, text in chart.labels.items():
        if not ev.visible(text.node.key, frame):
            continue
        lo, hi = [ev.points(f"{side}.{key}", frame).mean(0)[:2] for side in ("lo", "hi")]
        assert lo[0] > 4 and -2.50001 <= lo[1] < hi[1] <= 2.50001
        boxes.append((lo, hi))
    for (lo, hi), (other_lo, other_hi) in combinations(boxes, 2):
        assert np.any(hi + .079 < other_lo) or np.any(other_hi + .079 < lo), frame


def test_scatter_crossing_reorder_entry_and_return(release, pld_ir, tmp_path):
    from palladion.chart import ScatterPlot

    states = ({"North": (1, 4), "South": (5, -2), "West": (3, -2)},
              {"South": (1, 4), "North": (5, -2), "East": (4, -2)},
              {"North": (4, 4), "East": (2, 4), "West": (3, 4)})
    chart = ScatterPlot(*states, key="map", width=8, height=5)
    ev = evaluate(chart, tmp_path, pld_ir)
    assert set(chart.markers) == {"North", "East", "South", "West"}
    for f in range(121):
        phase = min(f, 120 - f) / 30
        i = min(1, int(phase))
        u = phase - i
        a, b = states[i:i + 2]
        for k, dot in chart.markers.items():
            alpha = (1 - u) * (k in a) + u * (k in b)
            assert ev.visible(dot.node.key, f) == ev.visible(chart.labels[k].node.key, f) == (alpha > 0)
            if not alpha:
                continue
            xy = (1 - u) * np.asarray(a.get(k, b.get(k))) + u * np.asarray(b.get(k, a.get(k)))
            actual = ev.points(dot.node.key, f).mean(0)[:2]
            np.testing.assert_allclose(actual, projected(chart, xy), atol=1e-6)
            assert float.fromhex(ev.node(dot.node.key, f)["opacity"]) == pytest.approx(alpha)
        check_labels(ev, chart, f)


def test_line_revisions_preserve_breakpoints_not_indices(release, pld_ir, tmp_path):
    from palladion.chart import LineChart

    first = [(0, 0), (1, 4), (4, 0)]
    last = [(0, 3), (3, 1), (4, 2)]
    chart = LineChart({"f": first}, {"f": last}, {"f": first}, width=8, height=5, key="chart")
    ev = evaluate(chart, tmp_path, pld_ir)
    for f in range(121):
        u = 1 - abs(f % 60 - 30) / 30
        path = ev.points(chart.lines["f"].node.key, f)
        # End points of each cubic segment in an open polyline.
        got = np.vstack([path[0], path[3::4]])[:, :2]
        want = [projected(chart, (x, (1 - u) * np.interp(x, *zip(*first)) + u * np.interp(x, *zip(*last))))
                for x in (0, 1, 3, 4)]
        np.testing.assert_allclose(got, want, atol=1e-6)
        check_labels(ev, chart, f)


@pytest.mark.parametrize("bad", [[(0, 1)], [(1, 3), (1, 2)], [(0, 1), (4, float("nan"))]])
def test_line_does_not_invent_samples(bad, release):
    from palladion.chart import LineChart

    with pytest.raises(ValueError):
        LineChart({"data": bad})


def test_no_silent_extrapolation(release):
    from palladion.chart import LineChart

    with pytest.raises(ValueError, match="domain"):
        LineChart({"x": [(0, 0), (3, 4)]}, {"x": [(1, 1), (3, 2)]})


def test_a_large_offset_preserves_small_differences(release):
    from palladion.chart import ScatterPlot

    c = ScatterPlot({"A": (1980, 2100001), "B": (2020, 2100003)}, width=9)
    for ticks, labels, low, high in [(c.x_ticks, c.x_tick_labels, 1980, 2020),
                                     (c.y_ticks, c.y_tick_labels, 2100001, 2100003)]:
        assert ticks[0] <= low < high <= ticks[-1]
        assert ticks[-1] - ticks[0] <= 2 * (high - low)
        assert len(ticks) == len({label.text for label in labels}) >= 2


def test_an_absent_mark_cannot_push_a_visible_label_at_a_cut(release, pld_ir, tmp_path):
    from palladion.chart import ScatterPlot

    # The hidden series must not jump from one side of the remaining
    # label to the other at the exact instant its opacity hits zero.
    states = ({"A": (0, 0), "B": (1, 9)}, {"A": (0, 0)}, {"A": (0, 0), "B": (1, -8)})
    chart = ScatterPlot(*states, key="test", height=5)
    ev = evaluate(chart, tmp_path, pld_ir)
    y = [ev.points("lo.A", f).mean(0)[1] for f in range(121)]
    for f in (30, 90):
        assert abs((y[f] - y[f-1]) - (y[f-1] - y[f-2])) < 1e-6
        assert abs((y[f+1] - y[f]) - (y[f+2] - y[f+1])) < 1e-6


def test_direct_labels_settle_in_the_vertical_order_of_their_endpoints(release, pld_ir, tmp_path):
    from palladion.chart import LineChart

    states = [{"cloud": [(0, 2), (6, a)], "b": [(0, 3), (6, b)], "c": [(0, 4), (6, c)]}
              for a, b, c in ((2, 4, 6), (6, 4, 2), (4, 2, 6))]
    chart = LineChart(*states, width=8, height=5, key="reorder")
    ev = evaluate(chart, tmp_path, pld_ir)
    for f in range(121):
        check_labels(ev, chart, f)
        if f % 30 == 0:
            order = sorted(chart.labels, key=lambda k: ev.points("lo." + k, f).mean(0)[1])
            data = states[min(f, 120-f) // 30]
            assert order == sorted(data, key=lambda k: data[k][-1][1])


def test_line_can_enter_after_two_absent_stages_then_gain_a_knot(release, pld_ir, tmp_path):
    from palladion.chart import LineChart

    chart = LineChart({}, {}, {"a": [(0, 1), (2, 1)]},
                      {"a": [(0, 0), (1, 2), (2, 0)]}, key="entry")
    scene = P.Scene(fps=30)
    scene.add(chart)
    scene.timeline = P.Sequential(*(chart.advance() for _ in range(3)), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    line = chart.lines["a"].node.key
    assert not ev.visible(line, 30)
    for frame, mid in ((45, 1.), (60, 1.), (75, 1.5), (90, 2.)):
        np.testing.assert_allclose(ev.points(line, frame)[3, :2], projected(chart, (1, mid)), atol=1e-6)


def test_coordinate_annotation_under_panel_placement(release, pld_ir, tmp_path):
    from palladion.chart import ScatterPlot

    panel = ScatterPlot({"A": (3, -7), "B": (6, -1)}, {"B": (3, -7), "A": (6, -1)}, key="scatter")
    panel.shift((1, -2, 0))
    scene = P.Scene(fps=30)
    t = panel.phase.value
    scene.add(panel, P.Dot(panel.c2p(3 + 3*t, -7 + 6*t), key="anchor"))
    scene.timeline = P.Sequential(panel.advance(), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    for f in range(31):
        np.testing.assert_allclose(ev.points("anchor", f).mean(0),
                                   ev.points(panel.markers["A"].node.key, f).mean(0), atol=1e-6)


def test_neighbouring_panels_reserve_both_passing_lanes(release, pld_ir, tmp_path):
    from palladion.chart import ScatterPlot

    a, b = ({"High": (1, 10), "Low": (0, -10)}, {"Low": (1, 10), "High": (0, -10)})
    chart = ScatterPlot(a, b, a, width=8, key="panel")
    ev = evaluate(chart, tmp_path, pld_ir)
    for f in range(121):
        for k in a:
            assert ev.points("hi." + k, f).mean(0)[0] <= 4 + chart.right_margin + 1e-6
    for label in chart.x_tick_labels + chart.y_tick_labels:
        assert label.get_left()[0] >= -4 - chart.left_margin - 1e-6
        assert label.get_right()[0] <= 4 + chart.right_margin + 1e-6


@pytest.mark.parametrize("lo,hi", [(999980., 1000005.), (1e15, 1e15 + 1)])
def test_tick_values_and_positions_agree_even_at_suffix_or_precision_limits(lo, hi, release, pld_ir, tmp_path):
    from decimal import Decimal

    from palladion.chart import ScatterPlot

    panel = ScatterPlot({"A": (0, lo), "B": (1, hi)}, key="limits")
    scene = P.Scene(fps=30)
    scene.add(panel)
    scene.timeline = P.Wait(.2)
    ev = _run(scene, tmp_path, pld_ir)
    ticks = panel.y_ticks
    interval = min(np.diff(ticks))
    for i, (tick, label) in enumerate(zip(ticks, panel.y_tick_labels, strict=True)):
        # Project the tick's actual value, not its ordinal on a nominally uniform grid.
        expected_y = projected(panel, (0., tick))[1]
        np.testing.assert_allclose(ev.points(f"limits.y.rule.{i}", 0)[:, 1], expected_y, atol=1e-6)
        number = label.text
        exponent = {"k": 3, "M": 6, "B": 9, "T": 12}.get(number[-1], 0)
        shown = Decimal(number[:-1] if exponent else number).scaleb(exponent)
        assert abs(shown - Decimal.from_float(tick)) < .001 * interval


def test_refining_a_line_preserves_midslope_when_axis_units_differ(release, pld_ir, tmp_path):
    from palladion.chart import LineChart

    first = [(0., 0.), (1e200, 1e-200)]
    last = [(0., 0.), (5e199, 0.), (1e200, 1e-200)]
    panel = LineChart({"A": first}, {"A": last}, key="slope")
    scene = P.Scene(fps=30)
    scene.add(panel)
    scene.timeline = P.Sequential(panel.advance(), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    for f in (0, 15, 30):
        expected = projected(panel, (5e199, 5e-201 * (1 - f / 30)))
        np.testing.assert_allclose(ev.points("slope.line.A", f)[3, :2], expected, atol=1e-6)


def test_absent_at_exact_phase_after_a_long_sequence(release, pld_ir, tmp_path):
    from palladion.chart import ScatterPlot

    panel = ScatterPlot(*([{"A": (1., 1.)}] * 15 + [{}] * 8), key="long")
    scene = P.Scene(fps=30)
    scene.add(panel)
    scene.timeline = P.Sequential(panel.phase.animate(run_time=1, rate_func=linear).set_value(15), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    for mark in (panel.markers["A"], panel.labels["A"]):
        assert float.fromhex(ev.node(mark.node.key, 29)["opacity"]) == pytest.approx(.5)
        assert not ev.visible(mark.node.key, 30)
        assert float.fromhex(ev.node(mark.node.key, 30)["opacity"]) == 0.


def test_an_extra_knot_does_not_bend_a_line_near_a_large_offset(release, pld_ir, tmp_path):
    from palladion.chart import LineChart

    low = 1e15
    panel = LineChart({"A": [(0, low), (1, low + 1)]},
                      {"A": [(0, low), (1/16, low + 1), (1, low)]}, key="offset")
    scene = P.Scene(fps=30)
    scene.add(panel)
    scene.timeline = P.Sequential(panel.advance(), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    path = ev.points("offset.line.A", 0)
    np.testing.assert_allclose(path[3], path[0] + (path[-1] - path[0])/16, atol=1e-6)
