"""Shapes built from expressions beyond the sampled goldens (C3 V4, AD4 items 4 and 5):
read at a value, an expression path is the shape built from that value as a number
(Manim's arithmetic, which the constant goldens check), its subpaths close as that
shape's do, where Manim divides by 0 or raises it is finite, and what has no expression
form is refused, naming why."""

from __future__ import annotations

import numpy as np
import pytest

import palladion.geometry as G
from palladion import expr as X
from palladion.geometry._space import unit
from palladion.geometry.tests.test_expression_goldens import V, bound
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.ir.schema_fb import PathVerb
from palladion.mobject import VMobject
from palladion.theme.constants import TAU

BUILDS = {
    "Angle of a line that varies": lambda v: G.Angle(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 0, 0], [v, 1.5, 0])),
    "Angle the other way, with a dot": lambda v: G.Angle(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 0, 0], [v, 1.5, 0]),
                                                         other_angle=True, dot=True),
    "Angle of short lines": lambda v: G.Angle(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 0, 0], [v * 0.3, 0.2, 0])),
    "RightAngle of a line that varies": lambda v: G.RightAngle(G.Line([0, 0, 0], [v, 0, 0]),
                                                               G.Line([0, 0, 0], [0, 2, 0])),
    "TangentialArc": lambda v: G.TangentialArc(G.Line([0, 0, 0], [v, 0, 0]), G.Line([0, 0, 0], [0.5, 2, 0]), 0.5),
    "TangentialArc other corner": lambda v: G.TangentialArc(G.Line([0, 0, 0], [v, 0, 0]),
                                                            G.Line([0, 0, 0], [0.5, 2, 0]), 0.5, corner=(-1, 1)),
    "Polygon rounded": lambda v: G.Polygon([0, 0, 0], [v, 0, 0], [1, 1.5, 0]).round_corners(0.2),
    "Line pulled in": lambda v: G.Line([0, 0, 0], [v, 1, 0], buff=0.5),
    "Line too short to pull in": lambda v: G.Line([0, 0, 0], [v * 0.1, 0.05, 0], buff=0.5),
    "Line curved": lambda v: G.Line([0, 0, 0], [v, 1, 0], path_arc=1.0),
    "Arrow with a stealth tip": lambda v: G.Arrow([0, 0, 0], [v, 1, 0], tip_shape=G.StealthTip),
    "Arrow with a circle tip": lambda v: G.Arrow([0, 0, 0], [v, 1, 0], tip_shape=G.ArrowCircleFilledTip),
    "Arrow with a square tip": lambda v: G.Arrow([0, 0, 0], [v, 1, 0], tip_shape=G.ArrowSquareFilledTip),
    "Arc with a start tip": lambda v: G.Arc(angle=v).add_tip(at_start=True),
    "Brace above a target that varies": lambda v: G.Brace(G.Square(side_length=v), direction=[0, 1, 0]),
    "Brace left of a target moved": lambda v: G.Brace(G.Rectangle(width=v, height=1).shift([0.3, v, 0]),
                                                      direction=[-1, 0, 0]),
    "BraceBetweenPoints": lambda v: G.BraceBetweenPoints([0.5, 0.2, 0], [v, 1, 0]),
    "BraceBetweenPoints pointing back": lambda v: G.BraceBetweenPoints([0.5, 0.2, 0], [-v, -1, 0]),
    "BraceBetweenPoints given a direction": lambda v: G.BraceBetweenPoints([0, 0, 0], [v, 1, 0], direction=[0, -1, 0]),
    "SurroundingRectangle of two": lambda v: G.SurroundingRectangle(G.Square(1.0), G.Circle(radius=v)),
    "Annulus": lambda v: G.Annulus(inner_radius=v * 0.5),
    "DashedVMobject of a circle": lambda v: G.DashedVMobject(G.Circle(radius=v)),
    "Arc whole, from a start angle that varies": lambda v: G.Arc(start_angle=v, angle=TAU),
    "Brace off an axis": lambda v: G.Brace(G.Square(side_length=v), direction=[1, 1, 0]),
    "Brace off an axis, of a target moved": lambda v: G.Brace(G.Square(1.0).shift([v, 0, 0]), direction=[1, 2, 0]),
    "BraceBetweenPoints off the plane": lambda v: G.BraceBetweenPoints([1, 2, 3], [1 + v, 2, 7]),
    "ArcPolygon with arcs configured": lambda v: G.ArcPolygon([0, 0, 0], [2, 0, 0], [1, 1.5, 0],
                                                              arc_config={"angle": v * 0.5}),
    "Arrow with a tip width that varies": lambda v: G.Arrow([0, 0, 0], [2, 1, 0], tip_style={"width": v * 0.2}),
    "LabeledDot of a label that varies": lambda v: G.LabeledDot(G.Square(side_length=v * 0.3)),
    "Line moved, put on new ends": lambda v: G.Line([0, 0, 0], [2, 0, 0]).shift([v, 0, 0]).put_start_and_end_on(
        [1, 1, 0], [2, 1, 0]),
    "ArcBetweenPoints given a centre": lambda v: G.ArcBetweenPoints([0, 0, 0], [2, 0, 0], angle=v,
                                                                    arc_center=[v, 0, 0]),
    "ArcBetweenPoints above the plane": lambda v: G.ArcBetweenPoints([0, 0, v], [2, 0, v], angle=v),
    "Arrow whose tip's paint varies": lambda v: G.Arrow([0, 0, 0], [2, 1, 0],
                                                        tip_style={"start_angle": 0.3, "fill_opacity": v * 0.3}),
    "Line of two curves put on new ends": lambda v: G.Line([0, 0, 0], [v, 0, 0]).insert_n_curves(1)
    .put_start_and_end_on([1, 1, 0], [2, 1, 0]),
}
NUMBERS = {"Line moved, put on new ends", "Arrow whose tip's paint varies"}
# Values at which Manim's construction branches or degenerates, each checked with its others.
VALUES = {
    "Vector to a point": (0.0, 1.0),
    "Arrow pulled in to a point": (0.5, 1.0),
    "Underline": (0.0, -0.2, 0.4, 1.0, 1.5),
    "Line put from ends that meet": (0.0, 1.0, -2.0),
    "ArcBetweenPoints at a tiny angle": (1e-17, 1e-6, 0.5),
}
BUILDS.update({
    "Vector to a point": lambda v: G.Vector([v, 0, 0]),
    "Arrow pulled in to a point": lambda v: G.Arrow([0, 0, 0], [v, 0, 0], buff=0.25),
    "Underline": lambda v: G.Underline(G.Square(1.0), buff=v),
    "Line put from ends that meet": lambda v: G.Line([0, 0, 0], [v, 0, 0]).put_start_and_end_on([1, 1, 0], [2, 1, 0]),
    "ArcBetweenPoints at a tiny angle": lambda v: G.ArcBetweenPoints([-2, -0.5, 0], [2, 1, 0], angle=v),
})


