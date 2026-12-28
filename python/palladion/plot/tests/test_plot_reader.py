"""Crossings between the timeline, plot data and the geometry built from it."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.plot import LinearBase, LogBase

from .test_graph_annotations import _measured
from .test_regions import _signed_area


@pytest.fixture
def ax():
    # One displayed unit per scene unit, centred on the origin.
    return P.Axes(x_range=(-3., 3.), y_range=(-3., 3.), x_length=6., y_length=6., tips=False)


@pytest.mark.parametrize("samples, y", [(None, .25), (3, .5)])
def test_live_point_follows_shared_motion(ax, samples, y, executable, tmp_path):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=samples)
    pair = P.VGroup(ax, g)
    dot = P.Dot(ax.live.i2gp(.5, g.live), key="dot")
    scene = P.Scene(fps=10)
    scene.add(pair, dot)
    scene.play(pair.animate(run_time=1., rate_func=P.linear).shift(P.UP))
    ev = Evaluated(executable, scene, tmp_path)
    for frame in (0, 5, 10):
        np.testing.assert_allclose(ev.points("dot", frame).mean(axis=0), [.5, y + frame/10, 0.], atol=1e-6)


@pytest.mark.parametrize("samples", [None, 3])
@pytest.mark.parametrize("query", [
    lambda ax, g: ax.i2gp(.5, g),
    lambda ax, g: ax.i2gc(.5, g),
    lambda ax, g: ax.slope_of_tangent(.5, g),
    lambda ax, g: ax.get_vertical_lines_to_graph(g, num_lines=2),
    lambda ax, g: ax.get_riemann_rectangles(g, count=2),
    lambda ax, g: ax.get_area(g),
    lambda ax, g: ax.plot_derivative_graph(g),
    lambda ax, g: ax.plot_antiderivative_graph(g),
])
def test_a_morph_has_no_original_dataset(ax, samples, query):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=samples)
    h = ax.plot(lambda x: 2*x, x_range=(0., 2.), samples=samples)
    scene = P.Scene()
    scene.add(g)
    scene.play(P.Transform(g, h))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        query(ax, g)
    scene.to_wire()


@pytest.mark.parametrize("polar", [False, True])
@pytest.mark.parametrize("samples", [None, 2])
def test_path_parameter_reads_the_original_trace_or_chord(ax, polar, samples):
    k = 1.
    opts = dict(discontinuities=[1.], dt=.25, samples=samples)
    if polar:
        g = ax.plot_polar_graph(lambda t: k, theta_range=(0., 2.), **opts)
        def xy(t):
            return np.array([math.cos(t), math.sin(t)])
    else:
        g = ax.plot_parametric_curve(lambda t: (t, k*t*t), t_range=(0., 2.), **opts)
        def xy(t):
            return np.array([t, t*t])
    k = 7.
    ax.shift(P.UP)
    want = xy(.375) if samples is None else (xy(0.) + xy(.75)) / 2
    np.testing.assert_allclose(ax.i2gp(.375, g), [want[0], want[1] + 1., 0.], atol=1e-10)
    np.testing.assert_allclose(ax.i2gc(.375, g)[1], 1. if polar else want, atol=1e-10)


@pytest.mark.parametrize("scaling, domain, want", [
    (LinearBase(), (2., 0.), 8/3),
    (LinearBase(-1), (0., 2.), 8/3),
    (LogBase(.5), (0., 2.), (1-1/16)/math.log(4)),
])
def test_descending_trace_fill_keeps_the_interior(scaling, domain, want):
    ax = P.Axes(x_range=(0., 2.), y_range=(0., 4.), x_length=2., y_length=4.,
                x_axis_config={"scaling": scaling}, tips=False)
    g = ax.plot(lambda x: x*x, x_range=(*domain, .02))
    assert abs(_signed_area(ax.get_area(g).get_vertices())) == pytest.approx(want, abs=1e-3)


@pytest.mark.parametrize("moving", [False, True])
def test_strip_corners_follow_the_plot_basis(ax, moving):
    g = ax.plot(lambda x: 2., x_range=(0., 1.))
    low = ax.plot(lambda x: .5)
    P.VGroup(ax, g, low).rotate(math.pi/4, about_point=P.ORIGIN)
    end = P.ValueTracker(1.).value if moving else 1.
    cell, = ax.get_riemann_rectangles(g, bounded_graph=low, x_range=(0., end), count=1)
    corners = cell._base_vertices() if moving else cell.get_vertices()
    assert abs(_signed_area(corners)) == pytest.approx(1.5)
    for x, y in [(0., .5), (0., 2.), (1., .5), (1., 2.)]:
        p = np.array([x - y, x + y, 0.])/math.sqrt(2)
        assert np.min(np.linalg.norm(corners - p, axis=1)) < 1e-10


def test_secant_elbow_follows_the_plot_basis(ax):
    g = ax.plot(lambda x: x*x)
    P.VGroup(ax, g).rotate(math.pi/4, about_point=P.ORIGIN)
    diagram = ax.get_secant_slope_group(1., g, dx=1.)
    np.testing.assert_allclose(diagram.dx_line.get_end(), np.array([1., 3., 0.])/math.sqrt(2), atol=1e-10)


@pytest.mark.parametrize("bounded", [False, True])
def test_neither_side_of_a_strip_can_paint_over_a_gap(ax, bounded):
    g = ax.plot(lambda x: 1., x_range=(0., 2.), discontinuities=[1.], dt=.25)
    upper, lower = (ax.plot(lambda x: 3.), g) if bounded else (g, None)
    with pytest.raises(ValueError, match="gap|piece"):
        ax.get_riemann_rectangles(upper, bounded_graph=lower, count=1, input_sample_type="left")


def test_default_integral_label_tracks_the_first_visible_candidate(ax, executable, tmp_path):
    k = P.ValueTracker(1.)
    g = ax.plot(lambda x: k.value*x, x_range=(0., 2.))
    integral = ax.plot_antiderivative_graph(g, x_range=(0., 2.), samples=3)
    with _measured():
        label = ax.get_graph_label(integral, "g", dot=True)
    dot = P.Dot(label.dot.get_center(), key="dot")
    scene = P.Scene(fps=10)
    scene.add(k, integral, dot)
    scene.play(k.animate(run_time=1., rate_func=P.linear).set_value(3.))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 5, 10):
        c = 1 + f/5
        x = next(x for x in np.linspace(2., 0., 100) if c*x*x/2 < 4.)
        np.testing.assert_allclose(ev.points("dot", f).mean(axis=0), [x, c*x*x/2, 0.], atol=1e-6)


@pytest.mark.parametrize("dashed", [False, True])
def test_distance_is_along_the_straight_segments_even_after_placement(ax, dashed):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=3)
    g.stretch(2., 0, about_point=P.ORIGIN).shift(P.UP)
    path = P.DashedVMobject(g) if dashed else g
    # Halfway along the first chord, whose length is sqrt(5); the second's is sqrt(13).
    a = .5*math.sqrt(5)/(math.sqrt(5) + math.sqrt(13))
    np.testing.assert_allclose(path.point_from_proportion(a), [1., 1.5, 0.], atol=1e-10)


def test_dash_breaks_do_not_add_distance_or_ink(ax):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=2, discontinuities=[1.], dt=.25)
    dashed = P.DashedVMobject(g)
    runs = dashed.get_subpaths()
    assert len(runs) == 2
    np.testing.assert_allclose([p[-1] for p in runs], [[.75, .75**2, 0.], [2., 4., 0.]], atol=1e-10)
    # Distance halfway through the second segment, without paying for the pen lift.
    a, b = math.hypot(.75, .75**2), math.hypot(.75, 4 - 1.25**2)
    np.testing.assert_allclose(g.point_from_proportion((a+b/2)/(a+b)),
                               [1.625, (4+1.25**2)/2, 0.], atol=1e-10)


def test_a_live_input_cannot_survive_a_morph_as_stale_data(ax):
    g = ax.plot(lambda x: x*x)
    dot = P.Dot(ax.live.i2gp(1., g.live))
    scene = P.Scene()
    scene.add(ax, g, dot)
    scene.play(P.Transform(g, ax.plot(lambda x: 2*x)))
    with pytest.raises(NotImplementedError, match="TRANSFORM_LIVE"):
        scene.to_wire()


def test_live_guide_on_a_sampled_path_keeps_the_pen_on_the_chord(ax, executable, tmp_path):
    k = 1.
    g = ax.plot_parametric_curve(lambda t: (t, k*t*t), t_range=(0., 2.), samples=3)
    k = 3.
    pair = P.VGroup(ax, g)
    line, = ax.live.get_vertical_lines_to_graph(g.live, x_range=(.5, 1.), num_lines=1,
                                               line_func=lambda *a, **kw: P.Line(*a, key="guide", **kw))
    scene = P.Scene(fps=10)
    scene.add(pair, line)
    scene.play(pair.animate(run_time=1., rate_func=P.linear).shift(P.UP))
    ev = Evaluated(executable, scene, tmp_path)
    for frame in (0, 5, 10):
        y = frame/10
        np.testing.assert_allclose(ev.points("guide", frame)[[0, -1]],
                                   [[.5, y, 0.], [.5, y + .5, 0.]], atol=1e-6)


def test_an_uncut_paths_default_projections_use_its_parameter_span(ax):
    g = ax.plot_parametric_curve(lambda t: (t*t, t), t_range=(.25, 1.25))
    lines = ax.get_vertical_lines_to_graph(g, num_lines=3, line_func=P.Line)
    for line, t in zip(lines, (.25, .75, 1.25), strict=True):
        np.testing.assert_allclose(line.get_end(), [t*t, t, 0.], atol=1e-10)


def test_a_moving_reversed_interval_stays_between_both_graphs(ax, executable, tmp_path):
    end = P.ValueTracker(1.)
    upper = ax.plot(lambda x: 2., x_range=(end.value, 0.))
    lower = ax.plot(lambda x: 1., x_range=(0., 2.))
    area = ax.get_area(upper, bounded_graph=lower, key="area")
    scene = P.Scene(fps=10)
    scene.add(end, area)
    scene.play(end.animate(run_time=1., rate_func=P.linear).set_value(2.))
    ev = Evaluated(executable, scene, tmp_path)
    for frame in (0, 5, 10):
        assert abs(_signed_area(ev.points("area", frame))) == pytest.approx(1 + frame/10, abs=1e-6)


def test_a_live_strips_paint_stops_at_the_gap(ax, executable, tmp_path):
    g = ax.plot(lambda x: 1., x_range=(0., 2.), discontinuities=[1.], dt=.25)
    end = P.ValueTracker(.5)
    cell, = ax.get_riemann_rectangles(g, x_range=(0., end.value), count=1, input_sample_type="left")
    cell.node.key = "strip"
    scene = P.Scene(fps=10)
    scene.add(end, cell)
    scene.play(end.animate(run_time=1., rate_func=P.linear).set_value(1.5))
    ev = Evaluated(executable, scene, tmp_path)
    for frame in (0, 5, 10):
        assert max(ev.points("strip", frame)[:, 0]) == pytest.approx(min(.75, .5 + frame/10))


def test_a_moved_sampled_fill_tracks_the_whole_pose(ax):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=3)
    pair = P.VGroup(ax, g)
    scene = P.Scene()
    scene.add(pair)
    scene.play(pair.animate.shift(P.UP))
    area = ax.get_area(g)
    assert abs(_signed_area(area.get_vertices())) == pytest.approx(3.)
    scene.to_wire()


@pytest.mark.parametrize("samples, slope", [(None, 1.), (3, 1.)])
def test_radius_secants_cannot_call_a_later_binding(ax, samples, slope):
    k = 1.
    g = ax.plot_polar_graph(lambda t: k*t*t, theta_range=(0., 2.), samples=samples)
    k = 3.
    assert ax.slope_of_tangent(.25, g, dx=.5) == pytest.approx(slope)


@pytest.mark.parametrize("samples", [None, 3])
@pytest.mark.parametrize("kind", ["area", "cell"])
def test_live_region_follows_shared_motion(ax, samples, kind, executable, tmp_path):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=samples)
    pair = P.VGroup(ax, g)
    if kind == "cell":
        region, = ax.live.get_riemann_rectangles(g.live, count=1, input_sample_type="right")
    else:
        region = ax.live.get_area(g.live)
    region.node.key = "region"
    scene = P.Scene(fps=10)
    scene.add(pair, region)
    scene.play(pair.animate(run_time=1., rate_func=P.linear).shift(P.UP))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 5, 10):
        points = ev.points("region", f)
        assert min(points[:, 1]) == pytest.approx(f/10, abs=1e-6)
        assert max(points[:, 1]) == pytest.approx(4+f/10, abs=1e-6)
        want = 8. if kind == "cell" else (3. if samples else 8/3)
        assert abs(_signed_area(points)) == pytest.approx(want, abs=.004)


def test_live_annotations_use_the_same_placed_plot(ax, executable, tmp_path):
    g = ax.plot(lambda x: x*x, x_range=(0., 1.))
    pair = P.VGroup(ax, g)
    with _measured():
        label = ax.live.get_graph_label(g.live, "g", dot=True)
    secant = ax.live.get_secant_slope_group(.5, g.live, dx=.5)
    tag = ax.live.get_T_label(.5, g.live)
    scene = P.Scene(fps=10)
    scene.add(pair, P.Dot(label.dot.get_center(), key="label"),
              P.Dot(secant.dx_line.get_end(), key="corner"), P.Dot(tag[-1].get_start(), key="base"))
    scene.play(pair.animate(run_time=1., rate_func=P.linear).shift(P.UP))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 5, 10):
        for key, x, y in (("label", 1., 1.), ("corner", 1., .25), ("base", .5, 0.)):
            np.testing.assert_allclose(ev.points(key, f).mean(axis=0), [x, y+f/10, 0.], atol=1e-6)


@pytest.mark.parametrize("samples, height", [(None, .25), (3, .5)])
def test_a_graphs_own_point_query_reads_its_capture(ax, samples, height):
    k = 1.
    g = ax.plot(lambda x: k*x*x, x_range=(0., 2.), samples=samples)
    k = 3.
    np.testing.assert_allclose(g.get_point_from_function(.5), [.5, height, 0.], atol=1e-12)


@pytest.mark.parametrize("moving", [False, True])
def test_a_sampled_parametric_fill_keeps_each_kink(ax, moving):
    g = ax.plot_parametric_curve(lambda t: (t, t*t), t_range=(2., 0.), samples=3)
    end = P.ValueTracker(1.5).value if moving else 1.5
    area = ax.get_area(g, x_range=(0., end))
    pts = area._base_vertices() if moving else area.get_vertices()
    assert abs(_signed_area(pts)) == pytest.approx(1.375)


def test_live_distance_reweights_chords_after_an_animated_stretch(ax, executable, tmp_path):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=3)
    dot = P.Dot(g.live.point_from_proportion(.25), key="rider")
    scene = P.Scene(fps=10)
    scene.add(g, dot)
    scene.play(g.animate(run_time=1., rate_func=P.linear).stretch(2., 0, about_point=P.ORIGIN))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 5, 10):
        w = 1. + f/10
        a = .25 * (1 + math.hypot(w, 3.)/math.hypot(w, 1.))
        np.testing.assert_allclose(ev.points("rider", f).mean(axis=0), [a*w, a, 0.], atol=1e-6)


def test_a_moving_fill_keeps_its_sampling_density_on_a_scaled_axis():
    ax = P.Axes(x_range=(0., 2.), y_range=(0., 4.), x_length=2., y_length=4., tips=False,
                x_axis_config={"scaling": LinearBase(-.01)})
    k = P.ValueTracker(1.)
    g = ax.plot(lambda x: k.value*(100*x)**2, x_range=(0., 2., .02))
    assert abs(_signed_area(ax.get_area(g)._base_vertices())) == pytest.approx(8/3, abs=.001)


@pytest.mark.parametrize("query", ["point", "height", "slope"])
def test_clip_start_captures_the_graph_data_too(ax, query, executable, tmp_path):
    from palladion.mobject import at_start

    k = P.ValueTracker(1.)
    g = ax.plot(lambda x: k.value*x)
    dot = P.Dot(key="marker")
    scene = P.Scene(fps=10)
    scene.add(k, ax, g, dot)
    if query == "point":
        target = at_start(ax).i2gp(1., at_start(g))
    elif query == "height":
        target = [1., at_start(ax).i2gc(1., at_start(g))[1], 0.]
    else:
        target = [1., at_start(ax).slope_of_tangent(1., at_start(g)), 0.]
    scene.play(dot.animate(run_time=1., rate_func=P.linear).move_to(target),
               k.animate(run_time=1., rate_func=P.linear).set_value(2.))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 5, 10):
        np.testing.assert_allclose(ev.points("marker", f).mean(axis=0), [f/10, f/10, 0.], atol=1e-6)


@pytest.mark.parametrize("samples", [None, 3])
@pytest.mark.parametrize("query", ["height", "slope", "strips"])
def test_live_data_depend_on_the_source_even_without_a_point_read(ax, query, samples):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=samples)
    h = ax.plot(lambda x: 2*x, x_range=(0., 2.))
    upper = ax.plot(lambda x: 4., x_range=(0., 2.))
    if query == "height":
        follower = P.Dot([0., ax.live.i2gc(.5, g.live)[1], 0.])
    elif query == "slope":
        follower = P.Dot([0., ax.live.slope_of_tangent(.5, g.live), 0.])
    else:
        follower = ax.live.get_riemann_rectangles(upper.live, bounded_graph=g.live, count=2)
    scene = P.Scene()
    scene.add(ax, upper, g, follower)
    scene.play(P.Transform(g, h))
    with pytest.raises(NotImplementedError, match="TRANSFORM_LIVE"):
        scene.to_wire()


@pytest.mark.parametrize("mixed", [False, True])
def test_data_survive_an_unknown_pose_but_not_a_replacement(ax, mixed):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.))
    h = ax.plot(lambda x: x)
    scene = P.Scene()
    scene.add(ax, h)
    if mixed:
        scene.play(P.Create(g), P.Transform(h, ax.plot(lambda x: -x)))
        with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
            ax.i2gc(.5, h)
    else:
        scene.add(g)
        scene.play(g.animate(rate_func=lambda t: t/2).shift(P.UP))
    assert ax.i2gc(.5, g) == pytest.approx((.5, .25))
    assert ax.slope_of_tangent(.5, g) == pytest.approx(1.)
    np.testing.assert_allclose(ax.i2gp(.5, g), [.5, .25, 0.], atol=1e-12)
    if mixed:
        ax.get_area(g)  # drawn whole beside the other plot's morph
    else:
        with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
            ax.get_area(g)
    scene.to_wire()


@pytest.mark.parametrize("live_axes", [False, True])
def test_standalone_sampled_fill_clips_knots_in_local_x(ax, live_axes, executable, tmp_path):
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2.), samples=3)
    area = (ax.live if live_axes else ax).get_area(g.live, key="area")
    scene = P.Scene(fps=10)
    scene.add(g, area)
    scene.play(g.animate(run_time=1., rate_func=P.linear).shift(P.RIGHT))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 5, 10):
        pts = ev.points("area", f)
        assert abs(_signed_area(pts)) == pytest.approx(3., abs=1e-6)
        assert min(pts[:, 0]) == pytest.approx(f/10, abs=1e-6)


@pytest.mark.parametrize("samples", [None, 3])
@pytest.mark.parametrize("moving", [False, True])
def test_path_area_projects_real_endpoints_not_parameters(ax, moving, samples):
    g = ax.plot_parametric_curve(lambda t: (2*t, t), t_range=(0., 1.), samples=samples)
    end = P.ValueTracker(1.).value if moving else 1.
    area = ax.get_area(g, x_range=(.25, end))
    pts = area._base_vertices() if moving else area.get_vertices()
    assert abs(_signed_area(pts)) == pytest.approx(1 - .25**2, abs=1e-6)
    np.testing.assert_allclose(pts[[0, -1], :2], [[.5, 0.], [2., 0.]], atol=1e-12)


def test_parameterized_strips_must_not_treat_t_as_cartesian_x(ax):
    g = ax.plot_parametric_curve(lambda t: (2*t, t), t_range=(0., 1.))
    with pytest.raises(NotImplementedError, match="axes.plot"):
        ax.get_riemann_rectangles(g, count=2)


def test_rotating_the_plot_does_not_flatten_secant_labels(ax):
    g = ax.plot(lambda x: 2*x)
    P.VGroup(ax, g).rotate(math.pi/2, about_point=P.ORIGIN)
    d = ax.get_secant_slope_group(0., g, dx=1., dx_label=P.Rectangle(width=2., height=.5),
                                  dy_label=P.Rectangle(width=2., height=.5))
    assert d.dx_label.width == pytest.approx(.8)
    assert d.df_label.height == pytest.approx(.2)


def test_a_secant_label_with_a_solid_fits_the_rise_in_the_picture(ax):
    label = P.Rectangle(width=.2, height=2).add(P.Box(.1, 1, 5))
    d = ax.get_secant_slope_group(0., ax.plot(lambda x: x), dx=1., dx_label=label)
    assert d.dx_label.length_over_dim(1) == pytest.approx(.8)
    assert d.dx_label.get_center() == pytest.approx((.5, -.8, 0))


def test_live_secant_labels_keep_their_authored_size_and_follow_the_legs(ax, executable, tmp_path):
    g = ax.plot(lambda x: x*x)
    pair = P.VGroup(ax, g)
    d = ax.live.get_secant_slope_group(.5, g.live, dx=.5, dx_label=P.Rectangle(width=.2, height=.1, key="dx"))
    scene = P.Scene(fps=10)
    scene.add(pair, d)
    scene.play(pair.animate(run_time=1., rate_func=P.linear).shift(P.UP))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 5, 10):
        pts = ev.points("dx", f)
        assert np.ptp(pts[:, 1]) == pytest.approx(.1, abs=1e-6)
        assert np.mean(pts[:, 0]) == pytest.approx(.75, abs=1e-6)
        assert np.mean(pts[:, 1]) == pytest.approx(.15 + f/10, abs=1e-6)


def test_absolute_time_cannot_be_half_captured_as_a_plot_snapshot(ax):
    from palladion.mobject import at_start

    g = ax.plot(lambda x: x + P.expr.time())
    with pytest.raises(NotImplementedError, match="at_start.*time.*tracker"):
        at_start(ax).i2gp(1., at_start(g))


@pytest.mark.parametrize("derived", ["derivative", "antiderivative"])
def test_a_live_derived_trace_never_silently_outlives_its_source(ax, derived):
    g = ax.plot(lambda x: x*x, x_range=(0., 2.))
    if derived == "derivative":
        follower = ax.plot_derivative_graph(g.live, x_range=(0., 2.))
    else:
        follower = ax.plot_antiderivative_graph(g.live, samples=3, x_range=(0., 2.))
    scene = P.Scene()
    scene.add(ax, g, follower)
    scene.play(P.Transform(g, ax.plot(lambda x: 2*x)))
    with pytest.raises(NotImplementedError, match="TRANSFORM_LIVE"):
        scene.to_wire()


@pytest.mark.parametrize("samples", [None, 3])
@pytest.mark.parametrize("live", [False, True])
def test_a_gap_outside_the_shared_span_cannot_block_a_fill(ax, samples, live, executable, tmp_path):
    path = ax.plot_parametric_curve(lambda t: (t, 2.), t_range=(0., 2.), samples=samples,
                                    discontinuities=[1.], dt=.25)
    lower = ax.plot(lambda x: 1., x_range=(0., .5))
    if live:
        area = ax.live.get_area(path.live, bounded_graph=lower.live, key="fill")
        scene = P.Scene(fps=10)
        pair = P.VGroup(ax, path, lower)
        scene.add(pair, area)
        scene.play(pair.animate(run_time=1., rate_func=P.linear).shift(P.UP))
        ev = Evaluated(executable, scene, tmp_path)
        for f in (0, 5, 10):
            pts = ev.points("fill", f)
            assert abs(_signed_area(pts)) == pytest.approx(.5, abs=1e-6)
            assert min(pts[:, 1]) == pytest.approx(1. + f/10, abs=1e-6)
    else:
        area = ax.get_area(path, bounded_graph=lower)
        assert abs(_signed_area(area.get_vertices())) == pytest.approx(.5)
    with pytest.raises(NotImplementedError, match="axes.plot"):
        ax.get_area(ax.plot_parametric_curve(lambda t: (2*t, 2.), t_range=(0., 2.)), bounded_graph=lower)


@pytest.mark.parametrize("samples", [None, 3])
@pytest.mark.parametrize("moving", [False, True])
def test_standalone_fill_keeps_its_own_x_on_an_unrelated_scale(samples, moving, executable, tmp_path):
    ax = P.Axes(x_range=(-3., 3.), y_range=(-3., 3.), x_length=3., y_length=6., tips=False)
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2.), samples=samples)
    if not moving:
        pts = ax.get_area(g).get_vertices()
        assert abs(_signed_area(pts)) == pytest.approx(8/3 if samples is None else 3., abs=1e-4)
        np.testing.assert_allclose(pts[-1], [2., 0., 0.], atol=1e-12)
        return
    end = P.ValueTracker(1.)
    area = ax.get_area(g, x_range=(0., end.value), key="fill")
    scene = P.Scene(fps=10)
    scene.add(g, area, end)
    scene.play(end.animate(run_time=1., rate_func=P.linear).set_value(2.))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 5, 10):
        x = 1. + f/10
        want = x**3/3 if samples is None else .5*x**2 + (x-1)**2
        pts = ev.points("fill", f)
        assert abs(_signed_area(pts)) == pytest.approx(want, abs=1e-4)
        assert max(pts[:, 0]) == pytest.approx(x, abs=1e-6)
