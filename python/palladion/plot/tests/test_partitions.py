"""An integration domain is a bound, not a hint for arange."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.plot.regions import MovingRegion

from .test_regions import _fills


def axes():
    return P.Axes(x_range=(0, 2), y_range=(0, 4), x_length=2, y_length=4, tips=False)


@pytest.mark.parametrize("n", [4, 8, 49, 98, 100])
def test_dividing_a_span_does_not_create_an_extra_sample(n):
    ax = axes()
    g = ax.plot(lambda x: x*x, x_range=(0, 2))
    rects = ax.get_riemann_rectangles(g, dx=2/n, input_sample_type="right", width_scale_factor=1)
    assert len(rects) == n
    np.testing.assert_allclose(ax.p2c(rects[-1].get_corner(P.UR)), [2, 4], atol=1e-12)
    assert math.fsum(r.width*r.height for r in rects) == pytest.approx(8/3 + 4/n + 4/(3*n*n))


@pytest.mark.parametrize("sample, last_x", [("left", 1.8), ("center", 1.9), ("right", 2.)])
def test_the_partial_strip_samples_only_its_own_span(sample, last_x):
    ax = axes()
    g = ax.plot(lambda x: x*x, x_range=(0, 2))
    rs = ax.get_riemann_rectangles(g, dx=.6, input_sample_type=sample, width_scale_factor=1.)
    assert len(rs) == 4
    assert rs[-1].width == pytest.approx(.2)
    assert rs[-1].height == pytest.approx(last_x**2)


def test_both_curves_are_sampled_at_the_same_abscissa():
    ax = axes()
    upper = ax.plot(lambda x: 1+x, x_range=(0, 2))
    lower = ax.plot(lambda x: x, x_range=(0, 2))
    for sample in ("right", "center"):
        rects = ax.get_riemann_rectangles(upper, bounded_graph=lower, count=7, input_sample_type=sample)
        np.testing.assert_allclose([r.height for r in rects], np.ones(7), atol=1e-12)
        assert math.fsum(r.width for r in rects) == pytest.approx(2.)


@pytest.mark.parametrize("n", [0, -1, True, 1.5, P.expr.time()])
def test_a_count_is_a_positive_fixed_integer(n):
    ax = axes()
    with pytest.raises((TypeError, ValueError), match="positive integer"):
        ax.get_riemann_rectangles(ax.plot(lambda x: x), count=n)


def test_the_author_chooses_either_a_fixed_step_or_a_fixed_count():
    ax = axes()
    with pytest.raises(ValueError, match="dx.*count"):
        ax.get_riemann_rectangles(ax.plot(lambda x: x), dx=.5, count=4)


def test_count_follows_a_moving_interval_and_preserves_shared_edges(pld_ir_build):
    ax = axes()
    s = P.Scene(fps=30)
    a, b = P.ValueTracker(.5), P.ValueTracker(1.)
    graph = ax.plot(lambda x: x*x, x_range=(0, 2))
    cells = ax.get_riemann_rectangles(graph, x_range=(a.value, b.value), count=4, input_sample_type="right")
    assert len(cells) == 4 and all(isinstance(c, MovingRegion) for c in cells)
    s.add(a, b, cells)
    s.play(a.animate(rate_func=P.linear).set_value(0), b.animate(rate_func=P.linear).set_value(2))
    s.wait(.2)
    p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
    for frame in (0, 5, 17, 30):
        left, right = .5*(1-frame/30), 1+frame/30
        edges = np.linspace(left, right, 5)
        fills = _fills(pld_ir_build.snapshot_json(frame))
        assert len(fills) == 4
        for i, (pts, _, _) in enumerate(fills):
            lo, hi = edges[i:i+2]
            # Unit axes, zero at (-1, -2). Check actual vertices on the wire,
            # independently of the SDK's own live or base point reads.
            np.testing.assert_allclose(pts.min(axis=0), (lo-1, -2), atol=2e-6)
            np.testing.assert_allclose(pts.max(axis=0), (hi-1, hi**2-2), atol=2e-6)
            if i:
                assert fills[i-1][0][:, 0].max() == pts[:, 0].min()


def test_strips_measure_the_plotted_formula_not_later_python_bindings():
    ax = axes()
    gain = 1.
    floor = .25
    graph = ax.plot(lambda x: gain*x*x, x_range=(0., 2.))
    lower = ax.plot(lambda x: floor*x, x_range=(0., 2.))
    gain, floor = .5, 1.5
    strips = ax.get_riemann_rectangles(graph, bounded_graph=lower, count=4, input_sample_type="right")
    assert strips[-1].height == pytest.approx(4-.5)
    assert strips[0].height == pytest.approx(.25-.125)


def test_drawing_a_gap_does_not_shrink_the_strip_sample_or_shift_the_next_strip():
    ax = axes()
    graph = ax.plot(lambda x: x*x, x_range=(0, 2))
    cells = ax.get_riemann_rectangles(graph, count=4, input_sample_type="right", width_scale_factor=.8)
    assert cells[-1].width == pytest.approx(.4)
    assert cells[-1].height == pytest.approx(4.)
    assert ax.p2c(cells[-1].get_left())[0] == pytest.approx(1.5)


def test_one_static_partition_reads_axes_once_not_once_per_corner(monkeypatch):
    ax = axes().shift(.27*P.UP + .45*P.RIGHT)
    g = ax.plot(lambda x: x*x, x_range=(0., 2.))
    lower = ax.plot(lambda x: .5*x, x_range=(0., 2.))
    reads = 0
    cls = type(ax.x_axis)
    original = cls.get_start

    def counted(self):
        nonlocal reads
        reads += 1
        return original(self)

    monkeypatch.setattr(cls, "get_start", counted)

    def make(n):
        return [r.get_vertices() for r in ax.get_riemann_rectangles(
            g, count=n, input_sample_type="right", bounded_graph=lower)]

    make(4)
    few = reads
    reads = 0
    many = make(64)
    assert reads <= few, (few, reads)
    monkeypatch.setattr(type(ax), "_held_map", lambda self: None)
    np.testing.assert_array_equal(many, make(64))