def _paths(m) -> list:
    return [p for p in m.get_family() if isinstance(p, VMobject)]


def _closes(p) -> int:
    return [int(v) for v in p.node.verbs].count(PathVerb.Close)


@pytest.mark.parametrize("name", sorted(BUILDS))
def test_an_expression_path_read_at_a_value_is_the_shape_built_from_it(name) -> None:
    built = BUILDS[name](V)
    # A path only moved by the value, or only painted by it, keeps numbers for its points.
    assert any(p.expression_points for p in _paths(built)) != (name in NUMBERS)
    for value in VALUES.get(name, (1.3, 2.7)):
        expected = _paths(BUILDS[name](value))
        with bound(value):
            got = [(np.asarray(p.points, dtype=float), [len(s) for s in p.get_subpaths()], p.is_closed())
                   for p in _paths(built)]
        assert len(got) == len(expected)
        for (points, subpaths, closes), e in zip(got, expected, strict=True):
            np.testing.assert_allclose(points, e.points, rtol=0, atol=1e-9, err_msg=f"{name} = {value}")
            assert subpaths == [len(s) for s in e.get_subpaths()]
            # A path collapsed to a point reads closed in numbers; its structure, fixed when it
            # was built, cannot know it (and a point draws the same either way).
            assert closes == e.is_closed() or np.ptp(np.asarray(e.points), axis=0).max() == 0


