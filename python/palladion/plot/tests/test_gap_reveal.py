"""The drawing, its analytic tip and the placement controls respect the same pen lifts."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.ir.schema_fb import PathVerb
from palladion.plot.tests.test_reveal import _revealed_ends


@pytest.mark.parametrize("sign", [1, -1])
def test_create_lands_on_the_next_piece_at_the_transition(executable, tmp_path, sign):
    g = P.FunctionGraph(lambda x: x*x, x_range=(-2*sign, 2*sign, .1), discontinuities=[0], dt=.3)
    # .575 maps just *inside* the gap in binary64. Only the generated
    # transition may round inward, not a user's query at that fraction.
    with pytest.raises(ValueError, match="declared gap"):
        g.at_fraction(.575)
    tip = P.ValueTracker(g.reveal_tip.point[0], key="tip")
    s = P.Scene(fps=30)
    s.add(g, tip)
    s.play(P.Create(g, run_time=.2, rate_func=P.linear))
    ev = Evaluated(executable, s, tmp_path)
    assert ev.prop("tip", "value", 3)[0] == pytest.approx(sign * .3, abs=1.e-15)


@pytest.mark.parametrize("sign", [1, -1])
def test_placement_does_not_sample_past_a_piece_end(sign):
    # np.arange(-2, -.7 - .1, .1) ends just beyond -.7 - .1.
    def height(x):
        return 100. if -.7 - .1 < sign*x < -.7 + .1 else 0.

    g = P.FunctionGraph(height, x_range=(-2*sign, sign, .1), discontinuities=[-.7*sign], dt=.1, samples=4)
    assert g.get_top()[1] == 0.


def test_sampled_reveal_keeps_the_overshooting_step_on_its_piece():
    g = P.FunctionGraph(lambda x: x, x_range=(-2, 1, .1), discontinuities=[-.7], dt=.1, samples=4)
    # 13 curves, including the clamped last step, then 16 curves.
    assert _revealed_ends(g, None, P.linear, 12/29)[1] == pytest.approx(.5)


@pytest.mark.parametrize("prop", ["trim_start", "trim_end"])
def test_nan_trim_cannot_snap_a_constant_tip_to_a_gap_edge(executable, tmp_path, prop):
    g = P.ParametricFunction(lambda t: (1., 2., 0.), t_range=(-2., 2., .1), discontinuities=[0.])
    setattr(g.node, prop, float("nan"))
    tip = g.reveal_tip
    s = P.Scene(fps=30)
    s.add(g, P.ValueTracker(tip.point[0], key="x"), P.ValueTracker(tip.tangent[1], key="dy"))
    s.wait(.1)
    ev = Evaluated(executable, s, tmp_path)
    assert np.isnan([ev.prop(k, "value", 0)[0] for k in ("x", "dy")]).all()


@pytest.mark.parametrize("dashed", [False, True])
def test_close_endpoints_do_not_join_declared_subpaths(dashed):
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2., .25), discontinuities=[1.])
    path = P.DashedVMobject(g) if dashed else g
    if dashed:
        assert list(path.node.verbs).count(PathVerb.MoveTo) == 2
    left, right = path.get_subpaths()
    assert left[-1, 0] < 1. < right[0, 0]


def test_dashed_plot_keeps_its_break_after_reversal_and_placement():
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2., .25), discontinuities=[.5])
    d = P.DashedVMobject(g).reverse_direction().shift(P.RIGHT)
    right, left = d.get_subpaths()
    assert right[-1, 0] > 1.5 > left[0, 0]
    assert list(d.node.verbs).count(PathVerb.MoveTo) == 2


@pytest.mark.parametrize("edit", [lambda d: d.get_subcurve(.2, .8), lambda d: d.copy().insert_n_curves(1)])
def test_dashed_plot_break_follows_the_retained_cubics(edit):
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2., .25), discontinuities=[1.])
    d = edit(P.DashedVMobject(g))
    left, right = d.get_subpaths()
    assert left[-1, 0] < 1. < right[0, 0]
    assert list(d.node.verbs).count(PathVerb.MoveTo) == 2
    assert list(d.node.verbs).index(PathVerb.MoveTo, 1) == 1 + len(left)//4


def test_replacing_a_dashed_plot_with_as_many_continuous_cubics_drops_the_break():
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2., .25), discontinuities=[1.])
    d = P.DashedVMobject(g)
    d.set_points_as_corners([i*P.RIGHT for i in range(9)])
    assert len(d.get_subpaths()) == 1
    assert list(d.node.verbs).count(PathVerb.MoveTo) == 1
