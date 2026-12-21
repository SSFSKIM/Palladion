"""Regions that follow a value (C3 V7, the M2 follow-up): an area or Riemann rectangles
whose bounds or graph read a tracker are closed expression paths the engine evaluates
(`regions.py`). In Python: the polygon, its count and its colour by sign, against Manim's
numbers where they meet; placement at the base values; point reads refused. Through
`pld-ir`: every realized vertex and colour equals Python's value of the same expression
at float32, at three settings of the trackers; a plain `next_to` places once and a live
one follows; a trim draws the outline's first part."""

from __future__ import annotations

import math
import struct

import numpy as np
import pytest

from palladion import expr as X
from palladion.core import ExprPath, Tracker
from palladion.geometry import Dot
from palladion.ir.schema_fb import PathVerb as V
from palladion.mobject import Mobject, VGroup
from palladion.plot import Axes
from palladion.plot.regions import MovingRegion, at_base
from palladion.theme.colors import BLUE, GREEN
from palladion.timeline import Scene

RIGHT = np.array([1.0, 0.0, 0.0])
SETTINGS = ((-1.0, 2.0, 1.5), (0.5, 3.0, -2.0), (-3.0, -0.25, 0.75))  # (a, b, k)


def _trackers(a: float, b: float, k: float) -> list[Tracker]:
    out = []
    for name, v in (("a", a), ("b", b), ("k", k)):
        t = Tracker(key=name)
        t.value = (v, 0.0)
        out.append(t)
    return out


def _regions(a: float, b: float, k: float):
    """The trackers, the axes, a moving graph `k sin x`, and the three regions on it."""
    ts = _trackers(a, b, k)
    ra, rb, rk = (t.read("value") for t in ts)
    ax = Axes(key="axes")
    g = ax.plot(lambda x: rk * np.sin(x), key="g")
    bounded = ax.plot(lambda x: 0.5 * np.cos(x) - 0.2 * rk, key="h")
    area = ax.get_area(g, x_range=(ra, rb), key="area")
    between = ax.get_area(g, x_range=(ra, rb), bounded_graph=bounded, key="between")
    rects = ax.get_riemann_rectangles(g, x_range=(-2, 2), dx=0.5)
    return ts, ax, g, area, between, rects


def _f32(v: float) -> float:
    return struct.unpack("f", struct.pack("f", v))[0]


def _hex(h: str) -> float:
    return struct.unpack(">f", bytes.fromhex(h.split(":")[1]))[0]


# -- in Python --------------------------------------------------------------------------
def test_a_moving_area_is_one_closed_polygon_along_the_graph() -> None:
    a, b, k = SETTINGS[0]
    ts, ax, g, area, between, _ = _regions(a, b, k)
    for region in (area, between):
        assert isinstance(region, MovingRegion) and isinstance(region.node, ExprPath)
        verbs = list(region.node.verbs)
        assert verbs[0] == V.MoveTo and verbs[-1] == V.Close and set(verbs[1:-1]) == {V.LineTo}
    # The bounds move, so the count is the graph's range over its sample step (Manim's density).
    n = math.ceil((g.t_max - g.t_min) / g.t_step)
    pts = area._base_vertices()
    assert len(pts) == n + 3  # the axis below a, the edge's n + 1 vertices, the axis below b
    xs = [a + (i / n) * (b - a) for i in range(n + 1)]
    xs[-1] = b
    edge = np.array([ax.c2p(x, k * math.sin(x)) for x in xs])
    np.testing.assert_allclose(pts[1:-1], edge, atol=1e-12)
    np.testing.assert_allclose(pts[[0, -1]], [ax.c2p(a), ax.c2p(b)], atol=1e-12)
    # Between two graphs: the edge, then the other graph back at the same fractions, over
    # the bounds within the other graph's range (Manim's interval).
    lower = np.array([ax.c2p(x, 0.5 * math.cos(x) - 0.2 * k) for x in reversed(xs)])
    np.testing.assert_allclose(between._base_vertices(), np.vstack([edge, lower]), atol=1e-12)


