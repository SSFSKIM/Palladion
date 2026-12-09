"""Function graphs beyond Manim's numbers (C3 V7, M2): a traced function is the engine's
curve and an untraceable one a sampled curve split at its discontinuities; reads are
Manim's points and refuse where there are none; a point on a graph follows a tracker;
regions are clamped to the clip's box; what waits for another child says so; every
kind builds a package. Manim's numbers are the goldens (`test_curves_golden.py`)."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import expr as X
from palladion.core import ParametricCurve as CoreCurve
from palladion.core import SampledCurve, Tracker
from palladion.geometry import Dot, Line
from palladion.mobject import RecordedBoxes, Vector, using_measure_provider
from palladion.plot import Axes, FunctionGraph, ImplicitFunction, ParametricCurve, ParametricFunction
from palladion.theme.colors import BLUE
from palladion.theme.default import current_theme
from palladion.timeline import Scene

from .test_coords import at

BOXES = RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))


def _at_param(e, t: float) -> float:
    """A traced component at its parameter `t`."""
    from palladion.ir.schema_fb import ExprOp as Op

    if not isinstance(e, X.Expr):
        return float(e)
    if e.op == Op.Const:
        return e.value
    if e.op == Op.Param:
        return t
    args = [_at_param(a, t) for a in e.args]
    return {Op.Add: lambda a, b: a + b, Op.Sub: lambda a, b: a - b, Op.Mul: lambda a, b: a * b,
            Op.Div: lambda a, b: a / b, Op.Neg: lambda a: -a, Op.Tan: math.tan}[e.op](*args)


def test_a_traced_function_is_the_engines_curve() -> None:
    ax = Axes()
    g = ax.plot(np.tan, x_range=(-3, 3))
    assert isinstance(g.node, CoreCurve) and g.node.t_range == (-3.0, 3.0)
    assert ParametricCurve is ParametricFunction
    # The curve's x and y are the axes' conversion of (t, tan t), which the engine samples.
    for t in (-1.0, 0.25, 2.5):
        np.testing.assert_allclose([_at_param(c, t) for c in g.node.components], ax.c2p(t, math.tan(t))[:2],
                                   rtol=1e-15, atol=1e-12)


def test_an_untraceable_function_is_sampled_in_pieces_split_at_its_discontinuities() -> None:
    ax = Axes()
    g = ax.plot(lambda x: math.tan(x), x_range=(-3, 3), discontinuities=[-math.pi / 2, math.pi / 2], samples=50)
    node = g.node
    assert isinstance(node, SampledCurve) and node.values.shape == (3 * 50 + 2, 2)
    breaks = np.flatnonzero(np.isnan(node.values[:, 0]))
    assert list(breaks) == [50, 101]  # one point that is not finite between pieces: the engine starts a new run
    np.testing.assert_allclose(node.values[49], ax.c2p(-math.pi / 2 - 1e-8, math.tan(-math.pi / 2 - 1e-8))[:2])
    # Without discontinuities, one piece of `samples` points joined across the poles, as Manim joins them.
    assert not np.isnan(ax.plot(lambda x: math.tan(x), samples=10).node.values).any()


def test_function_graph_defaults_are_manims() -> None:
    f = FunctionGraph(lambda x: x * x)
    r = current_theme().frame_x_radius
    assert (f.t_min, f.t_max, f.t_step) == (-r, r, 0.01)
    assert f.underlying_function(3.0) == 9.0
    np.testing.assert_array_equal(f.get_point_from_function(2.0), (2.0, 4.0, 0.0))
    assert f.get_color().hex == "#FFFF00"
    assert f.get_stroke_width() == 4 and f.node.stroke_width == pytest.approx(0.04)


def test_a_graph_moves_as_manims_and_its_function_does_not() -> None:
    f = FunctionGraph(lambda x: x * x / 4, x_range=(-2, 2))
    start = f.get_start()
    f.shift((1.0, 0.5, 0.0))
    np.testing.assert_allclose(f.get_start(), start + (1.0, 0.5, 0.0))
    np.testing.assert_allclose(f.node.translation, (1.0, 0.5, 0.0))  # the engine's curve moves by its node
    np.testing.assert_array_equal(f.get_point_from_function(-2.0), (-2.0, 1.0, 0.0))  # Manim's: the raw function


def test_a_point_on_a_graph_follows_a_tracker() -> None:
    ax = Axes(x_range=(-1, 5, 1), y_range=(-2, 3, 1), x_length=6, y_length=4)
    g = ax.plot(lambda x: x * x / 4)
    value = Tracker().read("value")
    p = ax.i2gp(value, g)
    assert isinstance(p, Vector) and value in X.leaves(p[1])
    for v in (0.5, 2.0):
        np.testing.assert_allclose(at(p, v), ax.i2gp(v, g), atol=1e-12)


def test_a_graph_of_a_tracker_is_traced_and_its_points_are_not_numbers() -> None:
    ax = Axes()
    k = Tracker().read("value")
    g = ax.plot(lambda x: k * np.sin(x))
    assert isinstance(g.node, CoreCurve) and any(k in X.leaves(c) for c in g.node.components)
    with pytest.raises(TypeError, match=r"axes\.i2gp\(x, graph\)"):
        g.get_center()
    for v in (0.5, 2.0):
        np.testing.assert_allclose(at(ax.i2gp(1.0, g), v), ax.c2p(1.0, v * math.sin(1.0)), atol=1e-12)


def test_a_region_beyond_the_clip_box_is_clamped_to_it() -> None:
    ax = Axes()
    g = ax.plot(lambda x: 1 / x, x_range=(1e-5, 7))
    area = ax.get_area(g, x_range=(1e-5, 2), color=BLUE)
    box = 2**7 * current_theme().frame_height
    assert np.abs(area.points[:, 1]).max() == box  # 1/x reaches 75,000 units at 1e-5; drawn to the box
    rects = ax.get_riemann_rectangles(g, x_range=(1e-5, 1), dx=0.25)
    assert rects[0].get_top()[1] == pytest.approx(box)


def test_what_waits_for_another_child_says_so() -> None:
    ax = Axes()
    g = ax.plot(np.sin)
    with pytest.raises(NotImplementedError, match="DashedLine"):
        ax.get_vertical_line(ax.i2gp(1.0, g))
    assert isinstance(ax.get_vertical_line(ax.i2gp(1.0, g), line_func=Line), Line)
    with pytest.raises(NotImplementedError, match="gradient"):
        ax.get_area(g, x_range=(0, 2))  # Manim's default colours a gradient across one shape
    with pytest.raises(NotImplementedError, match="gradient"):
        ax.plot(np.sin, colorscale=[BLUE, "#FF0000"])
    value = Tracker().read("value")
    with pytest.raises(NotImplementedError, match="expression paths"):
        ax.get_area(g, x_range=(0, value), color=BLUE)
    with pytest.raises(NotImplementedError, match="expression paths"):
        ax.get_riemann_rectangles(ax.plot(lambda x: value * x), x_range=(0, 2))


def test_a_graph_label_with_a_dot_carries_it_at_the_point() -> None:
    ax = Axes()
    g = ax.plot(np.sin)
    with using_measure_provider(BOXES):
        label = ax.get_graph_label(g, "g", x_val=2.0, direction=(0.0, 1.0, 0.0), dot=True)
    assert isinstance(label.dot, Dot) and label.dot in label.submobjects
    np.testing.assert_allclose(label.dot.get_center(), ax.i2gp(2.0, g), atol=1e-12)


def test_a_line_graph_joins_its_points_as_corners() -> None:
    ax = Axes()
    lg = ax.plot_line_graph([0, 1, 2], [1, 0, 1])
    pts = lg["line_graph"].points
    np.testing.assert_allclose(pts[[0, 3, 4, 7]], [ax.c2p(0, 1), ax.c2p(1, 0), ax.c2p(1, 0), ax.c2p(2, 1)])
    assert len(lg["vertex_dots"]) == 3
    assert "vertex_dots" not in ax.plot_line_graph([0, 1], [0, 1], add_vertex_dots=False).submob_dict


def test_an_implicit_curve_is_found_at_build() -> None:
    c = ImplicitFunction(lambda x, y: x * x + y * y - 4, max_quads=300)
    radii = np.linalg.norm(c.points[::4, :2], axis=1)
    np.testing.assert_allclose(radii, 2.0, atol=0.02)


def test_every_kind_builds_a_package(pld_ir_build) -> None:
    ax = Axes(key="axes")
    with using_measure_provider(BOXES):
        s = Scene(fps=30)
        s.add(ax, ax.plot(np.tan, key="traced"),
              ax.plot(lambda x: math.tan(x), discontinuities=[-math.pi / 2, math.pi / 2], key="pieces"),
              ax.plot(np.sin, samples=64, key="sampled"),
              ax.plot_polar_graph(lambda th: 2 + 0 * th, key="polar"),
              ax.get_area(ax.plot(np.sin), x_range=(0, 2), color=BLUE),
              ax.get_riemann_rectangles(ax.plot(np.sin), x_range=(0, 2)),
              ImplicitFunction(lambda x, y: x * y - 1, max_quads=200))
        p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
