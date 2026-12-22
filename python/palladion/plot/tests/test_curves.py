"""Function graphs beyond Manim's numbers (C3 V7, M2): a traced function is the engine's
curve and an untraceable one a sampled curve split at its discontinuities; reads are
Manim's points and refuse where there are none; a point on a graph follows a tracker;
constant regions are clipped to the clip's box as polygons; what waits for another child says so;
every kind builds a package. Manim's numbers are the goldens (`test_curves_golden.py`)."""

from __future__ import annotations

import math
import struct

import numpy as np
import pytest

from palladion import ValueTracker, expr as X
from palladion.core import ExprPath
from palladion.core import ParametricCurve as CoreCurve
from palladion.core import SampledCurve, Tracker
from palladion.geometry import DashedLine, Dot, Line
from palladion.ir import schema_fb as fb
from palladion.mobject import Mobject, RecordedBoxes, Vector, using_measure_provider
from palladion.plot import Axes, FunctionGraph, ImplicitFunction, ParametricCurve, ParametricFunction
from palladion.tex.structure import Item, RecordedStructure, Structure, SyntaxNode
from palladion.theme.colors import BLUE, GREEN
from palladion.theme.constants import DEFAULT_DASH_LENGTH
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
    assert isinstance(p, Vector) and any(leaf is value for leaf in X.leaves(p[1]))
    for v in (0.5, 2.0):
        np.testing.assert_allclose(at(p, v), ax.i2gp(v, g), atol=1e-12)


def _build_live_curve(pld_ir_build, tracker, curve):
    s = Scene(fps=30)
    s.add(tracker, curve)
    s.play(tracker.animate(run_time=.2).set_value(2.))
    result = pld_ir_build(s)
    assert result.returncode == 0, result.stderr
    assert len({overlay for _, _, _, overlay in pld_ir_build.keys()}) > 1


@pytest.mark.parametrize("cosine", [X.cos, np.cos])
def test_live_curve_with_explicit_samples_needs_the_samples_removed(cosine, pld_ir_build) -> None:
    stretch = ValueTracker(1.)

    def ellipse(a):
        return stretch.value * cosine(a), X.sin(a), 0.

    with pytest.raises(TypeError, match=r"omit samples="):
        ParametricFunction(ellipse, t_range=(0., math.tau), samples=88)
    _build_live_curve(pld_ir_build, stretch, ParametricFunction(ellipse, t_range=(0., math.tau)))


def test_implicit_sampling_calls_for_a_traceable_function(pld_ir_build) -> None:
    stretch = ValueTracker(1.)
    with pytest.raises(TypeError, match=r"numpy[.]cos") as error:
        FunctionGraph(lambda x: stretch.value * math.cos(x))
    assert "omit samples=" not in str(error.value)
    _build_live_curve(pld_ir_build, stretch, FunctionGraph(lambda x: stretch.value * np.cos(x)))


def test_a_graph_of_a_tracker_is_traced_and_its_points_are_not_numbers() -> None:
    ax = Axes()
    k = Tracker().read("value")
    g = ax.plot(lambda x: k * np.sin(x))
    assert isinstance(g.node, CoreCurve) and any(leaf is k for c in g.node.components for leaf in X.leaves(c))
    with pytest.raises(TypeError, match=r"axes\.i2gp\(x, graph\)"):
        g.get_center()
    for v in (0.5, 2.0):
        np.testing.assert_allclose(at(ax.i2gp(1.0, g), v), ax.c2p(1.0, v * math.sin(1.0)), atol=1e-12)


def _frame_clip(points) -> np.ndarray:
    """A polygon clipped to the frame, as the region a viewer sees."""
    theme = current_theme()
    pts = [np.array(p, dtype=float) for p in points]
    for axis, edge in ((0, -theme.frame_width / 2), (0, theme.frame_width / 2), (1, -theme.frame_height / 2),
                       (1, theme.frame_height / 2)):
        inside = (lambda q: q[axis] >= edge) if edge < 0 else (lambda q: q[axis] <= edge)
        out = []
        for k, cur in enumerate(pts):
            prev = pts[k - 1]
            if inside(cur) != inside(prev):
                out.append(prev + (edge - prev[axis]) / (cur[axis] - prev[axis]) * (cur - prev))
            if inside(cur):
                out.append(cur)
        pts = out
    return np.array(pts)