def test_the_count_is_fixed_at_build_from_the_widest_interval() -> None:
    k = Tracker().read("value")
    ax = Axes()
    g = ax.plot(lambda x: k * np.sin(x))
    # Bounds that are numbers: Manim's count over them.
    assert len(ax.get_area(g, x_range=(0, 2))._vertices) == math.ceil(2 / g.t_step) + 3
    # Past 4096 the count is 4096 (the module docstring names the coarser edge).
    fine = ax.plot(lambda x: k * x * x, x_range=(0, 1, 1e-7))
    assert len(ax.get_area(fine, x_range=(0, 1))._vertices) == 4096 + 3


def test_moving_riemann_rectangles_are_manims_at_the_base_values() -> None:
    for k in (1.5, -2.0):
        t = Tracker()
        t.value = (k, 0.0)
        ax = Axes()
        moving = ax.get_riemann_rectangles(ax.plot(lambda x: t.read("value") * np.sin(x)), x_range=(-2, 2), dx=0.5,
                                           blend=True)
        manim = ax.get_riemann_rectangles(ax.plot(lambda x: k * np.sin(x)), x_range=(-2, 2), dx=0.5, blend=True)
        assert len(moving) == len(manim) == 8
        for m, c in zip(moving, manim, strict=True):
            assert isinstance(m, MovingRegion) and len(m.node.verbs) == 5
            # Rectangle's corners in its order (UR, UL, DL, DR), the box of Manim's corners.
            np.testing.assert_allclose(m._base_vertices(), c.get_vertices(), atol=1e-12)
            for paint in ("fill_color", "stroke_color"):  # inverted below the axis, blended into the stroke
                np.testing.assert_allclose(np.asarray(m._get_paint(paint), dtype=float)[:3],
                                           np.asarray(c._get_paint(paint), dtype=float)[:3], atol=1e-12)
            assert m.get_fill_opacity() == c.get_fill_opacity() and m.get_stroke_width() == c.get_stroke_width()


def test_a_range_that_varies_has_no_fixed_count_of_rectangles() -> None:
    ax = Axes()
    end = Tracker().read("value")
    g = ax.plot(np.sin, x_range=(0, end))
    for make in (lambda: ax.get_riemann_rectangles(g, bounded_graph=ax.plot(np.cos)),
                 lambda: ax.get_riemann_rectangles(ax.plot(np.cos), bounded_graph=g),
                 lambda: ax.get_riemann_rectangles(ax.plot(np.cos), x_range=(0, end))):
        with pytest.raises(TypeError, match="fixed range"):
            make()


def test_placement_reads_the_box_at_the_base_values() -> None:
    a, b, k = SETTINGS[1]
    _, ax, _, area, _, rects = _regions(a, b, k)
    pts = area._base_vertices()
    lo, hi = pts.min(axis=0), pts.max(axis=0)
    np.testing.assert_allclose(area.get_center(), (lo + hi) / 2, atol=1e-12)
    np.testing.assert_allclose((area.width, area.height), (hi - lo)[:2], atol=1e-12)
    dot = Dot().next_to(area, RIGHT)
    np.testing.assert_allclose(dot.get_left()[0], hi[0] + 0.25, atol=1e-12)  # MED_SMALL_BUFF
    np.testing.assert_allclose(dot.get_center()[1], (lo[1] + hi[1]) / 2, atol=1e-12)
    group = VGroup(*rects).shift(RIGHT)  # through its owners, as points are
    np.testing.assert_allclose(group.get_right()[0], ax.c2p(2.0005, 0)[0] + 1.0, atol=1e-12)
    # The points themselves are the engine's: refused, naming the live box.
    for read in (lambda: area.points, lambda: area.get_all_points(), lambda: area.point_from_proportion(0.5)):
        with pytest.raises(TypeError, match=r"\.live"):
            read()
    assert all(c.op is not None for c in area.live.get_right())  # expressions of the engine's box


def test_a_colour_by_sign_reads_as_its_value_at_the_base_values() -> None:
    t = Tracker()
    t.value = (1.0, 0.0)
    ax = Axes()
    rects = ax.get_riemann_rectangles(ax.plot(lambda x: t.read("value") * x), x_range=(-1, 1), dx=1, color=BLUE)
    assert any(not isinstance(c, float) for c in rects[0].node.base("fill_color"))
    inverted = tuple(1 - c for c in np.asarray(BLUE, dtype=float)[:3])
    np.testing.assert_allclose(np.asarray(rects[0].get_fill_color(), dtype=float)[:3], inverted, atol=1e-12)
    np.testing.assert_allclose(np.asarray(rects[1].get_fill_color(), dtype=float)[:3],
                               np.asarray(BLUE, dtype=float)[:3], atol=1e-12)
    t.value = (-1.0, 0.0)  # the base value as it is when read
    np.testing.assert_allclose(np.asarray(rects[0].get_fill_color(), dtype=float)[:3],
                               np.asarray(BLUE, dtype=float)[:3], atol=1e-12)


