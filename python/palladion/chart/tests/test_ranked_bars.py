"""Cold evaluation of the actual bar and text geometry, move by move."""

from itertools import combinations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.rate import linear


def test_identity_scale_and_label_clearance_across_two_revisions(release, pld_ir, tmp_path):
    from palladion.chart import RankedBars

    revisions = ({"Hillside": 6, "Park": 3, "Lake": 1},
                 {"Lake": 7, "Park": 4, "Hill": 3, "Hillside": 2},
                 {"Park": 5, "Hillside": 4, "Lake": -2})
    chart = RankedBars(*revisions, key="counts", width=7, height=4)
    s = P.Scene(fps=30)
    s.add(chart)
    keys = list(dict.fromkeys(k for rev in revisions for k in rev))
    for k in keys:
        for part, handle in (("bar", chart.bars[k]), ("name", chart.labels[k])):
            for corner, direction in (("lo", P.DL), ("hi", P.UR)):
                s.add(P.Dot(key=f"{k}.{part}.{corner}").move_to(handle.live.get_corner(direction)))
    s.timeline = P.Sequential(chart.advance(run_time=3, rate_func=linear),
                              chart.advance(run_time=3, rate_func=linear), P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)

    def box(k, part, frame):
        return np.array([ev.points(f"{k}.{part}.{side}", frame).mean(0)[:2] for side in ("lo", "hi")])

    assert chart.ticks[0] <= -2 and chart.ticks[-1] >= 7 and 0 in chart.ticks
    assert len(chart.ticks) > 2
    unit = 7 / (chart.ticks[-1] - chart.ticks[0])
    zero = -3.5 - chart.ticks[0] * unit
    for f in range(181):
        stage = min(1, f // 90)
        before, after = revisions[stage:stage+2]
        t = f / 90 - stage
        labels = {}
        for k in keys:
            bar, name = box(k, "bar", f), box(k, "name", f)
            alpha = float.fromhex(ev.node(chart.labels[k].node.key, f)["opacity"])
            assert alpha == pytest.approx(float.fromhex(ev.node(chart.bars[k].node.key, f)["opacity"]))
            assert ev.visible(chart.labels[k].node.key, f) == (alpha > 0)
            assert ev.visible(chart.bars[k].node.key, f) == (alpha > 0)
            if k in before and k in after:
                assert alpha == 1.
                value = (1-t)*before[k] + t*after[k]
                np.testing.assert_allclose(bar[:, 0], sorted([zero, zero + unit * value]), atol=1e-6)
            if alpha > 0:
                labels[k] = name
                assert name[:, 1].mean() == pytest.approx(bar[:, 1].mean(), abs=1e-5)
                assert name[1, 0] < -3.5
        if f % 90 == 0:
            assert sorted(labels, key=lambda k: -labels[k][0, 1]) == list(revisions[f // 90])
        for a, b in combinations(labels.values(), 2):
            assert np.any((a[1] < b[0]) | (b[1] < a[0])), (f, a, b)


@pytest.mark.parametrize("width", [4., 2., 1.2])
def test_tick_ink_is_distinct_and_separated_with_large_signed_values(width, release, pld_ir, tmp_path):
    from palladion.chart import RankedBars

    chart = RankedBars({"one": -2000000., "two": 8500000.}, key="orders", width=width)
    s = P.Scene(fps=10)
    s.add(chart)
    for i, label in enumerate(chart.tick_labels):
        for side, direction in (("lo", P.LEFT), ("hi", P.RIGHT)):
            s.add(P.Dot(key=f"{side}{i}").move_to(label.live.get_critical_point(direction)))
    s.timeline = P.Sequential(P.Wait(.2))
    ev = _run(s, tmp_path, pld_ir)
    assert len(chart.ticks) == len({label.text for label in chart.tick_labels})
    for i in range(1, len(chart.ticks)):
        left = ev.points(f"lo{i}", 0).mean(0)[0]
        right = ev.points(f"hi{i-1}", 0).mean(0)[0]
        assert left - right >= .08


def test_non_mapping_cannot_accidentally_collapse_duplicate_categories(release):
    from palladion.chart import RankedBars

    with pytest.raises(TypeError, match="mapping"):
        RankedBars([("item", 3), ("item", 4)])


@pytest.mark.parametrize("kind", ["flex", "grid"])
def test_layout_keeps_the_plot_together(kind, release):
    from palladion.chart import RankedBars
    from palladion.layout import Flex, Grid
    from palladion.layout.tests.wire import Package

    chart = RankedBars({"A": 10, "B": 9}, key="counts")
    box = Flex(chart, key="box") if kind == "flex" else Grid(chart, columns=2, key="box")
    scene = P.Scene(fps=30)
    scene.add(box)
    package = Package(scene.to_wire())
    assert package.children("box") == ["counts"]
    assert package.children("counts") == [n.key for n in chart.family_nodes()]


@pytest.mark.parametrize("focus, a, b", [("A", 10, 1), (None, -1, -9)])
def test_passing_bar_keeps_both_endpoints_and_identifies_its_name(focus, a, b, release, pld_ir, tmp_path):
    from palladion.chart import RankedBars

    # In the first case the shorter A used to disappear behind B. In the
    # second the bars meet at the same negative value in the same color.
    start = {"A": a, "B": 9 if focus else b}
    end = {"B": a, "A": b}
    chart = RankedBars(start, end, start, key="counts", focus=focus, width=7)
    scene = P.Scene(fps=30)
    scene.add(chart)
    for k, label in chart.labels.items():
        for side, direction in (("left", P.LEFT), ("right", P.RIGHT)):
            scene.add(P.Dot(key=f"{k}.{side}").move_to(label.live.get_critical_point(direction)))
    scene.timeline = P.Sequential(chart.advance(), chart.advance(), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    unit = 7 / (chart.ticks[-1] - chart.ticks[0])
    for f, outer, inner in [(15, "A", "B"), (45, "B", "A")]:
        front, back = chart.bars[outer].node.key, chart.bars[inner].node.key
        paint = ev.drawn(f)
        assert paint.index(front) > paint.index(back)
        ribbon, body = ev.points(front, f), ev.points(back, f)
        stroke, = ev.prop(front, "stroke_width", f)
        assert stroke > 0 and ev.style(front, f)[7] == 1
        assert not np.array_equal(ev.style(front, f)[4:7], ev.style(back, f)[:3])
        assert 0 < np.ptp(ribbon[:, 1]) + stroke < np.ptp(body[:, 1]) / 2
        pin, badge = f"counts.pin.{outer}", f"counts.badge.{outer}"
        assert paint.index(pin) > paint.index(front) and badge in paint
        tip, tag = ev.points(pin, f), ev.points(badge, f)
        for key in (pin, badge):
            np.testing.assert_allclose(ev.style(key, f)[:4], ev.style(front, f)[:4])
        # The two emblems match, lie between the names and at the true
        # endpoint, and leave part of the back bar exposed even at a tie.
        np.testing.assert_allclose(tip - tip[0], tag - tag[0], atol=1e-6)
        assert ev.points(f"{outer}.right", f)[:, 0].mean() < tag[:, 0].min()
        assert ev.points(f"{inner}.left", f)[:, 0].mean() > tag[:, 0].max()
        value = (start[outer] + end[outer]) / 2
        assert (tip[:, 0].min() + tip[:, 0].max()) / 2 == pytest.approx(-3.5 + (value - chart.ticks[0]) * unit)
        assert body[:, 1].min() < tip[:, 1].min() < tip[:, 1].max() < body[:, 1].max()


def test_layout_does_not_guess_dynamic_plot_bounds(release):
    from palladion.chart import RankedBars
    from palladion.layout import Flex
    from palladion.layout.measure import layout_request

    chart = RankedBars({"A": 10, "B": 9}, {"B": 10, "A": 1}, key="counts")
    box = Flex(chart, key="box")
    assert [node.key for node in box.node.children] == ["counts"]
    with pytest.raises(TypeError, match="counts"):
        layout_request(box)


def test_revisiting_a_ranking_in_another_order_has_the_same_frame_key(release, pld_ir, tmp_path):
    """An observation's paint order must not depend on who arrived first."""
    import json
    import subprocess

    from palladion.chart import RankedBars

    def observation_keys(*stages):
        chart = RankedBars(*stages, key="chart")
        s = P.Scene(fps=30)
        s.add(chart)
        s.timeline = P.Sequential(chart.advance(), chart.advance(), P.Wait(.2))
        path = tmp_path / next(iter(stages[1]))
        path.mkdir()
        ev = _run(s, path, pld_ir)
        keys = subprocess.check_output([pld_ir, "keys", ev.package, "--steps", "1"])
        frames = [json.loads(row)["frame_key"] for row in keys.splitlines()]
        return frames[0], frames[30], frames[60]

    a = {"base": 5.}
    b = {"north": 8., "east": 6., "base": 5.}
    c = {"east": 9., "base": 5., "north": 4.}
    first, middle, last = observation_keys(a, b, c)
    assert len({first, middle, last}) == 3
    assert observation_keys(a, c, b) == (first, last, middle)
