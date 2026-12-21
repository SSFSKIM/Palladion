"""Declared cuts restrict a captured trace without turning it into sampled chords."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.plot._strip_sample import OutsideSamples
from palladion.plot.regions import at_base
from palladion.plot.scale import LinearBase, LogBase

from .test_curves import _traced
from .test_graph_annotations import _measured
from .test_regions import _signed_area


@pytest.fixture
def ax():
    return P.Axes(x_range=(0., 2.), y_range=(0., 5.), x_length=2., y_length=5., tips=False)


def cut(ax, function=lambda x: x*x):
    return ax.plot(function, x_range=(0., 2., .25), discontinuities=[1.], dt=.125)


def test_a_trace_with_no_cuts_still_extrapolates(ax):
    g = ax.plot(lambda x: x*x, x_range=(0., 1.))
    assert ax.i2gc(2., g)[1] == 4.
    assert ax.slope_of_tangent(2., g) == 4.
    assert ax.slope_of_tangent(1., g, dx=.5) == 2.5


def test_markers_and_tangents_use_inclusive_data_ends_even_on_a_reversed_log_axis():
    ax = P.Axes(x_range=(0, 4), y_range=(0, 5), x_axis_config={"scaling": LogBase()}, tips=False)
    g = ax.plot(lambda x: x*x/1e7, x_range=(4., 0.), discontinuities=[2.], dt=1.)
    xs = np.array([1., 10., 1000., 10000.])
    np.testing.assert_allclose(ax.i2gc(xs, g)[1], xs*xs/1e7)
    np.testing.assert_allclose(ax.slope_of_tangent(xs, g), 2*xs/1e7)
    for x in (0., 100., 10001., X.lift(100.)):
        with pytest.raises(OutsideSamples):
            ax.i2gp(x, g)
        with pytest.raises(OutsideSamples):
            ax.angle_of_tangent(x, g)


def test_a_live_marker_and_slope_have_no_value_in_the_gap(ax):
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2.), discontinuities=[1.], dt=.125)
    x = X.param()
    reads = ax.i2gc(x, g)[1], ax.slope_of_tangent(x, g), ax.angle_of_tangent(x, g)
    for t in (.375, .875, 1.125, 1.75):
        assert tuple(map(float, X.substitute(reads, {0: t}))) == pytest.approx((t*t, 2*t, math.atan(2*t)))
    assert all(math.isnan(float(v)) for v in X.substitute(reads, {0: 1.}))


def test_a_secant_uses_only_one_piece_even_if_both_endpoints_exist(ax):
    g = cut(ax)
    # On x^2: the backward secant at .75 is 1, the forward (across the gap) is 2.
    assert ax.slope_of_tangent(.75, g, dx=.5) == 1.
    slope = ax.slope_of_tangent(X.param(), g, dx=.5)
    for t, expected in ((.75, 1.), (1.25, 3.)):
        assert float(X.substitute((slope,), {0: t})[0]) == expected
    with pytest.raises(OutsideSamples):
        ax.slope_of_tangent(.375, g, dx=.75)
    assert math.isnan(float(X.substitute((slope,), {0: .4})[0]))
    with pytest.raises(OutsideSamples):
        ax.get_secant_slope_group(.75, g, dx=.5)


def test_requested_strip_label_and_projection_samples_cannot_land_in_a_gap(ax):
    g = cut(ax)
    with pytest.raises(OutsideSamples):
        ax.get_riemann_rectangles(g, count=1, input_sample_type="center")
    with pytest.raises(OutsideSamples):
        ax.get_riemann_rectangles(ax.plot(lambda x: 4.), bounded_graph=g, count=2)
    with _measured(), pytest.raises(OutsideSamples):
        ax.get_graph_label(g, "g", x_val=1.)
    with pytest.raises(OutsideSamples):
        ax.get_vertical_lines_to_graph(g, x_range=(0., 2.), num_lines=3)
    lines = ax.get_vertical_lines_to_graph(g, num_lines=5, line_func=P.Line)
    for line, x in zip(lines, (0., .4375, .875, 1.5625, 2.), strict=True):
        np.testing.assert_allclose(line.get_end(), ax.c2p(x, x*x), atol=1e-12)


@pytest.mark.parametrize("live", [False, True])
def test_neither_edge_of_a_fill_can_bridge_a_gap(ax, live):
    k = P.ValueTracker(1.).value if live else 1.
    g = cut(ax, lambda x: k + x)
    area = ax.get_area(g, x_range=(.875, 0.))
    pts = area._base_vertices() if live else area.get_vertices()
    assert abs(_signed_area(pts)) == pytest.approx(.875 + .875**2/2)
    with pytest.raises(ValueError, match="gap|discontinu"):
        ax.get_area(g, x_range=(.875, 1.125))
    with pytest.raises(ValueError, match="gap|discontinu"):
        ax.get_area(ax.plot(lambda x: 4.), bounded_graph=g)
    with pytest.raises(ValueError, match="gap|discontinu"):
        ax.get_area(g, x_range=(0., P.ValueTracker(.75).value))


@pytest.mark.parametrize("live", [False, True])
def test_a_moved_fill_cannot_pick_up_the_other_piece(ax, live):
    k = P.ValueTracker(1.).value if live else 1.
    g = cut(ax, lambda x: k + x).shift(1.125*P.LEFT)
    # In this interval the first piece has moved away, the second would
    # reach y=3. Only the first piece's two data ends belong to the fill.
    region = ax.get_area(g, x_range=(0., .875))
    pts = region._base_vertices() if live else region.get_vertices()
    assert np.ptp(pts[:, 1]) == pytest.approx(1.875)


def test_a_derivative_inherits_cuts_on_the_destination_scale_and_remains_analytic():
    src = P.Axes(x_range=(0, 3), y_range=(0, 5), x_axis_config={"scaling": LogBase()}, tips=False)
    dst = P.Axes(x_range=(0, 1000, 100), y_range=(0, 5), tips=False)
    g = src.plot(lambda x: x*x*x/1e6, x_range=(3., 0.), discontinuities=[1.5], dt=.5)
    d = dst.plot_derivative_graph(g, x_range=(500., 0., 5.))
    assert d._boundary_times() == pytest.approx([500., 100., 10., 1.])
    assert dst.i2gc(125.125, d)[1] == pytest.approx(3*125.125**2/1e6, rel=1e-12)
    with pytest.raises(OutsideSamples):
        dst.i2gc(50., d)
    with pytest.raises(ValueError, match="piece"):
        dst.plot_derivative_graph(g, x_range=(15., 55.))
    with pytest.raises(ValueError, match="fixed"):
        dst.plot_derivative_graph(g, x_range=(1., P.ValueTracker(500.).value))


@pytest.mark.parametrize("f", [lambda x: x*x, lambda x: X.where(x < 1., x*x, 0.)])
def test_fixed_quadrature_keeps_the_piece_at_zero_even_for_a_single_trapezoid(ax, f):
    g = cut(ax, f)
    integral = ax.plot_antiderivative_graph(g, samples=2)
    np.testing.assert_allclose(integral.get_end(), ax.c2p(.875, .875**3/2), atol=1e-12)
    with pytest.raises(OutsideSamples):
        ax.plot_antiderivative_graph(g, x_range=(1.5, 2.), samples=2)


def test_a_live_integral_checks_the_entire_interval_and_not_just_the_grid(ax):
    g = cut(ax)
    end = P.ValueTracker(.5).value
    integral = ax.plot_antiderivative_graph(g, x_range=(0., end), samples=2)
    np.testing.assert_allclose(_traced(integral, 1., .5), ax.c2p(.5, .5**3/2)[:2])
    assert np.isnan(_traced(integral, 1., 1.5)).any()
    missing = ax.plot(lambda x: 1., x_range=(-1., 1.), discontinuities=[0.], dt=.25)
    with pytest.raises(OutsideSamples, match="origin"):
        ax.plot_antiderivative_graph(missing)


def test_a_single_remaining_piece_is_still_a_restricted_domain(ax):
    g = ax.plot(lambda x: x*x, discontinuities=[0.], dt=.25)
    with pytest.raises(OutsideSamples):
        ax.i2gp(.125, g)
    for end in (2., P.ValueTracker(2.).value):
        area = ax.get_area(g, x_range=(0., end))
        pts = area.get_vertices() if isinstance(end, float) else area._base_vertices()
        assert np.ptp(pts[:, 0]) == pytest.approx(1.75)
    d = ax.plot_derivative_graph(g)
    with pytest.raises(OutsideSamples):
        ax.i2gc(.125, d)


def test_derivative_intersection_discards_isolated_endpoints(ax):
    # The one point at .875 has no drawable width, and cannot become a
    # cut coincident with the derivative's own domain endpoint.
    d = ax.plot_derivative_graph(cut(ax), x_range=(.875, 2.))
    assert d._boundary_times() == [1.125, 2.]
    with pytest.raises(OutsideSamples):
        ax.i2gc(1., d)


@pytest.mark.parametrize("scale", [LogBase(), LinearBase(-1.), LogBase(.5)])
def test_derivative_keeps_inclusive_ends_across_equivalent_scaled_axes(scale):
    # The inverse of 1000 on LogBase lands just short of 3. The end
    # still belongs to the derivative, including when the scale falls.
    def axes():
        return P.Axes(x_range=(-2, 4), y_range=(-10, 10), x_axis_config={"scaling": scale}, tips=False)

    src, dst = axes(), axes()
    g = src.plot(lambda x: x*x, discontinuities=[3.25], dt=.25)
    for bounds in (None, (4., -2.)):
        d = dst.plot_derivative_graph(g, x_range=bounds)
        for t in (-2., 3., 3.5, 4.):
            x = scale.function(t)
            assert dst.i2gc(x, d)[1] == pytest.approx(2*x)
        with pytest.raises(OutsideSamples):
            dst.i2gc(scale.function(3.25), d)


def test_a_live_labels_last_resort_is_the_exact_retained_endpoint(ax):
    # All candidates are above the frame. Evaluating the final one as
    # 2 + (.2 - 2) would put the fallback just outside the first piece.
    height = P.ValueTracker(20.)
    g = ax.plot(lambda x: height.value, x_range=(.2, 2.), discontinuities=[1.], dt=.125)
    with _measured():
        label = ax.get_graph_label(g, "g", dot=True)
    np.testing.assert_allclose(at_base(label.dot.get_center(), "label"), ax.c2p(.2, 20.), atol=1e-10)


@pytest.fixture(params=["parametric", "polar"])
def cut_path(ax, request):
    if request.param == "polar":
        return ax.plot_polar_graph(lambda t: 1., theta_range=(0., 2.), discontinuities=[1.], dt=.25)
    return ax.plot_parametric_curve(lambda t: (t, 1.), t_range=(0., 2.), discontinuities=[1.], dt=.25)


def test_path_queries_use_the_retained_parameter_not_the_points_cartesian_x(ax, cut_path):
    for t in (.75, 1.25):
        np.testing.assert_allclose(ax.i2gp(t, cut_path), cut_path.function(t))
        np.testing.assert_allclose(ax.i2gc(t, cut_path)[1], cut_path.underlying_function(t))
    for t in (1., X.lift(1.), -1., np.array([0., 1.])):
        with pytest.raises(OutsideSamples):
            ax.i2gp(t, cut_path)
        with pytest.raises(OutsideSamples):
            ax.i2gc(t, cut_path)
    inputs = np.array([0., .75, 1.25, 1.5])
    np.testing.assert_allclose(ax.i2gp(inputs, cut_path), np.array([cut_path.function(t) for t in inputs]).T)
    lines = ax.get_vertical_lines_to_graph(cut_path, num_lines=5, line_func=P.Line)
    for line, t in zip(lines, (0., .375, .75, 1.625, 2.), strict=True):
        np.testing.assert_allclose(line.get_end(), cut_path.function(t), atol=1e-12)


def test_a_live_path_masks_even_constant_components_in_the_gap(ax, cut_path):
    t = X.param()
    xy = ax.i2gp(t, cut_path)[:2]
    raw = ax.i2gc(t, cut_path)[1]
    values = [*xy, *np.asarray(raw, dtype=object).flat]
    assert all(math.isnan(float(v)) for v in X.substitute(values, {0: 1.}))
    ends = [*cut_path.function(1.25)[:2], *np.atleast_1d(cut_path.underlying_function(1.25))]
    assert list(map(float, X.substitute(values, {0: 1.25}))) == pytest.approx(ends)


def test_a_cut_path_cannot_supply_a_cross_gap_edge_or_an_ambiguous_integrand(ax, cut_path):
    with pytest.raises(ValueError, match="gap|discontinu"):
        ax.get_area(cut_path)
    with pytest.raises(ValueError, match="gap|discontinu"):
        ax.get_area(ax.plot(lambda x: 3.), bounded_graph=cut_path, x_range=(0., P.ValueTracker(.5).value))
    with pytest.raises(OutsideSamples):
        ax.get_secant_slope_group(.75, cut_path, dx=.5)
    with pytest.raises(NotImplementedError, match="axes.plot"):
        ax.plot_antiderivative_graph(cut_path, samples=2)
    with pytest.raises(NotImplementedError, match="axes.plot"):
        ax.plot_derivative_graph(cut_path)


def test_a_live_strip_height_disappears_only_inside_the_parameter_gap(ax, executable, tmp_path):
    from palladion.plot.graphing import _strip_reader

    g = ax.plot_parametric_curve(lambda t: (t, 1.), t_range=(0., 2.), discontinuities=[1.], dt=.25)
    t = P.ValueTracker(.5)
    height = _strip_reader(ax, g)(t.value)
    dot = P.Dot(ax.c2p(0., X.where(abs(height) < math.inf, height, 0.)), key="height")
    scene = P.Scene(fps=8)
    scene.add(t, g, dot)
    scene.play(t.animate(run_time=1., rate_func=P.linear).set_value(1.5))
    ev = Evaluated(executable, scene, tmp_path)
    for frame in range(9):
        want = ax.c2p(0., 0. if 2 < frame < 6 else 1.)
        np.testing.assert_allclose(ev.points("height", frame).mean(axis=0), want, atol=1e-6)


def _falling_samples():
    ax = P.Axes(x_range=(0, 4), y_range=(-8, 16), x_axis_config={"scaling": LinearBase(-1.)}, tips=False)
    return ax, ax.plot(lambda x: x*x, samples=4, discontinuities=[2.], dt=.5)


def test_falling_scale_chords_follow_increasing_data_x_at_knots_and_piece_ends():
    ax, g = _falling_samples()
    # x^2 on each half-unit chord has slope equal to the sum of the two ends.
    xs = np.array([0., -.1, -.5, -.75, -1.5, -2.5, -3.5, -4.])
    np.testing.assert_allclose(ax.slope_of_tangent(xs, g), [-.5, -.5, -.5, -1.5, -2.5, -5.5, -6.5, -7.5])
    d = ax.plot_derivative_graph(g, samples=4)
    assert ax.i2gc(0., d)[1] == pytest.approx(-.5)
    with pytest.raises(OutsideSamples):
        ax.i2gc(-2., d)


def test_live_chords_on_a_falling_scale_use_the_same_data_order(executable, tmp_path):
    ax, g = _falling_samples()
    x = P.ValueTracker(-.1)
    dot = P.Dot(ax.c2p(0., ax.slope_of_tangent(x.value, g)), key="slope")
    scene = P.Scene(fps=10)
    scene.add(x, g, dot)
    scene.play(x.animate(run_time=1., rate_func=P.linear).set_value(-1.1))
    ev = Evaluated(executable, scene, tmp_path)
    for frame, slope in ((0, -.5), (4, -.5), (5, -1.5), (10, -2.5)):
        np.testing.assert_allclose(ev.points("slope", frame).mean(axis=0), ax.c2p(0., slope), atol=1e-6)


def test_bare_cut_curve_has_no_unambiguous_cartesian_input(ax):
    g = P.ParametricFunction(lambda t: (t, t), t_range=(0., 2.), discontinuities=[1.], dt=.25)
    for query in (ax.i2gp, ax.i2gc):
        with pytest.raises(NotImplementedError, match="plot_parametric_curve"):
            query(1., g)


@pytest.mark.parametrize("fn", [lambda t: (t, np.ones(len(t))), lambda t: np.vstack((t, t*t))])
def test_cut_vectorized_queries_keep_the_callback_batch_and_component_rows(ax, fn):
    g = ax.plot_parametric_curve(fn, use_vectorized=True, samples=4, t_range=(0., 2.),
                                 discontinuities=[1.], dt=.25)
    inputs = np.array([0., .75, 1.25, 1.5])
    np.testing.assert_allclose(ax.i2gp(inputs, g), ax.c2p(*fn(inputs)))
    np.testing.assert_allclose(ax.i2gc(inputs, g)[1], fn(inputs))
    for query in (ax.i2gp, ax.i2gc):
        with pytest.raises(OutsideSamples):
            query(np.array([.5, 1.]), g)


def test_cut_vectorized_queries_mask_only_the_moving_column_in_a_gap(ax):
    g = ax.plot_parametric_curve(lambda t: (t, np.ones(len(t))), use_vectorized=True, samples=4,
                                 t_range=(0., 2.), discontinuities=[1.], dt=.25)
    inputs = np.array([.5, X.param(), 1.5], dtype=object)
    points = ax.i2gp(inputs, g)
    coords = ax.i2gc(inputs, g)[1]
    np.testing.assert_allclose(np.asarray(points[:, ::2], float), ax.c2p([.5, 1.5], [1., 1.]))
    assert points[2, 1] == 0.
    reads = [*points[:2, 1], *np.asarray(coords)[:, 1]]
    assert all(math.isnan(float(v)) for v in X.substitute(reads, {0: 1.}))
    assert list(map(float, X.substitute(reads, {0: .75}))) == pytest.approx([*ax.c2p(.75, 1.)[:2], .75, 1.])


@pytest.mark.parametrize("radius", [lambda t: np.ones_like(t), lambda t: 1.])
def test_vectorized_polar_radii_are_one_value_per_parameter(ax, radius):
    g = ax.plot_polar_graph(radius, theta_range=(0., 2.), samples=4, use_vectorized=True,
                            discontinuities=[1.], dt=.25)
    inputs = np.array([.5, X.param(), 1.5], dtype=object)
    values = ax.i2gc(inputs, g)[1]
    assert values.shape == (3,)
    assert values[0] == values[2] == 1.
    assert math.isnan(float(X.substitute([values[1]], {0: 1.})[0]))
    assert float(X.substitute([values[1]], {0: .75})[0]) == 1.