def test_an_area_given_colours_moving_is_the_middle_of_their_gradient() -> None:
    k = Tracker().read("value")
    ax = Axes()
    area = ax.get_area(ax.plot(lambda x: k * x), x_range=(0, 1), color=[BLUE, GREEN])
    manim = [0.4294117647058823, 0.7627450980392156, 0.6352941176470588]
    np.testing.assert_allclose(np.asarray(area.get_fill_color(), dtype=float)[:3], manim, atol=1e-12)
    assert area.get_fill_opacity() == 0.3


def test_a_graph_that_needs_a_number_keeps_its_samples_at_moving_bounds() -> None:
    ax = Axes()
    g = ax.plot(lambda x: math.sin(x))  # sampled at build
    end = _tracker(1.)
    area = ax.get_area(g, x_range=(0, end.read("value")))
    for t in (1., 2.):
        end.value = (t, 0.)
        vertices = area._base_vertices()
        assert vertices[:, 0].max() == pytest.approx(ax.c2p(t)[0])
        assert vertices[-2, 1] == pytest.approx(ax.c2p(t, math.sin(t))[1], abs=3e-5)


def _tracker(v: float) -> Tracker:
    t = Tracker()
    t.value = (v, 0.0)
    return t


def test_a_base_value_that_is_a_number_is_read_as_that_number() -> None:
    # Two numeric bases in one expression: each read is its own number, never a value
    # remembered for an object that is gone.
    r1, r2 = _tracker(2.312).read("value"), _tracker(3.718).read("value")
    ax = Axes()
    area = ax.get_area(ax.plot(lambda x: r1 + r2 + 0 * x), x_range=(0, 1))
    assert area.height == pytest.approx((2.312 + 3.718) * 0.75, abs=1e-12)


def test_a_poles_vertex_is_neither_drawn_nor_placed() -> None:
    k = _tracker(1.0).read("value")
    ax = Axes()
    for f in (lambda x: k / x, lambda x: 1 / x * k):  # a number divided by the sample 0 too
        area = ax.get_area(ax.plot(f), x_range=(-1, 1))
        assert not np.all(np.isfinite(area._base_vertices()))  # vertex 21 is on the pole: the engine leaves it out
        assert np.all(np.isfinite(area.get_center())) and np.isfinite(area.width) and np.isfinite(area.height)
        assert area.width == pytest.approx(2 * 12 / 14, abs=1e-12)


def test_placement_follows_offsets_as_for_any_shape_and_reads_the_vertices_at_base() -> None:
    from palladion.geometry import Square

    t = _tracker(0.5)
    k = t.read("value")

    def follows(make) -> float:
        """How far a dot placed next to the shape moves as k goes from 0.5 to 1.5."""
        dot = Dot().next_to(make(), RIGHT)
        xs = []
        for v in (0.5, 1.5):
            t.value = (v, 0.0)
            xs.append(float(at_base([dot.get_center()[0]], "dot")[0]))
        t.value = (0.5, 0.0)
        return xs[1] - xs[0]

    ax = Axes()

    def area():
        return ax.get_area(ax.plot(np.sin), x_range=(0, _tracker(2.0).read("value")))

    for shifted in (lambda m: m.shift((k, 0.0, 0.0)), lambda m: VGroup(m).shift((k, 0.0, 0.0))):
        assert follows(lambda: shifted(Square())) == pytest.approx(1.0)  # the kernel's rule for any shape
        assert follows(lambda: shifted(area())) == pytest.approx(1.0)
    # A tracker that moves the vertices does not move a plain placement: the box is the base's.
    b = _tracker(2.0)
    moving = ax.get_area(ax.plot(np.sin), x_range=(0, b.read("value")))
    dot = Dot().next_to(moving, RIGHT)
    assert all(isinstance(c, float) for c in dot.get_center())
    assert dot.get_left()[0] == pytest.approx(ax.c2p(2.0)[0] + 0.25, abs=1e-12)
    lo, hi = moving._base_box()  # V3's coordinates: where the node is drawn, its transform applied
    moving.shift((1.0, 0.0, 0.0))
    lo2, hi2 = moving._base_box()
    np.testing.assert_allclose((lo2, hi2), (np.add(lo, (1, 0, 0)), np.add(hi, (1, 0, 0))), atol=1e-12)
    assert moving.get_right()[0] == pytest.approx(hi[0] + 1.0)