def test_a_region_beyond_the_clip_box_is_clipped_as_a_polygon() -> None:
    # Unit axes: y = 1e6 (0.4 - x) over (0, 1) crosses the axis at 0.4. Clipped as a
    # polygon the region's edge keeps its slope, so it still crosses there; clamping its
    # vertices would move the crossing to 0.5, inside the frame.
    ax = Axes(x_range=(-1, 1, 1), y_range=(-1, 1, 1), x_length=2, y_length=2)
    g = ax.plot(lambda x: 1e6 * (0.4 - x), x_range=(0, 1))
    area = ax.get_area(g, x_range=(0, 1), color=BLUE)
    box = 2**7 * current_theme().frame_height
    pts = area.get_anchors()
    assert np.abs(pts[:, 1]).max() == pytest.approx(box)
    crossings = [a[0] + (b[0] - a[0]) * a[1] / (a[1] - b[1]) for a, b in zip(pts, np.roll(pts, -1, 0))
                 if a[1] * b[1] <= 0 and a[1] != b[1]]
    graph_crossings = [c for c in crossings if 0 < c < 1]  # not the region's sides at x = 0 and 1
    assert graph_crossings and all(c == pytest.approx(0.4, abs=1e-9) for c in graph_crossings)
    # A rectangle is clipped whole: a bounding graph at -1e6 does not reach -1e6.
    low = ax.plot(lambda x: -1e6 + 0 * x, x_range=(0, 1))
    rects = ax.get_riemann_rectangles(ax.plot(lambda x: 0.5 + 0 * x, x_range=(0, 1)), x_range=(0, 1), dx=0.5,
                                      bounded_graph=low)
    assert rects[0].get_bottom()[1] == pytest.approx(-box)
    assert rects[0].get_top()[1] == pytest.approx(ax.c2p(0, 0.5)[1])


def test_an_area_under_a_pole_is_the_unclipped_region_in_the_frame() -> None:
    # 1/x on [1e-5, 2] reaches 75,000 units; clipped to the box (1,024), the part in the
    # frame is the unclipped region's part in the frame.
    ax = Axes()
    g = ax.plot(lambda x: 1 / x, x_range=(1e-5, 7))
    area = ax.get_area(g, x_range=(1e-5, 2), color=BLUE)
    box = 2**7 * current_theme().frame_height
    assert np.abs(area.get_anchors()[:, 1]).max() == pytest.approx(box)
    unclipped = ([ax.c2p(1e-5), g.function(1e-5)] + [p for p in g.points if 1e-5 <= ax.p2c(p)[0] <= 2]
                 + [g.function(2), ax.c2p(2)])
    seen, want = _frame_clip(area.get_anchors()), _frame_clip(unclipped)

    def shoelace(q):
        return 0.5 * abs(np.dot(q[:, 0], np.roll(q[:, 1], -1)) - np.dot(q[:, 1], np.roll(q[:, 0], -1)))

    assert shoelace(seen) == pytest.approx(shoelace(want), rel=1e-12)
    np.testing.assert_allclose([seen.min(0), seen.max(0)], [want.min(0), want.max(0)], atol=1e-12)


def test_an_area_given_colours_is_the_middle_of_their_gradient() -> None:
    ax = Axes()
    g = ax.plot(np.sin)
    # interpolate_color(BLUE, GREEN, 0.5) on the pinned Manim.
    manim = [0.4294117647058823, 0.7627450980392156, 0.6352941176470588]
    for area in (ax.get_area(g, x_range=(0, 2)), ax.get_area(g, x_range=(0, 2), color=[BLUE, GREEN])):
        np.testing.assert_allclose(np.asarray(area.get_fill_color(), dtype=float)[:3], manim, atol=1e-12)
    np.testing.assert_allclose(np.asarray(ax.get_area(g, x_range=(0, 2), color=BLUE).get_fill_color(),
                                          dtype=float)[:3], np.asarray(BLUE, dtype=float)[:3])


