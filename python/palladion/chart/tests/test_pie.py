"""Shares measured from the built paths, independently of their authored angles."""

from itertools import combinations
import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.animation.tests.test_transform_typeset_build import daemon, release  # noqa: F401
from palladion.rate import linear


def area(points):
    # Green's theorem on each cubic. Three-point Gauss integrates the
    # degree-five cross product exactly, including the two radial edges.
    curves = points[:, :2].reshape(-1, 4, 2)
    integral = 0.
    for x, w in zip((-math.sqrt(.6), 0., math.sqrt(.6)), (5/9, 8/9, 5/9)):
        t = (x + 1) / 2
        s = 1 - t
        p = np.array([s**3, 3*s*s*t, 3*s*t*t, t**3]) @ curves
        dp = 3 * np.array([s*s, 2*s*t, t*t]) @ np.diff(curves, axis=1)
        integral += w * (p[:, 0] * dp[:, 1] - p[:, 1] * dp[:, 0]).sum()
    return abs(integral) / 4


def test_normalized_shares_clockwise_and_stable_legend_through_edits(release, pld_ir, tmp_path):
    from palladion.chart import PieChart

    stages = ({"Blue sky": 9, "Fog": 1, "Rain": 0},
              {"Rain": 8, "Fog": 1, "Snow": 1, "Blue sky": 10},
              {"Snow": 9998, "Rain": 1, "Fog": 1})
    radius = 2.25
    chart = PieChart(*stages, radius=radius, key="weather")
    scene = P.Scene(fps=30)
    scene.add(chart)
    for name, text in chart.labels.items():
        for side, direction in (("lo", P.DL), ("hi", P.UR)):
            scene.add(P.Dot(key=f"{side}.{name}").move_to(text.live.get_corner(direction)))
    scene.timeline = P.Sequential(chart.advance(), chart.advance(),
                                  chart.phase.animate(run_time=2, rate_func=linear).set_value(0), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    names = ["Blue sky", "Fog", "Rain", "Snow"]
    assert list(chart.slices) == list(chart.labels) == names
    colors = set()
    for f in [60, 30, 0, *range(1, 121)]:
        phase = min(f, 120 - f) / 30
        i = min(1, int(phase))
        a, b = stages[i:i+2]
        u = phase - i
        angle = math.pi / 2
        boxes = []
        for name in names:
            share = (1-u) * a.get(name, 0) / sum(a.values()) + u * b.get(name, 0) / sum(b.values())
            opacity = (1-u) * (name in a) + u * (name in b)
            key = chart.slices[name].node.key
            label = chart.labels[name].node.key
            assert ev.visible(label, f) == (opacity > 0)
            assert ev.visible(key, f) == (share > 0)
            assert float.fromhex(ev.node(label, f)["opacity"]) == pytest.approx(opacity)
            if opacity:
                lo, hi = [ev.points(f"{side}.{name}", f).mean(0)[:2] for side in ("lo", "hi")]
                assert lo[0] > radius and lo[1] < hi[1]
                boxes.append((lo, hi))
                ink = ev.style(key, f)[:3]
                colors.add(tuple(ink))
                np.testing.assert_allclose(ev.style(chart.badges[name].node.key, f)[:3], ink)
            if share:
                points = ev.points(key, f)
                assert area(points) / (math.pi * radius**2) == pytest.approx(share, rel=6e-6, abs=1e-8)
                outer = points[np.linalg.norm(points[:, :2], axis=1) > .99 * radius, :2]
                end = angle - math.tau * share
                endpoints = radius * np.array([[math.cos(q), math.sin(q)] for q in (angle, end)])
                np.testing.assert_allclose(outer[[0, -1]], endpoints, atol=1e-6)
                angle = end
        for (_, upper), (lower, _) in combinations(reversed(boxes), 2):
            assert upper[1] + .08 < lower[1]
    assert len(colors) == len(names)


def test_one_whole_and_overflowing_raw_sum(release, pld_ir, tmp_path):
    from palladion.chart import PieChart

    pie = PieChart({"A": 1}, {"B": 1e308, "A": 1e308}, radius=2, key="whole")
    scene = P.Scene(fps=10)
    scene.add(pie)
    scene.timeline = P.Sequential(pie.advance(), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    for f in (0, 5, 10):
        assert area(ev.points(pie.slices["A"].node.key, f)) / (4 * math.pi) == pytest.approx(1 - f/20, rel=6e-6)


@pytest.mark.parametrize("bad", [{}, {"a": 0}, {"b": -2, "a": 5}, {"a": math.inf}, {"b": math.nan},
                                 {" ": 1}, {"b": 1, "c": 2, "d": 3, "e": 4}])
def test_invalid_whole_or_ambiguous_identity(bad, release):
    from palladion.chart import PieChart

    with pytest.raises(ValueError):
        PieChart({"a": 2}, bad)


def test_static_chart_and_bad_inputs(release):
    from palladion.chart import PieChart

    with pytest.raises(TypeError):
        PieChart([("a", 1), ("a", 2)])
    with pytest.raises(ValueError):
        PieChart({"a": 1}, radius=0)
    pie = PieChart({"a": 1, "b": 3}, radius=1)
    assert area(pie.slices["a"].points) == pytest.approx(math.pi / 4, rel=1e-6)


def test_neighbouring_stroke_cannot_paint_over_a_sliver(release, pld_ir, tmp_path):
    from palladion.chart import PieChart

    # Both neighbours change sides: the same category must be visible
    # whether its tiny share comes before or after a larger one.
    a, b = ({"a": 1, "b": 4999, "c": 5000}, {"a": 4999, "b": 1, "c": 5000})
    pie = PieChart(a, b, radius=2., key="mix")
    scene = P.Scene(fps=10)
    scene.add(pie)
    scene.timeline = P.Sequential(pie.advance(), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    for f, tiny in ((0, "a"), (10, "b")):
        middle = math.tau * 2 / 10000
        draw = ev.drawn(f)
        for part in pie.slices.values():
            key = part.node.key
            if draw.index(key) >= draw.index(pie.slices[tiny].node.key):
                stroke, = ev.prop(key, "stroke_width", f)
                assert stroke < middle


def test_no_sliver_or_legend_after_removal_in_a_long_sequence(release, pld_ir, tmp_path):
    from palladion.chart import PieChart

    chart = PieChart(*([{"A": 1, "B": 2}] * 15 + [{"A": 1}] * 8), key="long")
    scene = P.Scene(fps=30)
    scene.add(chart)
    scene.timeline = P.Sequential(chart.phase.animate(run_time=1, rate_func=linear).set_value(15), P.Wait(.2))
    ev = _run(scene, tmp_path, pld_ir)
    for name in ("slice", "fill", "label", "badge"):
        assert ev.visible(f"long.{name}.B", 29)
        assert not ev.visible(f"long.{name}.B", 30)


def test_half_precision_counts_partition_the_disk_without_losing_small_parts(release):
    from palladion.chart import PieChart

    weights = np.array([1, 4, 6, 7], dtype=np.float16)
    pie = PieChart(dict(zip("abcd", weights)))
    assert sum(pie.shares.values()) == pytest.approx(1., abs=1e-14)
    tiny = PieChart({"a": np.float16(.001), "b": np.float16(65504)})
    assert tiny.shares["a"] > 0