def test_reads_of_its_points_are_refused_and_its_ends_follow() -> None:
    t = _tracker(2.0)
    ax = Axes()
    g = ax.plot(np.sin)
    area = ax.get_area(g, x_range=(t.read("value"), 3))
    for read in (lambda: area.get_all_points(), lambda: area.point_from_proportion(0.5),
                 lambda: area.get_points_defining_boundary(), lambda: area.get_center_of_mass(),
                 lambda: VGroup(area).get_all_points(), lambda: VGroup(area).get_center_of_mass(),
                 lambda: VGroup(area, Dot()).get_points_defining_boundary()):
        with pytest.raises(TypeError, match=r"\.live"):
            read()
    np.testing.assert_allclose(VGroup(area, Dot()).get_center(), VGroup(area, Dot()).get_center())  # reductions read
    # The first vertex, where Manim's closed polygon starts and ends, as an expression.
    start, end = area.get_start(), area.get_end()
    assert any(isinstance(c, type(t.read("value"))) for c in start)
    np.testing.assert_allclose(at_base(start, "t"), ax.c2p(2.0), atol=1e-12)
    t.value = (2.5, 0.0)
    np.testing.assert_allclose(at_base(end, "t"), ax.c2p(2.5), atol=1e-12)


def test_a_rigid_owner_places_by_the_regions_box_and_refuses_its_points() -> None:
    from palladion.mobject.embed import InWorld

    k = _tracker(0.5).read("value")
    ax = Axes()
    area = ax.get_area(ax.plot(np.sin), x_range=(0, _tracker(2.0).read("value")))
    lo, hi = area._base_box()
    area.shift((k, 0.0, 0.0))
    world = InWorld(VGroup(area))
    x = world.get_right()[0]
    assert isinstance(x, type(k))  # the region's expression offset is followed under the owner
    assert float(at_base([x], "x")[0]) == pytest.approx(hi[0] + 0.5, abs=1e-12)  # k at its base, 0.5
    with pytest.raises(TypeError, match=r"\.live"):
        world.get_all_points()


def test_an_offset_that_reads_live_geometry_is_followed_through_every_container() -> None:
    """A region shifted by another node's live position: the kernel asks `_base_box` only
    whether a box exists, which needs no number of that offset; the reads keep it."""
    from palladion.mobject import Group, ValueTracker
    from palladion.mobject.embed import InWorld
    from palladion.mobject.values import split_constant

    ax = Axes()
    g = ax.plot(np.sin)
    area = ax.get_area(g, x_range=(0, ValueTracker(2).get_value()))
    marker = Dot()
    x = marker.live.get_center()[0]
    area.shift((x, 0, 0))
    lo, hi = area._base_vertices().min(axis=0), area._base_vertices().max(axis=0)
    for holder in (area, VGroup(area), InWorld(VGroup(area))):
        cx, cy, _ = holder.get_center()
        core, c = split_constant(cx)
        assert core is x and c == pytest.approx((lo[0] + hi[0]) / 2, abs=1e-12)  # the base centre + x
        assert cy == pytest.approx((lo[1] + hi[1]) / 2, abs=1e-12)
    cx = Group(ax, g, area).get_center()[0]  # the axes' box and the region's, which reads x
    assert isinstance(cx, type(x)) and any(a is b for a in X.leaves(cx) for b in X.leaves(x))


