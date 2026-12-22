"""A slope query reads what the graph captured: a traced plot's formula differentiated, a
sampled plot's drawn chord. Scalar, array and live queries agree, a derivative graph keeps
the pieces its source sampled, and no slope reaches across a gap or rounds its step away."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.plot import LogBase
from palladion.plot._strip_sample import OutsideSamples
from palladion.plot.regions import at_base


def _live(ax, graph, x, **kwargs):
    t = P.ValueTracker(x)
    return at_base([ax.slope_of_tangent(t.value, graph, **kwargs)], "slope")[0]


def _pieces(graph):
    times = graph._boundary_times()
    return [float(t) for t in times]


# -- a derivative keeps its source's captured pieces --------------------------------------
@pytest.mark.parametrize("source", [4, None])
@pytest.mark.parametrize("samples", [4, None])
def test_a_sampled_derivative_keeps_the_gap_its_source_captured(source, samples):
    ax = P.Axes(x_range=(0, 2), y_range=(0, 5))
    breaks = [1.]
    g = ax.plot(lambda x: float(x)**2, x_range=(0., 2.), discontinuities=breaks, dt=.1, samples=source)
    breaks.append(.5)  # the list the plot holds; its samples were taken before
    d = ax.plot_derivative_graph(g, samples=samples)
    assert _pieces(d) == pytest.approx([0., .9, 1.1, 2.])
    rows = np.asarray(d.node.values)
    assert np.isnan(rows).any(axis=1).sum() == 1  # one break, at the gap
    n = (len(rows) + 1)//2 - 1
    xs = np.concatenate([np.linspace(.0, .9, n), np.linspace(1.1, 2., n)])
    want = np.array([ax.c2p(x, ax.slope_of_tangent(x, g))[:2] for x in xs])
    np.testing.assert_allclose(rows[np.isfinite(rows).all(axis=1)], want, atol=1e-12)


def test_a_derivative_over_a_given_range_keeps_only_the_sampled_part_of_it():
    ax = P.Axes(x_range=(0, 3), y_range=(0, 5))
    g = ax.plot(lambda x: x, x_range=(0., 2.), discontinuities=[1.], dt=.1, samples=4)
    d = ax.plot_derivative_graph(g, x_range=(.5, 3.), samples=3)
    assert _pieces(d) == pytest.approx([.5, .9, 1.1, 2.])
    d = ax.plot_derivative_graph(g, samples=3, discontinuities=[1.5], dt=.1)
    assert _pieces(d) == pytest.approx([0., .9, 1.1, 1.4, 1.6, 2.])
    assert np.isnan(np.asarray(d.node.values)).any(axis=1).sum() == 2


# -- arrays: the same answer as each scalar -----------------------------------------------
@pytest.mark.parametrize("samples, expected", [(None, [1., 2., 3.]), (5, [1.5, 2.5, 3.5])])
def test_an_array_of_inputs_reads_each_one(samples, expected):
    ax = P.Axes(x_range=(0, 2), y_range=(0, 5))
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=samples)
    xs = np.array([.5, 1., 1.5])
    np.testing.assert_allclose(ax.slope_of_tangent(xs, g), expected, rtol=1e-9)
    np.testing.assert_allclose(ax.angle_of_tangent(xs, g), [ax.angle_of_tangent(x, g) for x in xs], rtol=0)


@pytest.mark.parametrize("samples", [5, None])
def test_a_vectorized_derivative_plot_draws_the_same_samples(samples):
    ax = P.Axes(x_range=(0, 2), y_range=(0, 5))
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=samples)
    each = ax.plot_derivative_graph(g, samples=5)
    batch = ax.plot_derivative_graph(g, samples=5, use_vectorized=True)
    np.testing.assert_allclose(np.asarray(batch.node.values), np.asarray(each.node.values), rtol=1e-12)


# -- mappings: a derivative's domain is its source's data ----------------------------------
def _log_axes():
    return P.Axes(x_range=(3, 4, .5), y_range=(0, 5), tips=False, x_axis_config={"scaling": LogBase()})


def test_equivalent_log_axes_keep_the_sampled_ends():
    src, other = _log_axes(), _log_axes()
    g = src.plot(lambda x: x/1000, x_range=(3., 4.), samples=4)
    assert src.slope_of_tangent(1000., g) == pytest.approx(1e-3)
    d = other.plot_derivative_graph(g, samples=5)
    assert (d.t_min, d.t_max) == (3., 4.)
    rows = np.asarray(d.node.values)
    assert np.isfinite(rows).all()
    np.testing.assert_allclose([other.p2c([*p, 0.])[1] for p in rows], 1e-3, rtol=1e-9)


@pytest.mark.parametrize("log_source", [True, False])
def test_a_derivative_on_axes_of_another_scaling_stays_in_the_samples(log_source):
    log, linear = _log_axes(), P.Axes(x_range=(1000, 10000, 1000), y_range=(0, 5), tips=False)
    src, dst = (log, linear) if log_source else (linear, log)
    g = src.plot(lambda x: x/1000, x_range=(3., 4.) if log_source else (1000., 10000.), samples=4)
    d = dst.plot_derivative_graph(g, samples=5)
    rows = np.asarray(d.node.values)
    assert np.isfinite(rows).all()
    xs = [dst.p2c([*p, 0.])[0] for p in rows]
    assert xs[0] == pytest.approx(1000.) and xs[-1] == pytest.approx(10000.)


# -- scale: no difference step to fit or to round away -------------------------------------
@pytest.mark.parametrize("lo, hi, f, x, slope", [
    (0., 1e-9, lambda x: x*1e9, 3e-10, 1e9),
    (1e9, 1e9 + 2, lambda x: (x - 1e9)**2, 1e9 + .5, 1.),
])
def test_a_sampled_slope_is_its_drawn_chord_at_any_scale(lo, hi, f, x, slope):
    ax = P.Axes(x_range=(lo, hi, (hi - lo)/2), y_range=(0, 4))
    g = ax.plot(f, x_range=(lo, hi), samples=3)
    fixed = ax.slope_of_tangent(x, g)
    assert fixed == pytest.approx(slope, rel=1e-9)
    assert _live(ax, g, x) == fixed
    assert ax.slope_of_tangent(hi, g) == pytest.approx(ax.slope_of_tangent(hi - (hi - lo)/4, g), rel=1e-12)


def test_a_traced_slope_far_from_the_origin_is_not_rounded_to_zero():
    ax = P.Axes(x_range=(1e9, 1e9 + 2, 1), y_range=(0, 4))
    g = ax.plot(lambda x: (x - 1e9)**2, x_range=(1e9, 1e9 + 2))
    assert ax.slope_of_tangent(1e9 + .5, g) == pytest.approx(1., rel=1e-6)
    assert _live(ax, g, 1e9 + .5) == pytest.approx(1., rel=1e-6)


# -- gaps: a slope never reaches across one ------------------------------------------------
def _broken():
    ax = P.Axes(x_range=(0, 2), y_range=(0, 5))
    return ax, ax.plot(lambda x: x if x < 1 else 3*x, x_range=(0., 2.), discontinuities=[1.], dt=.1, samples=4)


def test_a_piece_end_beside_a_gap_takes_the_inward_chord():
    ax, g = _broken()
    assert ax.slope_of_tangent(.9, g) == pytest.approx(1.)
    assert ax.slope_of_tangent(1.1, g) == pytest.approx(3.)
    assert _live(ax, g, .9) == ax.slope_of_tangent(.9, g)
    with pytest.raises(OutsideSamples):
        ax.slope_of_tangent(1., g)
    assert math.isnan(_live(ax, g, 1.))


def test_a_given_step_stays_inside_the_piece_that_holds_x():
    ax, g = _broken()
    assert ax.slope_of_tangent(.85, g, dx=.3) == pytest.approx(1.)  # x - dx, not across to 1.15
    assert _live(ax, g, .85, dx=.3) == pytest.approx(1.)
    with pytest.raises(OutsideSamples):
        ax.slope_of_tangent(.5, g, dx=.6)  # no width .6 on either side inside [0, .9]
    assert math.isnan(_live(ax, g, .5, dx=.6))


def test_a_given_step_on_a_traced_plot_is_manims_secant():
    ax = P.Axes(x_range=(0, 2), y_range=(0, 5))
    g = ax.plot(lambda x: x*x, x_range=(0., 2.))
    assert ax.slope_of_tangent(.5, g, dx=.5) == pytest.approx(1.5)
    assert ax.slope_of_tangent(.5, g, dx=-.5) == pytest.approx(.5)


def test_live_and_fixed_chords_agree_on_log_axes():
    ax = _log_axes()
    g = ax.plot(lambda x: x*x/1e6, x_range=(3., 4.), samples=5)
    for x in (1000., 2000., 5623.4, 9999., 10000.):
        assert _live(ax, g, x) == ax.slope_of_tangent(x, g)


def test_a_polar_trace_keeps_manims_radius_secant():
    ax = P.PolarPlane() if hasattr(P, "PolarPlane") else P.Axes()
    g = ax.plot_polar_graph(lambda th: 2 + np.cos(th))
    x = .7
    want = math.atan2(math.cos(x + 1e-8) - math.cos(x), x + 1e-8 - x)
    assert ax.angle_of_tangent(x, g) == pytest.approx(want)


def test_a_numbers_only_radius_secant_reads_the_sampled_radii():
    ax = P.Axes()
    g = ax.plot_polar_graph(lambda th: 2 + math.cos(th), theta_range=(0., 2.), samples=3)
    assert ax.angle_of_tangent(.7, g) == pytest.approx(math.atan2(math.cos(1.) - 1., 1.))


def test_a_slope_on_a_graph_that_varies_follows_it():
    ax = P.Axes(x_range=(0, 2), y_range=(0, 5))
    k = P.ValueTracker(3.)
    g = ax.plot(lambda x: k.value*x*x, x_range=(0., 2.))
    assert at_base([ax.slope_of_tangent(.5, g)], "slope")[0] == pytest.approx(3.)
    assert at_base([ax.slope_of_tangent(.5, g, dx=.5)], "slope")[0] == pytest.approx(4.5)


def test_the_engine_reads_the_same_chord_as_python(executable, tmp_path):
    from palladion.animation.tests.golden import Evaluated

    ax = P.Axes(x_range=(3, 4, .5), y_range=(0, 5), tips=False, x_axis_config={"scaling": LogBase()})
    g = ax.plot(lambda x: x*x/1e7, x_range=(3., 4.), samples=5)
    x = P.ValueTracker(1000.)
    dot = P.Dot(ax.c2p(1., ax.slope_of_tangent(x.value, g)/1e-3), key="dot")
    scene = P.Scene(fps=30)
    scene.add(x, g, dot)
    scene.play(x.animate(run_time=1., rate_func=P.linear).set_value(10000.))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 7, 15, 29, 30):
        u = 1000. + 9000.*f/30
        want = ax.c2p(1., ax.slope_of_tangent(u, g)/1e-3)
        np.testing.assert_allclose(ev.points("dot", f).mean(axis=0), want, atol=1e-6)


def test_discontinuities_may_be_an_array():
    ax = P.Axes(x_range=(0, 3), y_range=(0, 3))
    g = ax.plot(lambda x: x, samples=4, discontinuities=np.array([1., 2.]))
    d = ax.plot_derivative_graph(g, samples=4)
    assert np.isnan(np.asarray(d.node.values)[:, 0]).sum() == 2
