"""Default graph labels and vertical projections: valid, stable positions on continuous,
moving and disconnected plots, without calling the author's function again."""

from contextlib import contextmanager

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.conftest import pld_ir as executable  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.plot.regions import at_base
from palladion.theme.default import current_theme


@contextmanager
def _measured(name="g"):
    from palladion.mobject import using_measure_provider
    from palladion.tex.structure import Item, RecordedStructure, Structure, SyntaxNode

    glyph = Structure((Item(source=(0, 1), node=1, ink=(-.3, -.35, .3, .35)),),
                      (SyntaxNode(None, 0, 1, "ScopeRoot"), SyntaxNode(0, 0, 1, "Char")))
    with using_measure_provider(RecordedStructure({name: glyph})):
        yield


def _manim_label_x(ax, f, hi, lo, inside=lambda x: True):
    """Manim's search, right to left over 100 points, skipping what is not drawn."""
    last = None
    for x in np.linspace(hi, lo, 100):
        if not inside(x):
            continue
        last = x
        if ax.c2p(x, f(x))[1] < current_theme().frame_y_radius:
            break
    return last


def _nodes(*values) -> int:
    seen, stack = set(), [v for v in values if isinstance(v, X.Expr)]
    while stack:
        e = stack.pop()
        if id(e) in seen:
            continue
        seen.add(id(e))
        stack.extend(a for a in e.args if isinstance(a, X.Expr))
    return len(seen)


@pytest.mark.parametrize("end", [1., 4.])
def test_a_moving_range_labels_and_projects_symbolically(end):
    ax = P.Axes(x_range=(0, 4), y_range=(0, 4), tips=False)
    tracker = P.ValueTracker(end)
    g = ax.plot(lambda x: x*x, x_range=(0, tracker.value))
    with _measured():
        label = ax.get_graph_label(g, "g", dot=True)
    centre = label.dot.get_center()
    assert any(isinstance(c, X.Expr) for c in centre)
    assert _nodes(*centre) < 400  # one loop, not 100 unrolled candidates
    x = _manim_label_x(ax, lambda x: x*x, end, 0.)
    np.testing.assert_allclose(at_base(centre, "label"), ax.c2p(x, x*x), atol=1e-9)

    lines = ax.get_vertical_lines_to_graph(g, num_lines=3, line_func=P.Line)
    assert len(lines) == 3
    for line, frac in zip(lines, (0., .5, 1.), strict=True):
        x = frac*end
        np.testing.assert_allclose(at_base(line.get_end(), "line"), ax.c2p(x, x*x), atol=1e-9)
        np.testing.assert_allclose(at_base(line.get_start(), "line"), ax.c2p(x, 0.), atol=1e-9)


def test_the_engine_moves_the_label_and_lines_with_the_range(executable, tmp_path):
    ax = P.Axes(x_range=(0, 4), y_range=(0, 4), tips=False)
    tracker = P.ValueTracker(1.)
    g = ax.plot(lambda x: x*x, x_range=(0, tracker.value))
    from palladion.plot.graphing import _label_point

    dot = P.Dot(_label_point(ax, g), key="dot")  # the label's point; its text needs a typesetter
    keys = iter(("foot", "line"))
    lines = ax.get_vertical_lines_to_graph(g, num_lines=2, line_func=lambda a, b, **kw: P.Line(a, b, key=next(keys),
                                                                                                **kw))
    scene = P.Scene(fps=30)
    scene.add(tracker, g, dot, lines)
    scene.play(tracker.animate(run_time=1., rate_func=P.linear).set_value(4.))
    ev = Evaluated(executable, scene, tmp_path)
    for f in (0, 10, 20, 30):
        end = 1. + 3.*f/30
        x = _manim_label_x(ax, lambda x: x*x, end, 0.)
        np.testing.assert_allclose(ev.points("dot", f).mean(axis=0), ax.c2p(x, x*x), atol=1e-6)
        np.testing.assert_allclose(ev.points("line", f)[-1], ax.c2p(end, end*end), atol=1e-6)