def test_the_base_box_is_the_box_of_the_placed_groups_and_a_turn_takes_the_polygons() -> None:
    """V3's pin (contract (b)): at base values `_base_box` is the box of what placement
    reduces; a turn boxes the turned polygon, not the turned box."""
    from palladion.mobject import ValueTracker

    k = ValueTracker(0.5).get_value()
    ax = Axes()
    for shift in (None, (k, 0.0, 0.0)):
        area = ax.get_area(ax.plot(np.sin), x_range=(0, ValueTracker(2).get_value()))
        if shift is not None:
            area.shift(shift)
        for which, anchors in (("points", False), ("anchor", True)):
            ((pts, off),) = area._placed_local_groups(anchors)
            pts = pts + at_base([0.0 if o is None else o for o in off], "offset")
            lo, hi = area._base_box(which)
            np.testing.assert_allclose((lo, hi), (pts.min(axis=0), pts.max(axis=0)), atol=1e-12)
    j = ValueTracker(1.0).get_value()
    turned = ax.get_area(ax.plot(lambda x: j * x, x_range=(0, 2)), x_range=(0, 2))
    turned.rotate(np.pi / 4, about_point=np.zeros(3))
    assert turned.get_left()[0] == pytest.approx(0.0, abs=1e-12)  # the turned box's would be -1.06


def test_a_region_is_revealed_by_its_trim_and_takes_a_paths_keywords() -> None:
    k = _tracker(1.0).read("value")
    ax = Axes()
    area = ax.get_area(ax.plot(lambda x: k * x), x_range=(0, 1), expression_points=True)
    (end,) = area._reveal(None, lambda p: p)
    assert end.node is area.node and end.prop == "trim_end" and end.value(0.5, (1.0,)) == (0.5,)


def test_a_bounded_interval_manim_refuses_is_refused_and_one_that_parts_later_draws_nothing() -> None:
    ax = Axes()
    bounded = ax.plot(np.cos, x_range=(2, 3))
    with pytest.raises(ValueError, match="Ranges not matching"):
        ax.get_area(ax.plot(np.sin), x_range=(0, _tracker(1.0).read("value")), bounded_graph=bounded)
    t = _tracker(2.5)
    area = ax.get_area(ax.plot(np.sin), x_range=(0, t.read("value")), bounded_graph=bounded)
    pts = area._base_vertices()
    assert pts[:, 0].min() == pytest.approx(ax.c2p(2)[0]) and pts[:, 0].max() == pytest.approx(ax.c2p(2.5)[0])
    t.value = (1.0, 0.0)  # the interval [2, 1] is empty: every vertex one point, nothing drawn
    assert len(np.unique(area._base_vertices(), axis=0)) == 1
    # The count is the intersected interval's: [0.5, 1] at the plot's step of 0.1, not [0, 2]'s.
    g = ax.plot(lambda x: t.read("value") * x)
    edge = ax.get_area(g, x_range=(0, 2), bounded_graph=ax.plot(np.cos, x_range=(0.5, 1)))
    assert g.t_step == pytest.approx(0.1) and len(edge._vertices) == 2 * (5 + 1)


def test_an_edge_is_the_graph_as_placed() -> None:
    ax = Axes()
    g = ax.plot(lambda x: 1 + 0 * x).shift((0.0, 1.0, 0.0))  # moved after it was plotted
    constant = ax.get_area(g, x_range=(0, 2))
    moving = ax.get_area(g, x_range=(0, _tracker(2.0).read("value")))
    assert moving.height == pytest.approx(constant.height) == pytest.approx(1.75)
    np.testing.assert_allclose(moving.get_center(), constant.get_center(), atol=1e-12)


def test_a_rectangles_sign_is_its_plotted_points_as_manims() -> None:
    for k in (1.5, -2.0):
        t = _tracker(k)
        ax = Axes(y_range=(1, 5, 1)).shift((0.5, -1.0, 0.0))  # a base other than y = 0, the axes moved
        rects = [ax.get_riemann_rectangles(ax.plot(lambda x, c=c: c * x + 3), x_range=(-2, 2), dx=0.5)
                 for c in (t.read("value"), k)]
        curves = [ax.plot_parametric_curve(lambda u, c=c: (u, c * u + 3, 0), t_range=(-2, 2)) for c in (t.read("value"), k)]
        rects2 = [ax.get_riemann_rectangles(c, x_range=(-2, 2), dx=1) for c in curves]
        for moving, manim in (rects, rects2):
            for m, c in zip(moving, manim, strict=True):
                np.testing.assert_allclose(m._base_vertices(), c.get_vertices(), atol=1e-12)
                np.testing.assert_allclose(np.asarray(m.get_fill_color(), dtype=float)[:3],
                                           np.asarray(c.get_fill_color(), dtype=float)[:3], atol=1e-12)