def test_what_waits_for_another_child_says_so() -> None:
    ax = Axes()
    g = ax.plot(np.sin)
    # Manim's default line: a DashedLine given only the color and stroke width, so its
    # dashes are DashedLine's defaults.
    line = ax.get_vertical_line(ax.i2gp(1.0, g))
    assert isinstance(line, DashedLine)
    assert line.dash_length == DEFAULT_DASH_LENGTH and line.dashed_ratio == 0.5
    assert line.get_stroke_width() == 2
    np.testing.assert_allclose(line.get_end(), ax.i2gp(1.0, g), atol=1e-12)
    assert isinstance(ax.get_vertical_line(ax.i2gp(1.0, g), line_func=Line), Line)
    with pytest.raises(NotImplementedError, match="gradient"):
        ax.plot(np.sin, colorscale=[BLUE, "#FF0000"])
    # A region whose bound or function varies is an expression path the engine evaluates
    # (test_regions.py), built without a read of the graph's points.
    value = Tracker().read("value")
    varying = ax.plot(lambda x: value * x)
    for make in (lambda: ax.get_area(g, x_range=(0, value), color=BLUE),
                 lambda: ax.get_area(varying, x_range=(0, 2), color=BLUE),
                 lambda: ax.get_area(g, x_range=(0, 2), color=BLUE, bounded_graph=varying),
                 lambda: ax.get_riemann_rectangles(varying, x_range=(0, 2))[0],
                 lambda: ax.get_riemann_rectangles(g, x_range=(0, 2), bounded_graph=varying)[0]):
        assert isinstance(make().node, ExprPath)


def test_a_graph_label_with_a_dot_carries_it_at_the_point() -> None:
    ax = Axes()
    g = ax.plot(np.sin)
    # V6's MathTex reads its structure when its submobjects are read: one glyph, recorded.
    g_structure = Structure((Item(source=(0, 1), node=1, ink=(-0.3, -0.35, 0.3, 0.35)),),
                            (SyntaxNode(None, 0, 1, "ScopeRoot"), SyntaxNode(0, 0, 1, "Char")))
    with using_measure_provider(RecordedStructure({"g": g_structure})):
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


def test_a_plot_states_manims_stroke_on_its_core_curve(pld_ir_build) -> None:
    """A plot's core curve (traced, a range that varies, sampled) states the stroke every
    path the vocabulary builds states: miter joins limited at 10, butt caps (Manim's,
    Cairo's defaults), which reach the snapshot: |x| sampled at 3 points has a corner."""
    ax = Axes()
    value = Tracker().read("value")
    for graph in (ax.plot(np.sin), ax.plot(np.sin, x_range=(0, value)), ax.plot(lambda x: 5.67 * abs(x), samples=3)):
        node = graph.node
        assert (node.join, node.cap, node.miter_limit) == (fb.LineJoin.Miter, fb.LineCap.Butt, 10.0)
    s = Scene()
    s.add(ax.plot(lambda x: 5.67 * abs(x), samples=3))
    p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
    found = []

    def walk(x):
        if isinstance(x, dict):
            if "miter_limit" in x:
                found.append(x)
            for v in x.values():
                walk(v)
        elif isinstance(x, list):
            for v in x:
                walk(v)

    walk(pld_ir_build.snapshot_json(0))
    assert found
    for stroke in found:
        limit = stroke["miter_limit"]
        limit = struct.unpack(">f", bytes.fromhex(limit.removeprefix("f32:")))[0] if isinstance(limit, str) else limit
        assert limit == 10.0 and stroke["join"] in (fb.LineJoin.Miter, "Miter")
        assert stroke.get("cap", "Butt") in (fb.LineCap.Butt, "Butt")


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


