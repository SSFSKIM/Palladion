"""Analytic attachments: independent formula, evaluated scene and displayed trim."""

import math

import numpy as np
import pytest

from palladion import Create, FadeIn, Line, Parallel, ParametricFunction, Scene, Sequential, ValueTracker, Wait
from palladion.rate import linear
from palladion.timeline import view
from palladion.plot.tests.test_reveal import _stroked_paths


def test_reveal_uses_the_drawn_trim_not_scene_time_or_the_callable(pld_ir_build):
    # Changing the function's closure after tracing must not move an attachment.
    height = 1.5
    curve = ParametricFunction(lambda t: (t, height * t * t), t_range=(-1, 1, .1))
    height = 4.
    tip = curve.reveal_tip.point
    vertical = Line(tip, tip + [0, -.2, 0])
    scene = Scene(fps=30)
    scene.add(curve, vertical)
    scene.timeline = Sequential(Wait(.5), Create(curve, rate_func=linear, run_time=1), Wait(.1))
    built = pld_ir_build(scene)
    assert built.returncode == 0, built.stderr
    for f in (29, 16, 44, 45):
        x = -1 + (f - 15) / 15
        path, indicator = _stroked_paths(pld_ir_build.snapshot_json(f))
        assert indicator[0] == pytest.approx((x, 1.5 * x * x), abs=1e-6)
        assert path[-1] == pytest.approx(indicator[0], abs=2e-4)


@pytest.mark.parametrize("lo,hi", [(-1, 1), (1, -1)])
def test_unit_tangent_is_oriented_and_transformed_before_normalizing(pld_ir_build, lo, hi):
    x = ValueTracker(.25)
    graph = ParametricFunction(lambda t: (t, t*t), t_range=(lo, hi))
    anchor = graph.at_fraction(x.value)
    ray = Line(anchor.point, anchor.point + anchor.tangent)
    # Scene-space query: nonuniform scale and translation belong to the curve;
    # the view must not be applied twice.
    graph.node.scale = (2., 3., 1.)
    graph.node.translation = (1., -1., 0.)
    s = Scene(fps=30)
    s.add(x, graph, ray)
    view.set_frame(s, center=(x.value, 0.), height=4.)
    s.timeline = Sequential(x.animate(rate_func=linear, run_time=1).set_value(.75), Wait(.1))
    built = pld_ir_build(s)
    assert built.returncode == 0, built.stderr
    for f in (30, 0, 15):
        t = lo + (hi - lo) * (.25 + f / 60)
        _, arm = _stroked_paths(pld_ir_build.snapshot_json(f))
        assert arm[0] == pytest.approx((1 + 2*t, -1 + 3*t*t), abs=1e-6)
        expected = np.array([2., 6*t]) * math.copysign(1, hi - lo) / math.hypot(2., 6*t)
        assert arm[-1] - arm[0] == pytest.approx(expected, abs=1e-6)


def test_retime_and_formula_revision_keep_followers_attached(pld_ir_build):
    # Only the formula and duration change. The tangent is intentionally sensitive
    # to finite-difference approximations at the higher frequency.
    for freq, seconds in ((1., 1), (20., 2)):
        a = ValueTracker(.5)
        g = ParametricFunction(lambda t: (t, a.value * np.sin(freq*t)), t_range=(0., 1., .1))
        tip = g.reveal_tip
        ray = Line(tip.point, tip.point + tip.tangent)
        s = Scene(fps=30)
        s.add(a, g, ray)
        s.timeline = Parallel(Create(g, run_time=seconds, rate_func=linear),
                              FadeIn(ray, run_time=seconds, rate_func=linear),
                              a.animate(run_time=seconds, rate_func=linear).set_value(1.5))
        built = pld_ir_build(s)
        assert built.returncode == 0, built.stderr
        for frame in (2, 11, 25):
            x = frame / 30
            path, arm = _stroked_paths(pld_ir_build.snapshot_json(frame * seconds))
            slope = freq * (.5 + x) * math.cos(freq * x)
            assert arm[0] == pytest.approx((x, (.5 + x) * math.sin(freq * x)), abs=1e-6)
            assert arm[-1] - arm[0] == pytest.approx(np.array([1., slope]) / math.hypot(1., slope), abs=1e-6)
            assert path[-1] == pytest.approx(arm[0], abs=2e-4)


def test_sampled_plot_does_not_claim_analytic_attachment():
    sampled = ParametricFunction(lambda t: (t, math.sin(t)), samples=12)
    with pytest.raises(NotImplementedError, match="traced"):
        sampled.at_fraction(.5)


def test_crossed_trims_collapse_to_the_start_not_the_retracted_end(pld_ir_build):
    g = ParametricFunction(lambda t: (t, t*t), t_range=(-1, 1))
    g.node.trim_start = .75
    g.node.trim_end = .25
    p = g.reveal_tip.point
    s = Scene(fps=30)
    s.add(g, Line(p, p + [0, 1, 0]))
    s.timeline = Wait(1)
    built = pld_ir_build(s)
    assert built.returncode == 0, built.stderr
    indicator = _stroked_paths(pld_ir_build.snapshot_json(0))[-1]
    assert indicator[0] == pytest.approx((.5, .25))


def test_cusp_has_no_directed_tangent(pld_ir_build):
    g = ParametricFunction(lambda t: (t*t, t**3), t_range=(-1, 1))
    tangent = g.at_fraction(.5).tangent
    s = Scene(fps=30)
    s.add(g, Line(tangent, [1, 0, 0]))
    s.timeline = Wait(1)
    built = pld_ir_build(s)
    assert built.returncode == 0, built.stderr
    assert _stroked_paths(pld_ir_build.snapshot_json(0))[-1][0] == pytest.approx((0., 0.))