def test_the_reviews_inputs_on_placement_relative_to_the_axes() -> None:
    from palladion.mobject import Group, ValueTracker
    from palladion.plot import ParametricFunction
    from palladion.theme.constants import UP

    # A Group of axes and graph shifted up: the graph's placement applied once (0.75 tall).
    ax = Axes()
    g = ax.plot(lambda x: 1)
    Group(ax, g).shift(UP)
    assert ax.get_area(g, x_range=(0, ValueTracker(2).get_value())).height == pytest.approx(0.75, abs=1e-12)
    assert ax.get_area(g, x_range=(0, 2)).height == pytest.approx(0.75, abs=1e-12)
    # The graph alone shifted right: the interval stays the axes' (0, 2), as the constant path's.
    ax = Axes()
    g = ax.plot(lambda x: 1)
    g.shift(RIGHT)
    moving, constant = ax.get_area(g, x_range=(0, ValueTracker(2).get_value())), ax.get_area(g, x_range=(0, 2))
    assert constant.width == pytest.approx(1.7142857142857, abs=1e-9)
    assert moving.width == pytest.approx(constant.width, abs=1e-9)
    # y = k x, k = 1, on (0, 2), turned by pi/4 about the origin: the box of the turned vertices.
    k = ValueTracker(1.0).get_value()
    area = ax.get_area(ax.plot(lambda x: k * x, x_range=(0, 2)), x_range=(0, 2))
    area.rotate(np.pi / 4, about_point=np.zeros(3))
    assert area.get_left()[0] == pytest.approx(0.0, abs=1e-12)
    # A two-coordinate ParametricFunction: its z is 0.
    flat = ax.get_area(ParametricFunction(lambda x: (x, k * x)), x_range=(0, 1))
    assert flat.height == pytest.approx(1.0, abs=1e-12)


def test_a_bounded_area_whose_end_python_cannot_evaluate_is_built() -> None:
    from palladion.timeline import Scene

    ax = Axes()
    for end in (ax.live.get_right()[0], Scene().core.runtime_input("end", 1.0, max=5)):
        area = ax.get_area(ax.plot(np.sin), x_range=(0, end), bounded_graph=ax.plot(np.cos))
        assert isinstance(area.node, ExprPath)


def _signed_area(v) -> float:
    v = np.asarray(v, dtype=float)[:, :2]
    return 0.5 * float(np.sum(v[:, 0] * np.roll(v[:, 1], -1) - np.roll(v[:, 0], -1) * v[:, 1]))


def test_the_last_reads_inputs_on_a_graph_moved_relative_to_its_axes() -> None:
    from palladion.mobject import ValueTracker
    from palladion.plot.scale import LogBase

    def both(ax, g, end):
        return ax.get_area(g, x_range=(0, ValueTracker(end).get_value())), ax.get_area(g, x_range=(0, end))

    # Shifted clear of the interval: no drawn point in it, so the edge joins the two
    # function endpoints, as the constant path's (a sample beyond the graph's range is not a
    # point of the edge).
    ax = Axes()
    g = ax.plot(lambda x: 1 + x, x_range=(0, 1))
    g.shift(2 * RIGHT)
    moving, constant = both(ax, g, 1)
    assert constant.width == pytest.approx(0.857143, abs=1e-6)
    assert moving.width == pytest.approx(constant.width, abs=1e-12)
    assert moving.height == pytest.approx(constant.height, abs=1e-12)
    # Unmoved graphs on axes whose points (0, 0) are undefined or move by a value: no refusal.
    ax = Axes(y_range=(0, 2, 1), y_axis_config={"scaling": LogBase(custom_labels=False)})
    moving, constant = both(ax, ax.plot(lambda x: 10, x_range=(0, 1)), 1)
    assert moving.height == pytest.approx(constant.height, abs=1e-12) == pytest.approx(3.0)
    ax = Axes()
    ax.shift((0.0, ValueTracker(0.5).get_value(), 0.0))
    moving = ax.get_area(ax.plot(lambda x: 1), x_range=(0, ValueTracker(2).get_value()))
    assert moving.height == pytest.approx(0.75, abs=1e-12)
    # Reflected: the edge in the order of the graph's parameter, as the constant path's.
    ax = Axes()
    g = ax.plot(lambda x: x + 1, x_range=(-2, 2))
    g.stretch(-1, 0, about_point=np.zeros(3))
    moving, constant = both(ax, g, 1)
    assert moving._base_vertices()[2][0] == pytest.approx(0.857143, abs=1e-6)  # the first drawn vertex
    assert _signed_area(constant.get_vertices()) == pytest.approx(-0.942857, abs=1e-6)
    # The constant path's drawn points end one grid step short of x = 0 (Manim's filter of its
    # step samples), which the moving one samples: within that step's sliver, 0.0214.
    assert _signed_area(moving._base_vertices()) == pytest.approx(-0.942857, abs=0.025)