class _At(X._Eval):
    """A traced expression's value at curve parameter `t`, every varying leaf at `v`."""

    def __init__(self, t: float, v: float) -> None:
        super().__init__()
        self.t, self.v = t, v

    def value(self, e, frame):
        from palladion.ir.schema_fb import ExprOp as Op

        if e.op == Op.Param:
            return np.float64(self.t)
        if e.op in (Op.Read, Op.RuntimeInput, Op.Time):
            return np.float64(self.v)
        return super().value(e, frame)


def _traced(curve, t: float, v: float) -> np.ndarray:
    return np.array([float(_At(t, v).value(X.lift(c), None)) for c in curve.node.components[:2]])


def test_a_range_end_that_varies_reveals_the_plot() -> None:
    ax = Axes()
    end = Tracker().read("value")
    g = ax.plot(np.sin, x_range=(0, end))
    assert isinstance(g.node, CoreCurve) and g.node.t_range == (0.0, 1.0)
    for v in (1.0, 3.0):  # the curve's end follows the value
        np.testing.assert_allclose(_traced(g, 1.0, v), ax.c2p(v, math.sin(v))[:2], atol=1e-12)
    # At half the range the drawn curve is the first half of the range, uniform in it.
    for u in (0.25, 0.5, 1.0):
        np.testing.assert_allclose(_traced(g, u, 2.0), ax.c2p(4.0 * u / 2, math.sin(2.0 * u))[:2], atol=1e-12)
    p = ParametricFunction(lambda t: np.array([t, t * t, 0.0]), t_range=(0, end))
    np.testing.assert_allclose(_traced(p, 0.5, 2.0), (1.0, 1.0), atol=1e-12)
    with pytest.raises(TypeError, match=r"axes\.i2gp"):
        g.get_start()
    with pytest.raises(NotImplementedError, match="range whose end varies"):
        ax.plot(np.sin, x_range=(0, end), samples=16)


def test_reads_are_the_construction_not_the_axes_as_they_are_now() -> None:
    ax, twin = Axes(), Axes()
    g, h = ax.plot(np.sin), twin.plot(np.sin)
    ax.shift((1.0, 2.0, 0.0))  # the axes alone move, before the plot is first read; its node does not
    np.testing.assert_allclose(g.get_start(), h.get_start())


def test_points_go_through_the_owners() -> None:
    from palladion.mobject import InWorld

    g = FunctionGraph(np.sin, x_range=(0, 1))
    InWorld(g).shift((3.0, 0.0, 0.0))
    np.testing.assert_allclose(g.points[0], g.get_start())
    np.testing.assert_allclose(g.get_start(), (3.0, 0.0, 0.0), atol=1e-12)
    k = Tracker().read("value")
    h = FunctionGraph(np.sin, x_range=(0, 1))
    h.shift((k, 0.0, 0.0))
    assert ev_x(h.points[0], 2.0) == pytest.approx(2.0)


def ev_x(p, v: float) -> float:
    return float(_At(0.0, v).value(X.lift(p[0]), None))


def test_placement_counts_both_anchors_of_every_cubic() -> None:
    # Two runs: the first ends at its top (0.9 x 0.99, at t = 1 - dt), an end anchor that a
    # list of each cubic's start misses.
    f = ParametricFunction(lambda t: np.array([t, 0.9 * t if t < 1 else 0.3, 0.0]), t_range=(0, 2, 0.5),
                           discontinuities=[1.0], dt=0.01, use_smoothing=False)
    assert f.get_top()[1] == pytest.approx(0.9 * 0.99)