@pytest.mark.parametrize("build", [
    lambda: G.Annulus(outer_radius=V), lambda: G.DashedVMobject(G.Circle(radius=V)), lambda: G.Square(side_length=V),
    lambda: G.Brace(G.Square(side_length=V)), lambda: G.SurroundingRectangle(G.Square(1.0).live),
    lambda: G.Arc(start_angle=V, angle=TAU),
], ids=["Annulus", "DashedVMobject", "Square", "Brace", "SurroundingRectangle of a live view", "Arc whole"])
def test_each_closed_subpath_of_an_expression_path_closes(build) -> None:
    # The engine closes a subpath whose ends meet in scene units (K5.c); the SDK states no
    # Close, and each subpath's ends read equal by the path's own predicate.
    m = build()
    assert m.expression_points
    assert _closes(m) == 0
    assert all(m.consider_points_equals(s[0], s[-1]) for s in m.get_subpaths())



def test_an_open_expression_path_is_not_read_as_closed() -> None:
    # The check above is not true of every expression path: a half arc's ends do not meet.
    m = G.Arc(start_angle=V, angle=TAU / 2)
    assert m.expression_points
    assert not any(m.consider_points_equals(s[0], s[-1]) for s in m.get_subpaths())

def _finite(m, value) -> bool:
    with bound(value):
        return all(np.isfinite(np.asarray(p.points, dtype=float)).all() for p in _paths(m))


@pytest.mark.parametrize("build, values", [
    (lambda v: G.ArcBetweenPoints([-2, -0.5, 0], [2, 1, 0], angle=v, start_angle=1.0), (0.0, 1e-17, 1e-300)),
    (lambda v: G.Angle(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 1, 0], [v, 1, 0])), (2.0, -1.0)),
    (lambda v: G.TangentialArc(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 1, 0], [v, 1, 0]), 0.5), (2.0, -1.0)),
    (lambda v: G.Angle(G.Line([0, 0, 0], [2, 0, 0]), G.Line([0, 1, 0], [v, 1, 0]), quadrant=(-1, 1), dot=True),
     (2.0, -1.0)),
    (lambda v: G.TangentialArc(G.Line([0, 0, 0], [v, 0, 0]), G.Line([0, 0, 0], [0.5, 2, 0]), 0), (1.0, 2.0)),
    # Made anew, Manim's line has one curve: where the ends meet, the path of two keeps its put.
    (lambda v: G.Line([0, 0, 0], [v, 0, 0]).insert_n_curves(1).put_start_and_end_on([1, 1, 0], [2, 1, 0]), (0.0,)),
], ids=["ArcBetweenPoints at angles too small to part its ends", "Angle of parallel lines",
        "TangentialArc of parallel lines", "Angle of parallel lines with a dot, the other way",
        "TangentialArc of radius 0", "Line of two curves put from ends that meet"])
def test_where_manims_construction_divides_by_0_or_raises_the_path_is_finite(build, values) -> None:
    m = build(V)
    for value in values:
        assert _finite(m, value), value


def test_a_constant_expression_builds_as_the_number_it_is() -> None:
    m = G.ArcBetweenPoints([-2, -0.5, 0], [2, 1, 0], angle=X.const(0.0))
    assert not m.expression_points
    np.testing.assert_array_equal(m.points, G.ArcBetweenPoints([-2, -0.5, 0], [2, 1, 0], angle=0.0).points)
    assert len(m.points) == 4  # Manim's one-curve line


def test_a_rectangle_around_a_live_target_holds_every_control_point() -> None:
    """Manim's Group measures every control point: a cubic bowed up by its handles is
    surrounded up to them, where its anchors' box is flat."""
    bowed = G.CubicBezier([0, 0, 0], [1, 3, 0], [2, 3, 0], [3, 0, 0])

    def box(leaf):  # the target as the engine reads it: its anchors, and every point
        return {"anchor_box": (0, 0, 0, 3, 0, 0), "points_box": (0, 0, 0, 3, 3, 0)}[leaf.owner.channel][
            leaf.owner.component]

    class At(X._Eval):
        def value(self, e, frame):
            return np.float64(box(e)) if e.op == Op.Read else super().value(e, frame)

    got = [[float(At().value(c, None)) if isinstance(c, X.Expr) else c for c in p]
           for p in np.asarray(G.SurroundingRectangle(bowed.live).points, dtype=object)]
    np.testing.assert_allclose(got, G.SurroundingRectangle(bowed).points, rtol=0, atol=1e-12)


