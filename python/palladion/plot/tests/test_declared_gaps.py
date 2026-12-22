"""Declared holes are part of the data, even if the formula itself is smooth."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.core import ParametricCurve


def _runs(ev, frame):
    path = ev.node("curve", frame)["geometry"]
    assert path["complete"]
    xy = np.array([float.fromhex(v) for v in path["points"]]).reshape(-1, 2)
    starts = [i for i, verb in enumerate(path["verbs"]) if verb == "MoveTo"]
    assert starts[0] == 0
    return np.split(xy, starts[1:])


@pytest.mark.parametrize("backwards", [False, True])
def test_traced_holes_retain_a_narrow_live_island(executable, tmp_path, backwards):
    # A gap search with resolution range * 2^-32 could swallow the middle
    # island whole. The graph has no natural jumps for the evaluator to find.
    eps = 2.**-37
    k = P.ValueTracker(1.)
    ends = (2., 0.) if backwards else (0., 2.)
    g = P.FunctionGraph(lambda x: k.value*x, x_range=ends, key="curve",
                        discontinuities=[1.25 + eps, .75], dt=.25)
    assert isinstance(g.node, ParametricCurve)
    s = P.Scene(fps=30)
    s.add(k, g)
    s.play(k.animate(run_time=.2, rate_func=P.linear).set_value(2.))
    ev = Evaluated(executable, s, tmp_path)
    want = np.array([[0., .5], [1., 1. + eps], [1.5 + eps, 2.]])
    if backwards:
        want = want[::-1, ::-1]
    for frame in (0, 3, 6):
        runs = _runs(ev, frame)
        assert len(runs) == 3
        for piece, limits in zip(runs, want, strict=True):
            np.testing.assert_array_equal(piece[[0, -1], 0], limits)
            np.testing.assert_allclose(piece[:, 1], (1 + frame/6) * piece[:, 0])


@pytest.mark.parametrize("samples", [4, None])
def test_overlapping_holes_do_not_create_a_phantom_piece(samples):
    ax = P.Axes()
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=samples,
                discontinuities=[1., .9], dt=.2)
    with pytest.raises(ValueError):
        ax.i2gp(.95, g)
    assert ax.i2gc(.7, g)[1] == pytest.approx(.49)
    assert ax.i2gc(1.2, g)[1] == pytest.approx(1.44)


@pytest.mark.parametrize("samples", [4, None])
def test_edge_gaps_cannot_add_points_outside_the_plot(samples):
    ax = P.Axes(x_range=(0., 2.), y_range=(0., 2.), x_length=2, y_length=2)
    g = ax.plot(lambda x: 1., samples=samples, discontinuities=[0., 2.], dt=.25)
    np.testing.assert_allclose(g.get_start(), ax.c2p(.25, 1.))
    np.testing.assert_allclose(g.get_end(), ax.c2p(1.75, 1.))
    assert ax.get_area(g).width == pytest.approx(1.5)
    assert sum(r.width for r in ax.get_riemann_rectangles(g, count=3)) == pytest.approx(1.5)


@pytest.mark.parametrize("samples", [4, None])
def test_cuts_are_normalized_before_scaling_and_captured_once(samples):
    from palladion.plot import LogBase

    ax = P.Axes(x_range=(0, 2), y_range=(0, 100), tips=False, x_axis_config={"scaling": LogBase()})
    holes = [1., .875, 1., 0.]
    g = ax.plot(lambda x: x, samples=samples, discontinuities=holes, dt=.125)
    holes.clear()
    assert g._boundary_times() == [.125, .75, 1.125, 2.]
    if samples:
        assert np.isnan(g.node.values[:, 0]).sum() == 1
    else:
        assert g.node.cuts == (.75, 1.125)
        assert g.node.t_range == (.125, 2.)
    np.testing.assert_allclose(g.get_start(), ax.c2p(10**.125, 10**.125), atol=1e-12)


@pytest.mark.parametrize("t, dt, error", [
    (1., 2., "no.*piece"),
    (1., -1., "positive"),
    (1., 0., "positive"),
    (1., 1.e-20, "widen"),
    (1., np.inf, "finite"),
    (np.nan, .1, "finite"),
])
def test_unusable_cuts_are_refused_before_tracing(t, dt, error):
    with pytest.raises(ValueError, match=error):
        P.FunctionGraph(lambda x: x, x_range=(0., 2.), discontinuities=[t], dt=dt)


def test_the_placement_spline_never_smooths_across_a_tiny_hole():
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2., .25), discontinuities=[1.], dt=1.e-10)
    for sl, t in zip(g._piece_slices, [(0., 1. - 1.e-10), (1. + 1.e-10, 2.)], strict=True):
        piece = P.FunctionGraph(lambda x: x*x, x_range=(*t, .25))
        np.testing.assert_allclose(g.points[sl], piece.points, atol=1.e-12)


@pytest.mark.parametrize("ends", [(0., 2.), (2., 0.)])
def test_reveal_tip_holds_at_the_near_edge_of_a_hole(executable, tmp_path, ends):
    graph = P.FunctionGraph(lambda x: x*x, x_range=ends, key="curve", discontinuities=[1.], dt=.25)
    fraction = P.ValueTracker(.25)
    graph.node.trim_end = fraction.value
    tip = graph.reveal_tip
    # A point of the *formula* at x=1 would have a different tangent.
    ray = P.Line(tip.point, tip.point + tip.tangent, key="ray")
    s = P.Scene(fps=30)
    s.add(graph, fraction, ray)
    s.play(fraction.animate(run_time=8/30, rate_func=P.linear).set_value(.75))
    ev = Evaluated(executable, s, tmp_path)
    direction = 1 if ends[0] == 0 else -1
    for frame in (0, 2, 3, 4, 5, 6, 8):
        t = 1 + direction * ((frame - 4) / 8 if abs(frame - 4) >= 2 else -.25)
        start, end = ev.points("ray", frame)[[0, -1], :2]
        np.testing.assert_allclose(start, [t, t*t], atol=1e-9)
        tangent = direction * np.array([1., 2*t])
        np.testing.assert_allclose(end - start, tangent / np.linalg.norm(tangent), atol=1e-9)
        # Inside a chord the engine projects onto its certified polyline.
        # At a gap the boundary itself must be present, not approximated.
        tol = 1e-9 if 2 <= frame <= 6 else 2e-4
        np.testing.assert_allclose(_runs(ev, frame)[-1][-1], start, rtol=0., atol=tol)


def test_a_parameter_query_in_a_hole_is_not_the_reveal_tip():
    graph = P.FunctionGraph(lambda x: 1., x_range=(0., 2.), discontinuities=[1.], dt=.25)
    with pytest.raises(ValueError, match="at_fraction.*gap"):
        graph.at_fraction(.5)


def test_a_live_fraction_in_a_hole_cannot_manufacture_a_constant_point(executable, tmp_path):
    graph = P.FunctionGraph(lambda x: 1., x_range=(0., 2.), discontinuities=[1.], dt=.25)
    fraction = P.ValueTracker(.25)
    anchor = graph.at_fraction(fraction.value)
    height = P.ValueTracker(anchor.point[1], key="height")
    direction = P.ValueTracker(anchor.tangent[0], key="direction")
    s = P.Scene(fps=30)
    s.add(fraction, graph, height, direction)
    s.play(fraction.animate(run_time=.2, rate_func=P.linear).set_value(.75))
    ev = Evaluated(executable, s, tmp_path)
    for key in ("height", "direction"):
        assert ev.prop(key, "value", 0)[0] == 1.
        assert np.isnan(ev.prop(key, "value", 3)[0])
        assert ev.prop(key, "value", 6)[0] == 1.


def test_zoom_keeps_the_authored_gap_narrower_than_the_break_search(pld_ir_build):
    from palladion.plot.tests.test_reveal import _draw_points
    from palladion.timeline import view

    # At 1000x this opening spans 33 pixels at 1080p, yet a whole-domain
    # search stops at twice its width. Its endpoints must not be bisected.
    radius = 2.**-13
    g = P.FunctionGraph(lambda x: .5*x, x_range=(-2.**20, 2.**20, 4096),
                        discontinuities=[0.], dt=radius, stroke_width=.002)
    s = P.Scene(fps=30)
    s.add(g)
    view.set_frame(s, height=.008)
    s.wait(.1)
    built = pld_ir_build(s)
    assert built.returncode == 0, built.stderr
    snap = pld_ir_build.snapshot_json(0)
    path = snap["overlay"]["steps"][0]["draws"][0]["geometry"]["value"]
    starts = np.flatnonzero(np.asarray(path["verbs"]) == 0)  # MoveTo
    assert len(starts) == 2
    left, right = np.split(_draw_points(snap), starts[1:])
    np.testing.assert_allclose([left[-1], right[0]], [[-radius, -.5*radius], [radius, .5*radius]], atol=1.e-9)


def test_a_derivative_inherits_the_hole_in_its_evaluated_path(executable, tmp_path):
    ax = P.Axes(x_range=(-2., 2.), y_range=(-2., 2.), x_length=4, y_length=4, tips=False)
    k = P.ValueTracker(.25)
    curve = ax.plot(lambda x: k.value*x*x, discontinuities=[0.], dt=.125)
    derivative = ax.plot_derivative_graph(curve, key="curve")
    assert isinstance(derivative.node, ParametricCurve)
    s = P.Scene(fps=30)
    s.add(k, derivative)
    s.play(k.animate(run_time=.2, rate_func=P.linear).set_value(.5))
    ev = Evaluated(executable, s, tmp_path)
    for frame in (6, 0, 3):
        left, right = _runs(ev, frame)
        assert [left[-1, 0], right[0, 0]] == pytest.approx([-.125, .125])
        for piece in (left, right):
            np.testing.assert_allclose(piece[:, 1], (.5 + frame/12) * piece[:, 0], atol=1e-12)