def test_a_vectorized_function_is_sampled_once_with_the_parameters() -> None:
    calls = []

    def f(t):
        calls.append(np.shape(t))
        return np.array([t, np.where(t > 0.5, 1.0, 0.0) * t, np.zeros_like(t)])

    p = ParametricFunction(f, t_range=(0, 1), use_vectorized=True, samples=16)
    assert isinstance(p.node, SampledCurve) and (16,) in calls
    ax = Axes()
    a = ax.plot_antiderivative_graph(ax.plot(lambda x: x), use_vectorized=True)
    assert a.get_end()[1] == pytest.approx(ax.c2p(0, 0.5 * ax.x_range[1] ** 2)[1], rel=1e-6)


def test_derived_graphs_of_a_tracker_follow_it() -> None:
    ax = Axes()
    k = Tracker().read("value")
    g = ax.plot(lambda x: k * x * x)
    d = ax.plot_derivative_graph(g)
    a = ax.plot_antiderivative_graph(g, y_intercept=1.0)
    s = ax.plot_derivative_graph(ax.plot(lambda x: k * np.sin(x)))
    for v in (0.5, 2.0):
        for x in (-1.0, 2.0):
            # The derivative is a trace, not a fixed-width secant.
            np.testing.assert_allclose(_traced(d, x, v), ax.c2p(x, 2 * v * x)[:2], atol=1e-9)
            np.testing.assert_allclose(_traced(s, x, v), ax.c2p(x, v * math.cos(x))[:2], atol=1e-11, rtol=0)
            np.testing.assert_allclose(_traced(a, x, v), ax.c2p(x, v * x**3 / 3 + 1.0)[:2], rtol=1e-3)


def test_derived_graphs_of_a_tracker_are_resolved_by_the_engine(pld_ir_build) -> None:
    # A package that builds must draw: the engine certifies both traced forms at two
    # values of the tracker (a 1e-8 quotient it cannot: PLOT_UNRESOLVED).
    for v in (0.5, 2.0):
        t = Tracker(key="k")
        t.value = (v, 0.0)
        k = t.read("value")
        ax = Axes(key="axes")
        g = ax.plot(lambda x: k * x * x)
        with using_measure_provider(BOXES):
            s = Scene(fps=30)
            s.add(Mobject(t), ax.plot_derivative_graph(g, key="d"), ax.plot_antiderivative_graph(g, key="a"),
                  ax.plot_derivative_graph(ax.plot(lambda x: k * np.sin(x)), key="s"))
            p = pld_ir_build(s)
        assert p.returncode == 0, p.stderr
        q = pld_ir_build.snapshot(0)
        assert q.returncode == 0, q.stderr


def test_a_descending_range_is_drawn_and_read_in_its_direction() -> None:
    f = ParametricFunction(lambda t: (t, math.floor(t), 0.0), t_range=(2, 0, -0.25), discontinuities=[1.0],
                           samples=8)
    assert isinstance(f.node, SampledCurve)
    rows = np.asarray(f.node.values).reshape(-1, 2)
    assert tuple(rows[0]) == (2.0, 2.0) and tuple(rows[-1]) == (0.0, 0.0)
    np.testing.assert_allclose(f.get_start(), (2.0, 2.0, 0.0))
    np.testing.assert_allclose(f.get_end(), (0.0, 0.0, 0.0))


def test_a_sampled_curve_with_a_z_is_refused() -> None:
    with pytest.raises(NotImplementedError, match="Curve3D"):
        ParametricFunction(lambda t: (t, t * t, 3), samples=2)


def test_placement_sampling_never_blocks_drawing() -> None:
    # Manim's placement grid is computed at construction, its failure kept for the first
    # read that needs it: a range too long for its step, a function that fails between
    # the drawn samples.
    long = ParametricFunction(lambda t: (t, 0.0 * t), t_range=(0, 1e20), samples=2)
    assert isinstance(long.node, CoreCurve) or isinstance(long.node, SampledCurve)
    with pytest.raises(ValueError, match="placement points"):
        long.get_start()
    f = FunctionGraph(lambda x: 1 / float(x), x_range=(-1, 1, 0.5), samples=2)  # the grid meets 0
    assert isinstance(f.node, SampledCurve)
    with pytest.raises(ZeroDivisionError):
        f.get_center()