def test_the_centre_of_an_arc_that_varies_is_manims() -> None:
    for build, values in ((lambda v: G.Arc(radius=v, arc_center=[1, 2, 0]), (0.0, 1.5)),
                          (lambda v: G.Arc(start_angle=v, arc_center=[v, 0, 0]), (0.5, 2.0)),
                          (lambda v: G.Arc(radius=v, arc_center=[0, 0, 1]), (0.0, 1.0))):  # off the plane
        centre = build(V).get_arc_center(warning=False)
        for value in values:
            with bound(value):
                got = np.asarray(centre, dtype=float)
            np.testing.assert_allclose(got, build(value).get_arc_center(warning=False), rtol=0, atol=1e-12)


def test_a_unit_vector_of_a_vector_that_is_0_is_0() -> None:
    u = unit([V, 0.0, 0.0])
    for value, expected in ((0.0, (0, 0, 0)), (-2.0, (-1, 0, 0))):
        with bound(value):
            np.testing.assert_array_equal(np.asarray(u, dtype=float), expected)


def test_a_triangle_tips_base_is_manims_where_it_is_symmetric_about_its_axis() -> None:
    for start_angle in (np.pi, 0.0, np.pi / 2, None):
        base = G.ArrowTriangleTip(length=V, width=1.0, start_angle=start_angle).base
        with bound(2.0):
            got = np.asarray(base, dtype=float)
        np.testing.assert_allclose(got, G.ArrowTriangleTip(length=2.0, width=1.0, start_angle=start_angle).base,
                                   rtol=0, atol=1e-12)


@pytest.mark.parametrize("build, says", [
    (lambda: G.Brace(G.Square(side_length=1.0).live, direction=[1, 1, 0]), "quarter turns only"),
    (lambda: G.Line(G.Square(side_length=V), [3, 0, 0]), "met at its boundary"),
    (lambda: G.ArcPolygonFromArcs(G.Arc(radius=V), G.Arc(start_angle=2)), "`arcs` is given a mobject that varies"),
    (lambda: G.ArcPolygonFromArcs(G.Arc().live, G.Arc(start_angle=2)), "`arcs` is given a mobject that varies"),
    (lambda: G.ArcBrace(G.Arc(angle=V)), "`arc` is given a mobject that varies"),
    (lambda: G.ArcBetweenPoints([0, 0, 0], [V, 1, 0], radius=2.0), "given a `radius` and ends that vary"),
    (lambda: G.Underline(G.Square(1.0), buff=V, path_arc=1.0), "pulled in by `buff` along an arc"),
    (lambda: G.ArrowTriangleTip(length=V, width=1.0, start_angle=0.3).base, "symmetric about its axis"),
], ids=["Brace of a live view off an axis", "Line met at a boundary", "ArcPolygonFromArcs",
        "ArcPolygonFromArcs of a live view", "ArcBrace", "ArcBetweenPoints by a radius", "Underline curved",
        "a triangle tip turned off the axes"])
def test_what_has_no_expression_form_is_refused_naming_why(build, says) -> None:
    with pytest.raises((TypeError, DiagnosticError), match=says):
        build()


def _placed(make, use_next_to: bool, at: float):
    """The centre of a mark put at the tip of `make(V)` read at `at`, and of one put at the tip of
    the numeric `make(at)`."""
    mark, expected = G.Square(side_length=0.3), G.Square(side_length=0.3)
    make(V).put_at_tip(mark, use_next_to=use_next_to)
    make(at).put_at_tip(expected, use_next_to=use_next_to)
    with bound(at):
        return np.asarray(mark.get_center(), dtype=float), np.asarray(expected.get_center(), dtype=float)


