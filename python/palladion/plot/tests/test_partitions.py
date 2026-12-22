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


@pytest.mark.parametrize("moving", [False, True])
def test_a_sampled_plot_keeps_its_data_even_after_the_python_variable_changes(moving):
    ax = axes()
    gain = 1.
    g = ax.plot(lambda x: gain*x, x_range=(0., 2.), samples=3)
    lower = ax.plot(lambda x: gain*x, x_range=(0., 2.))
    gain = 2.
    ends = (0., P.ValueTracker(2.).value) if moving else (0., 2.)
    for top, bottom in [(g, lower), (lower, g)]:
        strips = ax.get_riemann_rectangles(top, x_range=ends, count=2, input_sample_type="right",
                                           bounded_graph=bottom, width_scale_factor=.4)
        for r in strips:
            assert r.height == pytest.approx(0., abs=1e-10)
            assert r.width == pytest.approx(.4)


@pytest.mark.parametrize("moving", [False, True])
def test_disjoint_graphs_never_sample_outside_their_domain_or_draw_a_false_stroke(moving):
    ax = axes()
    end = P.ValueTracker(1.).value if moving else 1.
    upper = ax.plot(lambda x: 1+x, x_range=(0., end)) if moving else ax.plot(lambda x: math.sqrt(1-x), x_range=(0., end))
    lower = ax.plot(lambda x: x, x_range=(1.5, 2.))
    strips = ax.get_riemann_rectangles(upper, bounded_graph=lower, count=2)
    assert len(strips) == 2
    for r in strips:
        assert r.width == pytest.approx(0.) and r.height == pytest.approx(0.)


def test_default_styling_applies_to_ordinary_strips_and_cannot_poison_later_geometry():
    from palladion.geometry.polygram import _rectangle_template

    _rectangle_template.cache_clear()
    ax = axes()
    g = ax.plot(lambda x: x+1, x_range=(0., 2.))
    try:
        P.Rectangle.set_default(stroke_opacity=.3, z_index=8, height=0)
        strip = ax.get_riemann_rectangles(g, count=2)[0]
        assert strip.height == pytest.approx(1.)
        assert strip.get_stroke_opacity() == pytest.approx(.3) and strip.z_index == 8
    finally:
        P.Rectangle.set_default()
    assert ax.get_riemann_rectangles(g, count=2)[0].height == pytest.approx(1.)


def test_one_sample_table_for_all_live_strips(monkeypatch):
    from palladion.plot import _strip_sample

    ax = axes()
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=3)
    original = _strip_sample._pieces
    reads = []

    def recover(graph):
        reads.append(graph)
        return original(graph)

    monkeypatch.setattr(_strip_sample, "_pieces", recover)
    edge = P.ValueTracker(2.)
    cells = ax.get_riemann_rectangles(g, x_range=(0., edge.value), count=8, input_sample_type="right")
    assert cells[1].height == pytest.approx(.5)  # the chord at x=.5, not x squared
    assert reads == [g]


def test_live_gap_contributes_neither_a_stroke_nor_a_baseline():
    ax = axes()
    g = ax.plot(lambda x: 1 + x, x_range=(0., 2.), discontinuities=[1.], dt=.05, samples=5)
    extent = P.ValueTracker(2.)
    gap, end = ax.get_riemann_rectangles(g, x_range=(0., extent.value), count=2, input_sample_type="right")
    assert gap.width == gap.height == 0
    assert end.height == pytest.approx(3.)


@pytest.mark.parametrize("ends", [(0., math.inf), (math.nan, 2.), (1., math.nextafter(1., 2.))])
def test_count_requires_distinct_representable_edges_on_a_nonempty_fixed_interval(ends):
    ax = axes()
    with pytest.raises(ValueError, match="finite|precision"):
        ax.get_riemann_rectangles(ax.plot(lambda x: x), x_range=ends, count=4)


@pytest.mark.parametrize("samples", [None, 3])
def test_log_y_strips_start_on_the_displayed_x_axis(samples):
    from palladion.plot import LogBase

    ax = P.Axes(x_range=(0, 2), y_range=(-1, 3), y_length=4, tips=False,
                y_axis_config={"scaling": LogBase()})
    graph = ax.plot(lambda x: x + 10, x_range=(0., 2.), samples=samples)
    strip = ax.get_riemann_rectangles(graph, count=2)[0]
    # The axis runs from 0.1 to 1000, one scene unit per decade.
    assert strip.height == pytest.approx(2.)
    assert strip.get_bottom()[1] == pytest.approx(ax.x_axis.get_start()[1])