def test_a_missing_z_is_zero_and_a_set_z_is_refused_on_every_path() -> None:
    flat = ParametricFunction(lambda t: (t, t * t))
    np.testing.assert_allclose(flat.get_end(), (1.0, 1.0, 0.0))
    vec = ParametricFunction(lambda t: np.array([t, t * t]), use_vectorized=True, samples=8)
    np.testing.assert_allclose(vec.get_end(), (1.0, 1.0, 0.0))
    for make in (lambda: ParametricFunction(lambda t: (t, t * t, 3.0)),
                 lambda: ParametricFunction(lambda t: (t, t * t, 3.0), samples=4),
                 lambda: ParametricFunction(lambda t: (t, math.floor(t), 3.0)),
                 lambda: ParametricFunction(lambda t: (t, t * t, 3.0), use_vectorized=True, samples=4)):
        with pytest.raises(NotImplementedError, match="Curve3D"):
            make()


def test_an_area_the_box_empties_is_an_empty_styled_path() -> None:
    ax = Axes(x_range=(0, 1, 1), y_range=(0, 1, 1), x_length=1, y_length=1)
    ax.shift((5000.0, 0.0, 0.0))
    area = ax.get_area(ax.plot(lambda x: x), x_range=(0, 1), color=BLUE)
    assert area.get_num_points() == 0
    np.testing.assert_allclose(np.asarray(area.get_fill_color(), dtype=float)[:3], np.asarray(BLUE, dtype=float)[:3])


def test_one_rgb_triple_is_one_colour() -> None:
    ax = Axes()
    area = ax.get_area(ax.plot(np.sin), x_range=(0, 2), color=(1.0, 0.0, 0.0))
    np.testing.assert_allclose(np.asarray(area.get_fill_color(), dtype=float)[:3], (1.0, 0.0, 0.0))


def test_a_derived_graph_is_traced_when_any_input_varies() -> None:
    ax = Axes()
    end = Tracker().read("value")
    g = ax.plot(lambda x: x * x)
    d = ax.plot_derivative_graph(g, x_range=(0, end))
    np.testing.assert_allclose(_traced(d, 1.0, 2.0), ax.c2p(2.0, 4.0)[:2], atol=1e-9)  # at its end, x = 2
    a = ax.plot_antiderivative_graph(g, y_intercept=end)
    np.testing.assert_allclose(_traced(a, 1.5, 0.5), ax.c2p(1.5, 1.5**3 / 3 + 0.5)[:2], rtol=1e-3)


def test_a_constant_expression_is_a_constant() -> None:
    one = X.lift(1.0)
    f = ParametricFunction(lambda t: (t, t * t), t_range=(0, one))
    np.testing.assert_allclose(f.get_end(), (1.0, 1.0, 0.0))
    s = ParametricFunction(lambda t: (t, math.floor(t)), t_range=(0, one), samples=4)
    assert isinstance(s.node, SampledCurve)
    zero = X.lift(1.0) - X.lift(1.0)  # a constant z on the sampled paths, as on the traced one
    for c in (ParametricFunction(lambda t: (t, t * t, zero), samples=4),
              ParametricFunction(lambda t: (t, t * t, zero), use_vectorized=True, samples=4)):
        assert isinstance(c.node, SampledCurve)
        np.testing.assert_allclose(np.asarray(c.node.values).reshape(-1, 2)[-1], (1.0, 1.0))


def test_riemann_rectangles_over_a_graph_whose_range_varies_need_a_fixed_range() -> None:
    ax = Axes()
    end = Tracker().read("value")
    g = ax.plot(np.sin, x_range=(0, end))
    for make in (lambda: ax.get_riemann_rectangles(g, bounded_graph=ax.plot(np.cos)),
                 lambda: ax.get_riemann_rectangles(ax.plot(np.cos), bounded_graph=g)):
        with pytest.raises(TypeError, match="fixed range"):  # the count of rectangles would move with it
            make()