def test_a_moving_height_chooses_the_label_point_symbolically():
    ax = P.Axes(x_range=(0, 4), y_range=(0, 4), tips=False)
    k = P.ValueTracker(2.)
    g = ax.plot(lambda x: k.value*x*x, x_range=(0., 4.))
    with _measured():
        label = ax.get_graph_label(g, "g", dot=True)
    centre = label.dot.get_center()
    assert any(isinstance(c, X.Expr) for c in centre)
    x = _manim_label_x(ax, lambda x: 2*x*x, 4., 0.)
    np.testing.assert_allclose(at_base(centre, "label"), ax.c2p(x, 2*x*x), atol=1e-9)


def test_a_constant_label_keeps_manims_candidates_exactly():
    ax = P.Axes(x_range=(0, 4), y_range=(0, 4), tips=False)
    g = ax.plot(lambda x: x*x, x_range=(0., 4.))
    with _measured():
        label = ax.get_graph_label(g, "g", dot=True)
    x = _manim_label_x(ax, lambda x: x*x, 4., 0.)
    np.testing.assert_array_equal(label.dot.get_center(), ax.c2p(x, x*x))


def _gapped(ax, samples=10):
    # The right piece runs far above the frame; the left piece is y = x.
    return ax.plot(lambda x: x if x < 1 else 100., x_range=(0., 2.), discontinuities=[1.], dt=.1, samples=samples)


def _drawn(x):
    return 0. <= x <= .9 or 1.1 <= x <= 2.


def test_a_label_search_finds_the_visible_piece_across_a_gap():
    ax = P.Axes(x_range=(0, 2), y_range=(0, 4), tips=False)
    g = _gapped(ax)
    with _measured():
        label = ax.get_graph_label(g, "g", dot=True)
    x = _manim_label_x(ax, lambda x: x if x < 1 else 100., 2., 0., _drawn)
    assert x <= .9
    np.testing.assert_allclose(label.dot.get_center(), ax.c2p(x, x), atol=1e-10)


@pytest.mark.parametrize("num_lines, xs", [(3, (0., .9, 2.)), (5, (0., .45, .9, 1.55, 2.)), (1, (0.,))])
def test_default_projections_spread_over_the_drawn_pieces(num_lines, xs):
    ax = P.Axes(x_range=(0, 2), y_range=(0, 4), tips=False)
    g = ax.plot(lambda x: x, x_range=(0., 2.), discontinuities=[1.], dt=.1, samples=10)
    lines = ax.get_vertical_lines_to_graph(g, num_lines=num_lines, line_func=P.Line)
    assert len(lines) == num_lines
    for line, x in zip(lines, xs, strict=True):
        np.testing.assert_allclose(line.get_end(), ax.c2p(x, x), atol=1e-10)


def test_a_continuous_default_projection_is_manims_linspace():
    ax = P.Axes(x_range=(0, 2), y_range=(0, 4), tips=False)
    g = ax.plot(lambda x: x*x, x_range=(.5, 1.5))
    lines = ax.get_vertical_lines_to_graph(g, num_lines=7, line_func=P.Line)
    for line, x in zip(lines, np.linspace(.5, 1.5, 7), strict=True):
        np.testing.assert_array_equal(line.get_end(), ax.i2gp(x, g))


def test_explicit_coordinates_in_a_gap_are_still_refused():
    ax = P.Axes(x_range=(0, 2), y_range=(0, 4), tips=False)
    g = _gapped(ax)
    with pytest.raises(ValueError, match="outside the samples"):
        ax.get_vertical_lines_to_graph(g, x_range=(0., 2.), num_lines=3)
    with _measured(), pytest.raises(ValueError, match="outside the samples"):
        ax.get_graph_label(g, "g", x_val=1.)


def test_projection_keeps_the_foot_of_a_moving_point_on_a_tilted_axis():
    axis = P.Line((1., 1., 0.), (3., 3., 0.))
    x = P.ValueTracker(2.)
    foot = axis.get_projection(np.array([x.value, 4., 0.], dtype=object))
    np.testing.assert_allclose(at_base(foot, "foot"), [3., 3., 0.], atol=1e-12)
