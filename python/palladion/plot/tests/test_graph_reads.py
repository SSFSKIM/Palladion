"""A plotted graph supplies one function to annotations, coordinate reads and strips."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.plot.regions import at_base


@pytest.mark.parametrize("samples, y", [(None, .25), (3, .5)])
def test_a_revised_closure_cannot_move_annotations_off_the_plot(samples, y):
    axes = P.Axes(x_range=(0, 2), y_range=(0, 5), tips=False)
    k = 1
    graph = axes.plot(lambda x: k*x*x, x_range=(0., 2.), samples=samples)
    k = 4
    axes.shift(P.LEFT)
    np.testing.assert_allclose(axes.i2gc(.5, graph), [.5, y], atol=1e-12)
    np.testing.assert_allclose(axes.i2gp(.5, graph), axes.c2p(.5, y), atol=1e-12)
    x = P.ValueTracker(.5)
    np.testing.assert_allclose(at_base(axes.i2gp(x.value, graph), "marker"), axes.c2p(.5, y), atol=1e-12)


def test_a_sampled_dot_can_move_on_a_numbers_only_plot(executable, tmp_path):
    ax = P.Axes(x_range=(0., 2.), y_range=(0., 3.), tips=False)
    g = ax.plot(math.sqrt, x_range=(0., 2.), samples=3)
    x = P.ValueTracker(.25)
    dot = P.Dot(ax.i2gp(x.value, g), key="dot")
    scene = P.Scene(fps=30)
    scene.add(x, g, dot)
    scene.play(x.animate(run_time=1., rate_func=P.linear).set_value(2.))
    scene.wait(.1)
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 7, 15, 29, 30):
        u = .25 + 1.75*f/30
        y = u if u <= 1 else 1 + (u-1)*(math.sqrt(2)-1)
        np.testing.assert_allclose(ev.points("dot", f).mean(axis=0), ax.c2p(u, y), atol=1e-6)


def test_standalone_graph_reads_are_not_remapped_to_the_callers_axes():
    ax = P.Axes(x_length=12, y_length=9)
    k = 1
    g = P.FunctionGraph(lambda x: k*x*x, x_range=(0., 2.), samples=3)
    k = 9
    np.testing.assert_allclose(ax.i2gp(1.5, g), [1.5, 2.5, 0.])


def test_sampled_tangent_uses_the_drawn_chord_even_at_the_final_endpoint():
    axes = P.Axes(x_range=(0., 2.), y_range=(0., 4.), tips=False)
    g = axes.plot(lambda x: x*x, x_range=(0., 2.), samples=3)
    assert axes.slope_of_tangent(.25, g) == pytest.approx(1.)
    assert axes.slope_of_tangent(2., g) == pytest.approx(3.)
    slope = axes.plot_derivative_graph(g, samples=5)
    np.testing.assert_allclose(slope.node.values[-1], axes.c2p(2., 3.)[:2], atol=1e-6)


def test_a_sampled_graph_does_not_invent_data_inside_a_gap():
    ax = P.Axes()
    g = ax.plot(lambda x: x, x_range=(0., 2.), discontinuities=[1.], dt=.1, samples=4)
    with pytest.raises(ValueError, match="outside the samples"):
        ax.i2gp(1., g)


def test_default_projection_and_label_use_the_plotted_span():
    from palladion.mobject import using_measure_provider
    from palladion.tex.structure import Item, RecordedStructure, Structure, SyntaxNode

    ax = P.Axes(x_range=(-4, 4), y_range=(-1, 4))
    g = ax.plot(lambda x: x*x, x_range=(.5, 1.5), samples=3)
    lines = ax.get_vertical_lines_to_graph(g, num_lines=3, line_func=P.Line)
    for line, x in zip(lines, (.5, 1., 1.5), strict=True):
        np.testing.assert_allclose(line.get_end(), ax.c2p(x, x*x), atol=1e-10)
    glyph = Structure((Item(source=(0, 1), node=1, ink=(-.3, -.35, .3, .35)),),
                      (SyntaxNode(None, 0, 1, "ScopeRoot"), SyntaxNode(0, 0, 1, "Char")))
    with using_measure_provider(RecordedStructure({"g": glyph})):
        label = ax.get_graph_label(g, "g", dot=True)
    np.testing.assert_allclose(label.dot.get_center(), ax.c2p(1.5, 2.25), atol=1e-10)


def test_a_live_slope_at_the_last_sample_uses_the_same_inward_chord():
    ax = P.Axes(x_range=(0, 2), y_range=(0, 5))
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=3)
    x = P.ValueTracker(2.)
    assert at_base([ax.slope_of_tangent(x.value, g)], "slope")[0] == pytest.approx(3.)


def test_a_sampled_derivative_on_log_axes_uses_the_original_parameter_range():
    from palladion.plot import LogBase

    ax = P.Axes(x_range=(3, 4, .5), y_range=(0, 5), tips=False, x_axis_config={"scaling": LogBase()})
    g = ax.plot(lambda x: x/5000, x_range=(3., 4.), samples=4)
    d = ax.plot_derivative_graph(g, samples=5)
    assert (d.t_min, d.t_max) == (3., 4.)
    assert np.isfinite(d.node.values).all()


@pytest.mark.parametrize("samples, expected", [(None, [.25, 2.25]), (3, [.5, 2.5])])
def test_many_queries_map_the_captured_data_in_a_batch(samples, expected):
    ax = P.Axes(x_range=(0., 2.), y_range=(0., 4.))
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=samples)
    xs = np.array([.5, 1.5])
    np.testing.assert_allclose(ax.i2gc(xs, g)[1], expected)
    np.testing.assert_allclose(ax.i2gp(xs, g), ax.c2p(xs, np.array(expected)), atol=1e-12)