def test_constant_is_decided_by_binding_time_not_by_shape() -> None:
    zero, one = X.lift(1.0) - X.lift(1.0), X.lift(1.0)
    f = ParametricFunction(lambda t: (t, t * t, zero), t_range=(zero, 1))
    assert not f._varies() and f.node.t_range == (0.0, 1.0)
    np.testing.assert_allclose(f.get_end(), (1.0, 1.0, 0.0))
    ax = Axes()
    g = ax.plot(lambda x: np.sin(20 * x))
    # A constant end gives the same analytic slope as a moving one.
    d = ax.plot_derivative_graph(g, x_range=(0, one))
    assert ax.p2c(d.get_start())[1] == pytest.approx(20.0, rel=1e-6)
    a = ax.plot_antiderivative_graph(ax.plot(lambda x: x), y_intercept=zero + 2.0, x_range=(0, 1))
    assert ax.p2c(a.get_end())[1] == pytest.approx(2.5, rel=1e-3)
    area = ax.get_area(g, x_range=(zero, one))
    assert area.get_num_points() > 0
    assert len(ax.get_riemann_rectangles(g, x_range=(zero, one), dx=one / 4)) == 4


def test_whether_a_graph_varies_comes_from_what_it_reads() -> None:
    ax = Axes()
    k = Tracker().read("value")
    g = ax.plot(lambda x: k * x * x, x_range=(0, 1, 1e-7))  # a placement grid past its limit
    assert g._varies()
    d = ax.plot_derivative_graph(g)
    np.testing.assert_allclose(_traced(d, 0.5, 2.0), ax.c2p(0.5, 2.0)[:2], atol=1e-9)
    assert isinstance(ax.get_area(g, x_range=(0, 1)).node, ExprPath)  # from the graph's reads alone


def test_a_callbacks_own_not_implemented_falls_back_to_sampling() -> None:
    from palladion.expr import Expr

    def f(t):
        if isinstance(t, Expr):
            raise NotImplementedError("numbers only")
        return (t, t * t)

    p = ParametricFunction(f, samples=4)
    q = ParametricFunction(f)
    assert isinstance(p.node, SampledCurve) and isinstance(q.node, SampledCurve)
    np.testing.assert_allclose(q.get_end(), (1.0, 1.0, 0.0))


def test_a_vectorized_function_graph_is_sampled() -> None:
    g = FunctionGraph(lambda x: x * x, x_range=(0, 2), use_vectorized=True, samples=2)
    assert isinstance(g.node, SampledCurve)
    np.testing.assert_allclose(np.asarray(g.node.values).reshape(-1, 2)[-1], (2.0, 4.0))
    np.testing.assert_allclose(g.get_end(), (2.0, 4.0, 0.0))


def test_riemann_rectangles_need_a_fixed_step() -> None:
    ax = Axes()
    k = Tracker().read("value")
    with pytest.raises(TypeError, match="fixed step"):
        ax.get_riemann_rectangles(ax.plot(np.sin), x_range=(0, 1), dx=k)


def test_a_placement_failure_is_raised_afresh_at_each_read() -> None:
    long = ParametricFunction(lambda t: (t, 0.0 * t), t_range=(0, 1e20), samples=2)
    assert not isinstance(long._manim_points, BaseException)  # no frames kept alive with the plot
    raised = []
    for _ in range(2):
        with pytest.raises(ValueError, match="placement points") as e:
            long.get_start()
        raised.append(e.value)
    assert raised[0] is not raised[1]
    assert any("at construction" in n and "_generate_points" in n for n in raised[1].__notes__)