# -- through the engine -------------------------------------------------------------------
def _fills(snap, step: int = 0) -> list:
    """The fill draws of inline paths, in draw order: (points, verbs, draw)."""
    out = []
    for d in snap["overlay"]["steps"][step]["draws"]:
        g = d["geometry"]
        if g["type"] == "InlinePath" and "paint" in d and "stroke" not in d:
            pts = np.array([[_hex(p["x"]), _hex(p["y"])] for p in g["value"]["points"]])
            out.append((pts, list(g["value"]["verbs"]), d))
    return out


def _colour(draw) -> list:
    c = draw["paint"]["value"]["color"]
    return [_hex(c[k]) for k in "xyz"]


def _exact(engine: np.ndarray, python) -> None:
    want = np.vectorize(_f32)(np.asarray(python, dtype=float))
    assert engine.shape == want.shape
    assert np.array_equal(engine, want), np.max(np.abs(engine - want))


def test_a_region_reading_two_trackers_is_drawn_as_python_evaluates_it(pld_ir_build) -> None:
    for v1, v2 in ((2.312, 3.718), (-1.25, 0.5)):  # each read its own value, summed in one expression
        t1, t2 = Tracker(key="t1"), Tracker(key="t2")
        t1.value, t2.value = (v1, 0.0), (v2, 0.0)
        r1, r2 = t1.read("value"), t2.read("value")
        ax = Axes()
        area = ax.get_area(ax.plot(lambda x: r1 + r2 * np.cos(x)), x_range=(r1 - 3, 2), key="area")
        s = Scene(fps=30)
        s.add(Mobject(t1), Mobject(t2), area)
        p = pld_ir_build(s)
        assert p.returncode == 0, p.stderr
        (pts, _, _), = _fills(pld_ir_build.snapshot_json(0))
        python = area._base_vertices()[:, :2]
        np.testing.assert_allclose(python[1:-1, 1], (v1 + v2 * np.cos(python[1:-1, 0] * 14 / 12)) * 0.75, atol=1e-12)
        _exact(pts, python)


def test_the_engine_draws_each_region_as_python_evaluates_it(pld_ir_build) -> None:
    for a, b, k in SETTINGS:
        # The area, the area between two graphs and the rectangles, in one package: their
        # fills come in the order they were added, so each region's are its own run of them.
        ts, _, _, *regions = _regions(a, b, k)
        s = Scene(fps=30)
        s.add(*(Mobject(t) for t in ts), *regions)
        p = pld_ir_build(s)
        assert p.returncode == 0, p.stderr
        fills = _fills(pld_ir_build.snapshot_json(0))
        per_region = [list(region) if isinstance(region, VGroup) else [region] for region in regions]
        assert len(fills) == sum(map(len, per_region))
        start = 0
        for shapes in per_region:
            region_fills, start = fills[start:start + len(shapes)], start + len(shapes)
            for shape, (pts, verbs, draw) in zip(shapes, region_fills, strict=True):
                assert verbs == list(shape.node.verbs)
                _exact(pts, shape._base_vertices()[:, :2])  # the trackers' bases are the setting
                _exact(np.array(_colour(draw)), np.asarray(shape.get_fill_color(), dtype=float)[:3])