@pytest.mark.parametrize("make", [
    lambda r: G.Brace(G.Square(), buff=0.2 + r),
    lambda r: G.Brace(G.Square().shift((r, 0, 0))),
    lambda r: G.Brace(G.Square().shift((r, 0, 0)), direction=(1.0, 1.0, 0.0)),
    lambda r: G.Brace(G.Square(side_length=1 + r)),
    lambda r: G.Brace(G.Square(side_length=1 + r), direction=(1.0, 0.0, 0.0)),
    lambda r: G.Brace(G.Square(), buff=0.2).shift((r, 0, 0)),
], ids=["buff varies", "target moved", "target moved, diagonal", "target resized", "resized, right",
        "numeric brace moved"])
@pytest.mark.parametrize("use_next_to", [True, False])
def test_a_brace_whose_place_or_size_varies_puts_a_mobject_at_its_tip_as_the_numeric_brace_does(make, use_next_to):
    for at in (0.5, 1.5):
        got, expected = _placed(make, use_next_to, at)
        np.testing.assert_allclose(got, expected, atol=1e-12)


@pytest.mark.parametrize("make", [
    lambda r: G.Brace(G.Square(side_length=1 + r), direction=(1.0, 2.0, 0.0)),
    lambda r: G.Brace(G.Square(side_length=1 + r)).rotate(np.pi / 2),
    lambda r: G.Brace(G.Square(side_length=1 + r)).scale(-1),
    lambda r: G.BraceBetweenPoints((0, 0, 0), (2 + r, 1, 0)),
], ids=["oblique, resized", "resized, then turned", "resized, then flipped", "between points that vary"])
def test_where_the_direction_varies_a_mobject_at_the_tip_follows_as_beside_the_numeric_brace(make) -> None:
    for use_next_to in (True, False):
        for at in (0.5, 1.5):
            got, expected = _placed(make, use_next_to, at)
            np.testing.assert_allclose(got, expected, atol=1e-9)
    brace, mark = make(V), G.Square(side_length=0.3)
    before = np.array(mark.get_center(), dtype=float)
    with pytest.raises(TypeError, match="use_next_to=False"):  # which edge to align has no one answer
        brace.put_at_tip(mark, aligned_edge=(1.0, 0.0, 0.0))
    np.testing.assert_array_equal(np.asarray(mark.get_center(), dtype=float), before)  # refused before it moved


def test_the_rounded_side_refuses_where_a_translation_would_decide_it() -> None:
    # A side of exactly a half: the numeric brace rounds it by the translation's own last bits.
    tilted = G.Brace(G.Square()).rotate(np.pi / 3, axis=(1.0, 0.0, 0.0), about_point=(0.0, 0.0, 0.0))
    with pytest.raises(TypeError, match="use_next_to=False"):
        tilted.shift((0, V, 0)).put_at_tip(G.Square(side_length=0.3), aligned_edge=(1.0, 0.0, 0.0))


def test_the_built_axis_is_only_a_standard_braces() -> None:
    class Sheared(G.Brace):
        def generate_points(self) -> None:
            super().generate_points()
            self.apply_matrix([[1, 3], [0, 1]])

    with pytest.raises(TypeError, match="use_next_to=False"):
        Sheared(G.Square(side_length=1 + V)).put_at_tip(G.Square(side_length=0.3), aligned_edge=(1.0, 0.0, 0.0))


def test_a_cutouts_hole_may_vary_and_its_fill_then_reads_no_direction() -> None:
    """Which way a varying hole turns is not known when the shape is made: its points are appended as
    they are, and the even-odd rule leaves out what lies in two of the shapes."""
    from palladion.core.nodes import FILL_RULES

    still = G.Cutout(G.Square(side_length=4), G.Square(side_length=1))
    moving = G.Cutout(G.Square(side_length=4), G.Square(side_length=V))
    assert still.node.fill_rule == FILL_RULES["nonzero"] and moving.node.fill_rule == FILL_RULES["evenodd"]
    with bound(1.0):
        got = np.asarray(moving.points, dtype=float)
    np.testing.assert_allclose(got[:16], np.asarray(still.points, dtype=float)[:16])
    np.testing.assert_allclose(got[16:], G.Square(side_length=1).points)