def test_a_fast_derivative_plot_agrees_with_its_math_even_when_the_coefficient_moves():
    # The old 0.01 central difference drew 19.867 instead of 20 at zero;
    # the discrepancy grows rapidly with the frequency.
    ax = Axes(x_range=(-1, 1), y_range=(-30, 30))
    k = Tracker().read("value")
    freq = 20.
    original = ax.plot(lambda x: k * np.sin(freq * x))
    freq = 5.  # the plotted function was defined before this change
    graph = ax.plot_derivative_graph(original)
    for x in (0., .125, -.25):
        for a in (.5, 1.):
            expected = ax.c2p(x, a * 20 * math.cos(20 * x))[:2]
            np.testing.assert_allclose(_traced(graph, x, a), expected, atol=1e-11, rtol=0)


def test_derivative_of_a_function_graph_with_a_live_coefficient():
    # The derivative graph lives on its own axes, not necessarily the ones
    # that drew the original. Its slope is measured in data coordinates.
    ax = Axes(x_range=(-1, 1), y_range=(-5, 5), x_length=4., y_length=2.)
    gain = Tracker().read("value")
    g = FunctionGraph(lambda t: gain * np.cos(3*t), x_range=(-1, 1))
    d = ax.plot_derivative_graph(g)
    for k in (1., .125):
        np.testing.assert_allclose(_traced(d, .25, k), ax.c2p(.25, -3 * k * math.sin(.75))[:2], atol=1e-11)


@pytest.mark.parametrize("missing", [math.nan, math.inf])
def test_derivative_draws_only_the_finite_runs_of_the_stored_trace(pld_ir_build, missing):
    from .test_reveal import _draw_points

    ax = Axes(x_range=(-1, 1), y_range=(-2, 2), x_length=2, y_length=4)
    gap = .5
    with np.errstate(invalid="ignore"):  # the placement grid maps infinite y through the axes
        g = ax.plot(lambda x: X.where(abs(x) < gap, missing, x))
    gap = 0.  # retracing for the domain would now erase the break
    s = Scene()
    s.add(ax.plot_derivative_graph(g))
    built = pld_ir_build(s)
    assert built.returncode == 0, built.stderr
    snap = pld_ir_build.snapshot_json()
    points = _draw_points(snap)
    assert points[:, 1] == pytest.approx(np.ones(len(points)))
    verbs = snap["overlay"]["steps"][0]["draws"][0]["geometry"]["value"]["verbs"]
    left, right = np.split(points[:, 0], np.flatnonzero(np.array(verbs) == fb.PathVerb.MoveTo)[1:])
    assert [left.min(), left.max(), right.min(), right.max()] == pytest.approx([-1., -.5, .5, 1.], abs=1e-5)


def test_log_derivative_does_not_extend_to_negative_inputs(pld_ir_build):
    from .test_reveal import _draw_points

    ax = Axes(x_range=(-1, 1), y_range=(-2, 2), x_length=2, y_length=4)
    s = Scene()
    s.add(ax.plot_derivative_graph(ax.plot(X.log)))
    built = pld_ir_build(s)
    assert built.returncode == 0, built.stderr
    points = _draw_points(pld_ir_build.snapshot_json())
    assert np.all(points[:, 0] > 0)
    assert points[-1] == pytest.approx((1., 1.))


def test_tangent_and_second_derivative_cross_a_stationary_point(pld_ir_build):
    from .test_reveal import _stroked_paths

    ax = Axes(x_range=(-1, 1), y_range=(-3, 3), x_length=2, y_length=6)
    first = ax.plot_derivative_graph(ax.plot(lambda x: 2 * X.cos(x)))
    second = ax.plot_derivative_graph(first)
    mid = first.at_fraction(.5)
    s = Scene()
    s.add(first, second, Line(mid.point, mid.point + mid.tangent))
    built = pld_ir_build(s)
    assert built.returncode == 0, built.stderr
    _, path, ray = _stroked_paths(pld_ir_build.snapshot_json())
    assert ray[-1] - ray[0] == pytest.approx(np.array([1., -2.]) / math.sqrt(5), abs=1e-6)
    assert second.underlying_function(0.) == pytest.approx(-2.)
    assert path[np.argmin(abs(path[:, 0]))] == pytest.approx((0., -2.), abs=1e-4)