def _dots_beside(pld_ir_build, area, move, ax):
    """A plain `next_to` dot and an `.always` one beside `area`, `move` animating a value
    tracker: (the area's right edge, each dot's centre) at the start and the end of the
    move, each dot found by its entity (its paint in the first frame)."""
    from palladion import timeline as TL
    from palladion.theme.colors import RED

    placed = Dot(key="placed", color=RED).next_to(area, RIGHT)
    follows = Dot(key="follows", color=BLUE)
    follows.always.next_to(area, RIGHT)
    s = Scene(fps=30)
    s.add(move.mobject, area, placed, follows)
    move.anim.key = "move"
    s.timeline = TL.Sequential(move.anim)
    p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
    snap0 = pld_ir_build.snapshot_json(0)
    by_colour = {tuple(np.round(_colour(d), 3)): d["entity"] for d in snap0["overlay"]["steps"][0]["draws"]
                 if d["geometry"]["type"] != "InlinePath"}
    entity = {name: by_colour[tuple(np.round(np.asarray(dot.get_fill_color(), dtype=float)[:3], 3))]
              for name, dot in (("placed", placed), ("follows", follows))}
    assert entity["placed"] != entity["follows"]
    local = {name: (dot._points[:, 0].min() + dot._points[:, 0].max()) / 2  # its centre in its own points
             for name, dot in (("placed", placed), ("follows", follows))}

    def frame(n: int):
        snap = snap0 if n == 0 else pld_ir_build.snapshot_json(n)
        right = max(pts[:, 0].max() + _hex(d["transform"]["m"][4]) for pts, _, d in _fills(snap) if len(pts) > 20)
        centre = {name: _hex(d["transform"]["m"][4]) + local[name] for name in entity
                  for d in snap["overlay"]["steps"][0]["draws"] if d["entity"] == entity[name]}
        return right, centre

    return frame(0), frame(30), 0.25 + follows.radius  # MED_SMALL_BUFF and the radius: centre from the edge


class _Move:
    def __init__(self, tracker, to):
        self.mobject, self.anim = tracker, tracker.animate.set_value(to)


def test_next_to_follows_offsets_and_a_live_read_follows_the_vertices(pld_ir_build) -> None:
    from palladion.mobject import ValueTracker

    # The vertices move (b): a plain next_to stays where it was placed; `.always` follows.
    b = ValueTracker(2.0)
    ax = Axes()
    area = ax.get_area(ax.plot(lambda x: 1.5 * np.sin(x)), x_range=(-1, b.get_value()), key="area")
    (right0, c0), (right1, c1), offset = _dots_beside(pld_ir_build, area, _Move(b, 3.0), ax)
    assert right1 - right0 == pytest.approx(ax.c2p(3.0)[0] - ax.c2p(2.0)[0], abs=1e-5)
    for name in c0:
        assert c0[name] == pytest.approx(right0 + offset, abs=1e-5), name
    assert c1["placed"] == pytest.approx(c0["placed"], abs=1e-6)
    assert c1["follows"] == pytest.approx(right1 + offset, abs=1e-5)
    # The region is moved by an offset (k): both follow, as beside any shape.
    k = ValueTracker(0.0)
    ax = Axes()
    area = ax.get_area(ax.plot(lambda x: 1.5 * np.sin(x)), x_range=(-1, ValueTracker(2.0).get_value()),
                       key="area").shift((k.get_value(), 0.0, 0.0))
    (right0, c0), (right1, c1), offset = _dots_beside(pld_ir_build, area, _Move(k, 1.0), ax)
    assert right1 - right0 == pytest.approx(1.0, abs=1e-5)
    for name in c0:
        assert c0[name] == pytest.approx(right0 + offset, abs=1e-5), name
        assert c1[name] == pytest.approx(right1 + offset, abs=1e-5), name


def test_a_trim_draws_the_first_part_of_the_outline(pld_ir_build) -> None:
    a, b, k = SETTINGS[0]
    ts, _, _, area, _, _ = _regions(a, b, k)
    (end,) = area._reveal(None, lambda p: p)  # what a reveal (Create) asks of it
    area.node.trim_end = end.value(0.5, (1.0,))[0]  # half way
    s = Scene(fps=30)
    s.add(*(Mobject(t) for t in ts), area)
    p = pld_ir_build(s)
    assert p.returncode == 0, p.stderr
    (pts, verbs, _), = _fills(pld_ir_build.snapshot_json(0))
    closed = area._base_vertices()[:, :2]
    closed = np.vstack([closed, closed[:1]])  # the closing segment counts
    half = (len(closed) - 1) / 2  # half the segments, by count (proportion)
    i = int(half)
    assert V.Close not in verbs and len(pts) == i + 2
    _exact(pts[: i + 1], closed[: i + 1])
    np.testing.assert_allclose(pts[-1], closed[i] + (half - i) * (closed[i + 1] - closed[i]), atol=1e-6)
