"""A path whose control points are expressions (C3 AD6; V3's M5): the node is an
`ExprPath`, chosen at construction; the base state holds numbers and `Expr`s; the
structure (where subpaths split) and the path's own closure reads (`is_closed`, the
smoother's) are decided by equal numbers or by the same expression object; reads reduce
to expressions, and a read that needs a number raises root I1's guard at the author's
line. The node states no Close: whether a stroked subpath closes is the engine's, in
scene units (C3 AD4; C1's K5.c)."""

from __future__ import annotations

import json
import math
import subprocess

import numpy as np
import pytest

from palladion import expr as X
from palladion import timeline as TL
from palladion.core import ExprPath, Flex
from palladion.core import Path as CorePath
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
import palladion.geometry as G
from palladion.mobject.values import is_expr
from palladion.mobject import CurvesAsSubmobjects, InWorld, ValueTracker, Vector, VGroup, VMobject, point
from palladion.theme import DL, DOWN, DR, LEFT, ORIGIN, OUT, RIGHT, UL, UP, UR
from palladion.theme.constants import TAU

V = fb.PathVerb
S = TL.Scene()
R = S.core.runtime_input("radius", 1.0, min=0.5, max=3)


class _At(X._Eval):
    """An expression's value with its reads and runtime inputs bound by `env(leaf)`."""

    def __init__(self, env):
        super().__init__()
        self.env = env

    def value(self, e, frame):
        if e.op in (Op.Read, Op.RuntimeInput, Op.Time):
            return np.float64(self.env(e))
        return super().value(e, frame)


def ev(v, env) -> float:
    return float(v) if not isinstance(v, X.Expr) else float(_At(env).value(v, None))


def at(a, env) -> np.ndarray:
    return np.array([ev(c, env) for c in np.asarray(a, dtype=object).reshape(-1)]).reshape(np.shape(a))


def radius(r: float):
    return lambda e: r


def arc_points(angle: float = math.tau, n: int = 9) -> np.ndarray:
    """Manim's `Arc._set_pre_positioned_points` on the unit circle (numbers)."""
    anchors = np.array([np.cos(a) * RIGHT + np.sin(a) * UP for a in np.linspace(0, angle, n)])
    tangents = np.zeros(anchors.shape)
    tangents[:, 1], tangents[:, 0] = anchors[:, 0], -anchors[:, 1]
    factor = 4 / 3 * np.tan(angle / (n - 1) / 4)
    return anchors[:-1], anchors[:-1] + factor * tangents[:-1], anchors[1:] - factor * tangents[1:], anchors[1:]


def circle(r, *, expression_points: bool = True, key: str | None = None) -> VMobject:
    """`Circle(radius=r)` as Manim builds it: the unit arc's points, scaled about the origin."""
    c = VMobject(expression_points=expression_points, key=key)
    c.set_anchors_and_handles(*arc_points())
    return c.scale(r, about_point=ORIGIN)


def square(side: float = 1.0) -> VMobject:
    return VMobject().set_points_as_corners([ORIGIN, RIGHT * side, (side, side, 0), UP * side, ORIGIN])


# -- the node class ----------------------------------------------------------------------

def test_the_node_is_an_expression_path_chosen_at_construction_and_never_swapped() -> None:
    assert isinstance(VMobject().node, CorePath)
    p = VMobject(expression_points=True, key="p")
    node = p.node
    assert isinstance(node, ExprPath) and node.key == "p" and node.type_name == "VMobject"
    p.set_points_as_corners([ORIGIN, RIGHT, UP]).shift(point([R, 0, 0])).scale(R).stretch(2, 1)
    assert p.node is node

    class Ring(VMobject):
        expression_points = True

    assert isinstance(Ring().node, ExprPath) and isinstance(Ring(expression_points=False).node, CorePath)


def test_an_arc_of_a_trackers_radius_emits_cubics_and_reads_closed_where_its_numbers_were_equal() -> None:
    t = ValueTracker(1.0)
    c = circle(t.value)
    n = c.node
    assert list(n.verbs) == [V.MoveTo] + [V.CubicTo] * 8 and c.is_closed()
    assert len(n.points) == 2 * (1 + 3 * 8) and all(isinstance(x, X.Expr) for x in n.points)
    reads = {leaf.owner for x in n.points for leaf in X.leaves(x) if leaf.op == Op.Read}
    assert {(r.node, r.captured) for r in reads} == {(t.node, False)}
    for r in (0.5, 2.0):
        ref = circle(r, expression_points=False).node.points
        assert np.allclose([ev(x, radius(r)) for x in n.points], ref, atol=1e-12)


def test_a_constant_leaf_is_emitted_and_read_as_a_number() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UR, ORIGIN])
    n = p.node
    assert isinstance(n, ExprPath) and list(n.verbs) == [V.MoveTo] + [V.CubicTo] * 3
    assert all(x.op == Op.Const for x in n.points)
    ref = VMobject().set_points_as_corners([ORIGIN, RIGHT, UR, ORIGIN]).node.points
    assert [x.value for x in n.points] == list(ref)
    pts = p.points
    assert pts.dtype == object and pts.shape == (12, 3) and all(type(c) is float for c in pts.reshape(-1))
    assert p.width == 1.0 and p.height == 1.0 and np.array_equal(p.get_center(), (0.5, 0.5, 0))
    assert p.get_arc_length() == pytest.approx(2 + math.sqrt(2))  # numbers: a length is one


# -- structure, decided without evaluating -------------------------------------------------

def test_a_rectangle_around_a_live_target_reads_closed_by_the_identity_of_its_corners() -> None:
    target = square().shift(RIGHT * 2)
    live = target.live
    buff = 0.25
    ul, ur = live.get_corner(UL) + buff * UL, live.get_corner(UR) + buff * UR
    dr, dl = live.get_corner(DR) + buff * DR, live.get_corner(DL) + buff * DL
    rect = VMobject(expression_points=True).set_points_as_corners([ul, ur, dr, dl, ul])
    n = rect.node
    assert list(n.verbs) == [V.MoveTo] + [V.CubicTo] * 4 and rect.is_closed()
    reads = {leaf.owner for x in n.points if isinstance(x, X.Expr) for leaf in X.leaves(x) if leaf.op == Op.Read}
    assert reads and all(r.node is target.node and not r.captured for r in reads)

    def box(e):  # the target's anchor box as the engine reads it: x in [2, 3], y in [0, 1]
        lo, hi = (2.0, 0.0, 0.0), (3.0, 1.0, 0.0)
        return (lo + hi)[e.owner.component]

    corners = at(rect.get_anchors(), box)[::2]
    assert np.allclose(corners, [(1.75, 1.25, 0), (3.25, 1.25, 0), (3.25, -0.25, 0), (1.75, -0.25, 0)])
    assert ev(rect.width, box) == pytest.approx(1.5) and np.allclose(at(rect.get_center(), box), (2.5, 0.5, 0))


def test_a_surrounding_rectangle_built_as_manim_builds_it_follows_its_target() -> None:
    # Manim's SurroundingRectangle: a Rectangle of the target's width and height plus
    # the buffers (a unit square stretched to fit), moved to the target.
    target = square()
    rect = VMobject(expression_points=True).set_points_as_corners([UR, UL, DL, DR, UR])
    rect.stretch_to_fit_width(target.live.width + 0.5).stretch_to_fit_height(target.live.height + 0.5)
    rect.move_to(target.live)
    assert list(rect.node.verbs) == [V.MoveTo] + [V.CubicTo] * 4 and rect.is_closed()

    def box(e):
        lo, hi = (-1.0, 2.0, 0.0), (3.0, 3.0, 0.0)  # the target as the engine reads it later
        return (lo + hi)[e.owner.component]

    assert ev(rect.width, box) == pytest.approx(4.5) and ev(rect.height, box) == pytest.approx(1.5)
    assert np.allclose(at(rect.get_center(), box), (1, 2.5, 0))
    assert np.allclose(at(rect.get_corner(UL), box), (-1.25, 3.25, 0))


def test_points_equal_only_at_some_instants_leave_the_path_open_and_split() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([point([R, 0, 0]), UP, point([abs(R), 0, 0])])
    assert list(p.node.verbs) == [V.MoveTo, V.CubicTo, V.CubicTo]  # equal when R >= 0 only: open
    assert not p.is_closed()
    p.close_path()  # the author closes it: a line back to the very first point
    assert list(p.node.verbs) == [V.MoveTo] + [V.CubicTo] * 3 and p.is_closed()
    assert p.points[-1][0] is p.points[0][0]  # the line ends on that very expression object

    q = VMobject(expression_points=True)
    q.add_cubic_bezier_curve(ORIGIN, UP, point([R, 1, 0]), point([R, 0, 0]))
    q.add_cubic_bezier_curve(point([R, 0, 0]), RIGHT, RIGHT, point([R * 2, 0, 0]))  # the same Expr: continues
    q.add_cubic_bezier_curve(point([R * 2, 0.0, 0]), DOWN, DOWN, ORIGIN)  # an equal Expr is the same object
    q.add_cubic_bezier_curve(point([R - abs(R), 0.0, 0]), DOWN, DOWN, ORIGIN)  # 0 only while R >= 0: a new subpath
    assert list(q.node.verbs) == [V.MoveTo, V.CubicTo, V.CubicTo, V.CubicTo, V.MoveTo, V.CubicTo]
    assert len(q.get_subpaths()) == 2


def test_close_path_closes_a_path_moved_by_an_expression() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([point([R, 0, 0]), UP, RIGHT])
    p.shift(point([0, R, 0]))  # the translation, not the points
    p.close_path()
    assert list(p.node.verbs) == [V.MoveTo] + [V.CubicTo] * 3 and p.is_closed()


# -- edits -----------------------------------------------------------------------------------

def test_an_expression_scale_and_stretch_map_the_points_by_object_arithmetic() -> None:
    p = square().copy()
    e = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UR, UP, ORIGIN])
    e.stretch(R, 0).scale(R, about_point=ORIGIN).shift(RIGHT)
    assert list(e.node.verbs) == [V.MoveTo] + [V.CubicTo] * 4 and e.is_closed()
    for r in (0.5, 2.0):
        ref = p.copy().stretch(r, 0).scale(r, about_point=ORIGIN).shift(RIGHT)
        assert np.allclose(at(e.points, radius(r)), ref.points)
        assert ev(e.width, radius(r)) == pytest.approx(r * r) and ev(e.height, radius(r)) == pytest.approx(r)
    t = ValueTracker(2.0)
    e.stretch(t.value, 1, about_edge=DOWN)  # a tracker's value, about an edge that is an expression
    assert e.node.points and list(e.node.verbs) == [V.MoveTo] + [V.CubicTo] * 4 and e.is_closed()
    e.apply_matrix(np.array([[R, 0], [0, 1]], dtype=object))
    assert list(e.node.verbs) == [V.MoveTo] + [V.CubicTo] * 4 and e.is_closed()


def test_a_group_of_expression_paths_takes_an_expression_scale() -> None:
    a = circle(R)
    b = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP]).shift(RIGHT * 3)
    g = VGroup(a, b).scale(R, about_point=ORIGIN)
    for r in (0.5, 2.0):
        tri = VMobject().set_points_as_corners([ORIGIN, RIGHT, UP]).shift(RIGHT * 3)
        ref = VGroup(circle(r, expression_points=False), tri).scale(r, about_point=ORIGIN)
        assert ev(g.width, radius(r)) == pytest.approx(ref.width)
        assert np.allclose(at(g.get_center(), radius(r)), ref.get_center())


def test_manims_builders_and_placements_run_on_expressions() -> None:
    # set_points_smoothly (the smooth handles are linear in the anchors), and
    # put_start_and_end_on with an end that is an expression (Manim's scale and turn in
    # the plane, as one linear map whose entries are expressions).
    def smooth(x, *, exprs: bool = True):
        return VMobject(expression_points=exprs).set_points_smoothly([ORIGIN, point([x, 1, 0]), RIGHT * 2, UP * 3])

    def line(x, *, exprs: bool = True):
        return VMobject(expression_points=exprs).set_points_as_corners([ORIGIN, RIGHT]).put_start_and_end_on(
            point([1, 1, 0]), point([x, -1, 0]))

    s, ln = smooth(R), line(R)
    assert list(s.node.verbs) == [V.MoveTo] + [V.CubicTo] * 3
    for r in (0.5, 2.0, -3.0):
        assert np.allclose(at(s.points, radius(r)), smooth(r, exprs=False).points)
        assert np.allclose(at(ln.points, radius(r)), line(r, exprs=False).points)
    with pytest.raises(TypeError, match=r"apply_matrix\(\[\[cos"):
        ln.rotate(R)  # a turn by an expression names its form on an expression path
    a = X.const(0.0) + R  # an angle that is an expression
    ln.apply_matrix(np.array([[X.cos(a), -X.sin(a)], [X.sin(a), X.cos(a)]], dtype=object), about_point=ORIGIN)
    ref = line(1.25, exprs=False).rotate(1.25, about_point=ORIGIN)
    assert np.allclose(at(ln.points, radius(1.25)), ref.points)


# -- reads -----------------------------------------------------------------------------------

def test_reads_reduce_to_expressions() -> None:
    c = circle(R).shift(point([R, 0, 0]))  # an expression translation as well
    pts = c.points
    assert isinstance(pts, Vector) and pts.shape == (32, 3)
    for r in (0.5, 1.5, 3.0):
        ref = circle(r, expression_points=False).shift(RIGHT * r)
        env = radius(r)
        assert np.allclose(at(pts, env), ref.points)
        assert np.allclose(at(c.get_center(), env), ref.get_center())
        assert ev(c.width, env) == pytest.approx(ref.width) and ev(c.height, env) == pytest.approx(ref.height)
        for d in (UL, DR, UP, LEFT, OUT):
            assert np.allclose(at(c.get_critical_point(d), env), ref.get_critical_point(d))
        assert np.allclose(at(c.get_boundary_point(UR), env), ref.get_boundary_point(UR))
        assert np.allclose(at(c.get_start(), env), ref.get_start())
        assert np.allclose(at(c.get_nth_curve_function(2)(0.25), env), ref.get_nth_curve_function(2)(0.25))


@pytest.mark.parametrize("read", [
    lambda c: c.get_arc_length(),
    lambda c: c.point_from_proportion(0.5),
    lambda c: c.get_nth_curve_length(0),
    lambda c: c.proportion_from_point(RIGHT),
    lambda c: c.get_direction(),
    lambda c: float(c.points[0][0]),
    lambda c: float(c.width),
    lambda c: bool(c.get_right()[0] > 1),
], ids=["arc_length", "point_from_proportion", "curve_length", "proportion_from_point", "direction", "float",
        "float_width", "comparison"])
def test_a_read_that_needs_a_number_raises_the_guard_at_the_authors_line(read) -> None:
    c = circle(ValueTracker(1.0).value)
    with pytest.raises(DiagnosticError) as e:
        read(c)
    assert e.value.code == "TIME_VARYING_READ" and e.value.file == __file__


# -- refusals --------------------------------------------------------------------------------

def test_a_constant_path_given_expression_points_refuses_naming_the_construction() -> None:
    edits = [
        lambda p: p.set_points_as_corners([ORIGIN, point([R, 1, 0])]),
        lambda p: p.add_line_to(point([R, 1, 0])),
        lambda p: p._set_points(circle(R).points),
        lambda p: p.scale(R),
        lambda p: p.stretch(R, 0),
        lambda p: p.apply_matrix(np.array([[R, 0], [0, 1]], dtype=object)),
        lambda p: VGroup(p, circle(R)).scale(R),  # one member is a constant path
    ]
    for edit in edits:
        p = square()
        before = np.array(p.points)
        with pytest.raises(TypeError, match=r"expression_points=True") as e:
            edit(p)
        assert "expression path" in str(e.value) and "V1's schema" not in str(e.value)
        np.testing.assert_array_equal(p.points, before)


def test_a_captured_read_in_a_paths_points_is_refused_naming_live_reads() -> None:
    target = square()
    captured = point([target.node.read_box("anchor", 3, captured=True), 0, 0])
    for build in (lambda p: p.set_points_as_corners([ORIGIN, captured, UP]),
                  lambda p: p.set_points_as_corners([ORIGIN, RIGHT, UP]).shift(UP).add_line_to(captured)):
        p = VMobject(expression_points=True)
        with pytest.raises(TypeError, match="captured") as e:
            build(p)
        assert "clip" in str(e.value) and "live" in str(e.value)


# -- end to end ------------------------------------------------------------------------------

def test_a_circle_of_a_tweened_trackers_radius_builds_and_evaluates(pld_ir) -> None:
    # The reference at radius r is the tracked circle's own points evaluated in Python
    # at r (constant leaves): the evaluator draws what the SDK's expressions mean.
    def make(r) -> TL.Scene:
        s = TL.Scene(fps=30)
        t = ValueTracker(1.0, key="t")
        c = circle(t.value, key=None if r is not None else "c")
        if r is not None:
            c = VMobject(expression_points=True, key="c")._set_points(at(c.points, radius(r)))
        s.add(t, c)
        s.timeline = TL.Sequential(TL.Wait(0.2), t.animate(run_time=1).set_value(2.0), TL.Wait(0.2))
        return s

    def keys(scene, name: str) -> list[str]:
        p = pld_ir.build(scene, name)
        assert p.returncode == 0, p.stderr
        out = subprocess.run([pld_ir.exe, "keys", str(pld_ir.tmp / f"{name}.pldn")], capture_output=True, text=True)
        assert out.returncode == 0, out.stderr
        return [json.loads(line)["frame_key"] for line in out.stdout.splitlines()]

    moving, at_1, at_2 = keys(make(None), "moving"), keys(make(1.0), "at1"), keys(make(2.0), "at2")
    assert moving[0] == at_1[0] and moving[-1] == at_2[-1]
    assert len(set(moving)) > 20


# -- review findings (af9de5dc..7d0726c8), each as it was met ---------------------------------

def test_the_structure_is_decided_without_moving_a_point() -> None:
    # Manim considers these ends equal (within 1e-5 of 1e6), so the path is closed; an
    # expression map keeps the decision and leaves every coordinate where it was.
    p = VMobject(expression_points=True).set_points_as_corners([(1e6, 0, 0), (1000001, 2, 0), (1000005, 0, 0)])
    assert p.is_closed()
    p.stretch(R, 1, about_point=ORIGIN)
    assert p.is_closed() and list(p.node.verbs) == [V.MoveTo] + [V.CubicTo] * 2
    assert p.points[-1][0] == 1000005.0 and p.points[0][0] == 1e6
    # a circle scaled by an expression: its seam differs by 1e-16 times the radius
    c = circle(R)
    assert c.is_closed() and c.points[-1][1] is not c.points[0][1]


def test_an_expression_map_about_the_origin_leaves_no_zero_product_in_the_translation() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT]).scale(ValueTracker(2.0).value,
                                                                                    about_point=ORIGIN)
    assert tuple(p.node.translation) == (0.0, 0.0, 0.0)
    assert float(p.get_start()[0]) == 0.0


def test_a_refused_append_leaves_the_path_as_it_was() -> None:
    captured = ValueTracker(1.0).node.read("value", 0, captured=True)
    p = VMobject(expression_points=True).start_new_path(RIGHT)
    with pytest.raises(TypeError, match="captured"):
        p.add_points_as_corners([(captured, 0, 0)])
    assert np.array_equal(p.points, [RIGHT]) and p.has_new_path_started()
    q = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT])
    q.node.scale = (2.0, 1.0, 1.0)  # a node transform, folded only by an edit that is made
    with pytest.raises(TypeError, match="captured"):
        q.add_points_as_corners([(captured, 0, 0)])
    assert tuple(q.node.scale) == (2.0, 1.0, 1.0)


def test_a_refused_appended_path_leaves_the_path_as_it_was() -> None:
    q = VMobject().start_new_path(RIGHT)
    with pytest.raises(TypeError, match="expression_points=True"):
        q.append_vectorized_mobject(circle(R))
    assert np.array_equal(q.points, [RIGHT])


def test_a_layout_items_points_are_admitted_and_keep_their_structure() -> None:
    p = circle(1.0)
    Flex(p.node)  # an item of a layout container: its node keeps its offset from the slot
    assert p._in_layout()
    with pytest.raises(TypeError, match="captured"):
        p.stretch(ValueTracker(2.0).node.read("value", 0, captured=True), 0, about_point=ORIGIN)
    p.scale(ValueTracker(2.0).value, about_point=ORIGIN)
    assert list(p.node.verbs) == [V.MoveTo] + [V.CubicTo] * 8 and p.is_closed()


def test_the_center_of_mass_reduces_to_an_expression() -> None:
    c = circle(R).shift(point([R, 0, 0]))
    for r in (0.5, 2.0):
        ref = circle(r, expression_points=False).shift(RIGHT * r)
        assert np.allclose(at(c.get_center_of_mass(), radius(r)), ref.get_center_of_mass())


def test_an_extremum_of_given_points_reduces_to_an_expression() -> None:
    c = circle(R).shift(point([R, 0, 0]))
    for r in (0.5, 2.0):
        ref = circle(r, expression_points=False).shift(RIGHT * r)
        for key in (-1, 0, 1):
            assert ev(c.get_extremum_along_dim(c.points, 0, key), radius(r)) == pytest.approx(
                ref.get_extremum_along_dim(ref.points, 0, key))


def bent(*, exprs: bool) -> VMobject:
    """A path from the origin to RIGHT through a point off the plane."""
    return VMobject(expression_points=exprs).set_points_as_corners([ORIGIN, (0.5, 0, 1), RIGHT])


def test_put_start_and_end_on_takes_an_expression_in_a_plain_tuple() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT]).put_start_and_end_on((0, 0, 0),
                                                                                                    (R, 1, 0))
    for r in (0.5, 2.0):
        ref = VMobject().set_points_as_corners([ORIGIN, RIGHT]).put_start_and_end_on(ORIGIN, (r, 1, 0))
        assert np.allclose(at(p.points, radius(r)), ref.points)


def test_put_start_and_end_on_with_numbers_in_an_object_array_turns_in_3d() -> None:
    q = bent(exprs=True).put_start_and_end_on(np.array([0, 0, 0], dtype=object), np.array([0, 0, 1], dtype=object))
    assert np.allclose(np.asarray(q.points, dtype=float), bent(exprs=False).put_start_and_end_on(ORIGIN, OUT).points)


def test_put_start_and_end_on_scales_the_interior_depth() -> None:
    p = bent(exprs=True).put_start_and_end_on(ORIGIN, point([R, 0, 0]))
    for r in (0.5, 2.0):
        assert np.allclose(at(p.points, radius(r)), bent(exprs=False).put_start_and_end_on(ORIGIN, (r, 0, 0)).points)


def test_put_start_and_end_on_two_ends_at_one_symbolic_height_are_level() -> None:
    line = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT])
    s = line.put_start_and_end_on(point([0, 0, R]), point([1, 0, R]))
    for r in (0.5, 2.0):
        ref = VMobject().set_points_as_corners([ORIGIN, RIGHT]).put_start_and_end_on((0, 0, r), (1, 0, r))
        assert np.allclose(at(s.points, radius(r)), ref.points)


def test_put_start_and_end_on_with_an_expression_scales_through_the_class_scale() -> None:
    # Manim's is `self.scale`, then `self.rotate`: a subclass's scale (an arrow keeping its
    # tips) runs with an expression end as with a number.
    seen = []

    class Sized(VMobject):
        def scale(self, factor, **kwargs):
            seen.append(factor)
            return super().scale(factor, **kwargs)

    p = Sized(expression_points=True).set_points_as_corners([ORIGIN, RIGHT]).put_start_and_end_on(ORIGIN, (R, R, 0))
    assert len(seen) == 1 and is_expr(seen[0])
    for r in (0.5, 2.0):
        ref = VMobject().set_points_as_corners([ORIGIN, RIGHT]).put_start_and_end_on(ORIGIN, (r, r, 0))
        assert np.allclose(at(p.points, radius(r)), ref.points)


def test_put_start_and_end_on_to_an_end_that_meets_the_start_collapses_without_nan() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UR]).put_start_and_end_on(
        ORIGIN, (R, 0, 0))
    got = at(p.points, radius(0.0))
    assert np.all(np.isfinite(got)) and np.allclose(got, 0.0)


def test_put_start_and_end_on_from_a_path_whose_ends_meet_at_a_value_stays_finite() -> None:
    # The path's own vector is (R - 1, 0): 0 at R = 1, where Manim returns early.
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, (R - 1.0, 0, 0)])
    p.put_start_and_end_on(ORIGIN, RIGHT)
    got = at(p.points, radius(1.0))
    assert np.all(np.isfinite(got))
    ref = VMobject().set_points_as_corners([ORIGIN, (1.0, 0, 0)]).put_start_and_end_on(ORIGIN, RIGHT)
    assert np.allclose(at(p.points, radius(2.0)), ref.points)


def test_next_to_takes_an_expression_buff() -> None:
    a = VMobject().set_points_as_corners([ORIGIN, RIGHT, UR])
    b = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UR]).next_to(a, RIGHT, buff=R)
    for r in (0.25, 1.0):
        ref = VMobject().set_points_as_corners([ORIGIN, RIGHT, UR]).next_to(a, RIGHT, buff=r)
        assert np.allclose(at(b.points, radius(r)), ref.points)


def test_curves_as_submobjects_of_an_expression_path_are_expression_paths() -> None:
    parts = CurvesAsSubmobjects(circle(R))
    assert len(parts.submobjects) == 8 and all(isinstance(m.node, ExprPath) for m in parts.submobjects)


def test_a_curve_function_keeps_its_end_points_objects() -> None:
    c = circle(R)
    p0, p1 = c.get_nth_curve_function(0)(0), c.get_nth_curve_function(0)(1)

    def same(p, q) -> bool:  # one object per expression component, equal numbers otherwise
        return all((a is b) if isinstance(b, X.Expr) else (not isinstance(a, X.Expr) and a == b)
                   for a, b in zip(p, q, strict=True))

    assert isinstance(p0, Vector) and same(p0, c.points[0]) and same(p1, c.points[3])
    assert any(isinstance(v, X.Expr) for v in list(p0) + list(p1))


def test_point_comparisons_take_sequences_of_expressions() -> None:
    p = VMobject(expression_points=True)
    assert p.consider_points_equals([R, 0, 0], (R, 0.0, 0)) and not p.consider_points_equals([R, 0, 0], [abs(R), 0, 0])
    assert p.consider_points_equals_2d([R, 1, 5], (R, 1, 0))
    rows = [[0, 0, 0], [R, 1, 0], [R, 2, 0], [R, 0, 0], [R, 0, 0], [1, 1, 0], [1, 2, 0], [0, 0, 0]]
    assert len(p.get_subpaths_from_points(rows)) == 1


def test_a_deep_scale_factor_is_formatted_only_on_refusal_and_bounded() -> None:
    e = R
    for _ in range(3000):  # deeper than Python's recursion limit as a tree
        e = e * 1.0001 + 0.5
    VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP]).scale(e, about_point=ORIGIN)
    with pytest.raises(TypeError, match="expression_points=True") as refused:
        square().scale(e)
    assert len(str(refused.value)) < 1500


# -- review round 2 (f0e3ca1f): the joins are carried, never inferred from arithmetic -----------

def test_independently_written_expressions_join_by_identity_only() -> None:
    # equal coefficients up to Manim's tolerance, yet five units apart at R = 1
    p = VMobject(expression_points=True).set_points_as_corners(
        [point([R * 1e6 - 1e6, 0, 0]), UP * 5, point([R * 1e6 - 999995, 0, 0])])
    assert not p.is_closed()
    # equal by exact algebra, not in f64
    q = VMobject(expression_points=True).set_points_as_corners(
        [point([(R + 2.0 ** 54) - 2.0 ** 54, 0, 0]), UP, point([R, 0, 0])])
    assert not q.is_closed()


def test_a_shared_doubling_is_compared_in_constant_time() -> None:
    import time

    v = R
    for _ in range(24):
        v = v + v
    start = time.perf_counter()
    p = VMobject(expression_points=True).set_points_as_corners([point([v, 0, 0]), UP, point([v * 1.5, 0, 0])])
    assert not p.is_closed() and time.perf_counter() - start < 1.0


def test_a_circle_stays_closed_through_many_expression_scales_and_a_reversal() -> None:
    c = circle(1.0)
    for _ in range(40):
        c.scale(R, about_point=ORIGIN)
    assert list(c.node.verbs) == [V.MoveTo] + [V.CubicTo] * 8 and c.is_closed()
    c.shift(RIGHT).reverse_points()
    assert list(c.node.verbs) == [V.MoveTo] + [V.CubicTo] * 8 and c.is_closed()
    c.make_smooth()  # smoothed as closed (`_alias_closed`): the constant circle's handles at the seam
    assert list(c.node.verbs) == [V.MoveTo] + [V.CubicTo] * 8 and c.is_closed()
    ref = circle(1.0, expression_points=False).shift(RIGHT).reverse_points().make_smooth()
    assert np.allclose(at(c.points, radius(1.0)), ref.points, atol=1e-12)


def test_a_refused_layout_edit_leaves_the_node_as_it_was() -> None:
    p = circle(1.0)
    Flex(p.node)
    p.node.scale = (2.0, 1.0, 1.0)
    before = tuple(p.node.scale), tuple(p.node.points), np.array(p._pts)
    with pytest.raises(TypeError, match="captured"):
        p.stretch(ValueTracker(2.0).node.read("value", 0, captured=True), 0, about_point=ORIGIN)
    assert tuple(p.node.scale) == before[0] and tuple(p.node.points) == before[1]
    assert np.array_equal(p._pts, before[2])


def test_a_captured_operand_is_refused_before_a_zero_coordinate_hides_it() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, UP])
    with pytest.raises(TypeError, match="captured"):
        p.stretch(ValueTracker(2.0).node.read("value", 0, captured=True), 0, about_point=RIGHT)
    assert tuple(p.node.translation) == (0.0, 0.0, 0.0)


# -- review round 3 (c9a83a1c): each reader decides from the points as they are ----------------

def _both(build):
    """`build(VMobject)` on an expression path and on a constant one."""
    return build(lambda: VMobject(expression_points=True)), build(lambda: VMobject())


@pytest.mark.parametrize("build", [
    # a near seam (5 apart at 1e6, within Manim's 1e-5) opened by a shift toward the origin
    lambda mk: mk().set_points_as_corners([(1e6, 0, 0), (1000001, 2, 0), (1000005, 0, 0)]).shift((-1e6, 0, 0)),
    # two curves meeting in the plane but 2 apart in z, turned about y
    lambda mk: (lambda p: (p.add_cubic_bezier_curve(ORIGIN, UP, UP, RIGHT),
                           p.add_cubic_bezier_curve((1, 0, 2), UP, UP, (2, 0, 2)),
                           p.scale(1, about_point=ORIGIN), p.rotate(math.pi / 2, UP, about_point=ORIGIN))[-1])(mk()),
    # a new path's lone start is no join
    lambda mk: mk().set_points_as_corners([ORIGIN, RIGHT]).start_new_path(ORIGIN).scale(1, about_point=ORIGIN),
    # the smoother keeps Manim's own closure predicate
    lambda mk: mk().set_points_as_corners([(-1, 0, 0), UP, RIGHT, (-1, 0, 0)]).scale(1, about_point=ORIGIN)
    .make_smooth(),
], ids=["shifted_near_seam", "z_apart", "pending_start", "smoothing"])
def test_numbers_are_decided_afresh_as_on_a_constant_path(build) -> None:
    e, c = _both(build)
    assert list(e.node.verbs) == list(c.node.verbs)
    assert len(e.get_subpaths()) == len(c.get_subpaths())
    assert np.allclose(np.asarray(e.points, dtype=float), c.points)


@pytest.mark.parametrize("edit", [
    lambda c: c.reverse_direction(),
    lambda c: c.repeat(1),
    lambda c: c.scale_handle_to_anchor_distances(1),
    lambda c: c.insert_n_curves(1),
    lambda c: c.get_subcurve(0, 1),
    lambda c: c.start_new_path(UP * 3).add_line_to(UP * 4) or c,
], ids=["reverse_direction", "repeat", "scale_handles", "insert_n_curves", "get_subcurve", "append_subpath"])
def test_a_circle_of_an_expression_radius_stays_closed_where_its_anchors_stay(edit) -> None:
    out = edit(circle(R))
    verbs = list(out.node.verbs)
    end = verbs.index(V.MoveTo, 1) if V.MoveTo in verbs[1:] else len(verbs)
    assert verbs[0] == V.MoveTo and set(verbs[1:end]) == {V.CubicTo} and end >= 9  # the circle's subpath, whole
    first = out.get_subpaths()[0]
    assert first[-1][1] is not first[0][1]  # the seam is two expressions, known as one
    assert out.consider_points_equals(first[0], first[-1])  # the circle's subpath, closed


def test_is_closed_keeps_its_ends_through_an_expression_map_where_no_subpath_has_them_both() -> None:
    # Manim's `is_closed` compares the first and the last point; here they are 1e-13 apart
    # (float noise, within `NOISE_FLOOR`) and in two subpaths (2 apart in z), so the ends'
    # alias is the path's own pair to learn.
    def build(mk):
        p = mk()
        p.add_cubic_bezier_curve((1, 1, 0), UP, UP, (2, 0, 0))
        p.add_cubic_bezier_curve((2, 0, 2), UP, UP, (1 + 1e-13, 1, 0))
        return p
    e, c = _both(build)
    e.scale(R, about_point=ORIGIN)
    assert len(e.get_subpaths()) == 2 and e.points[-1][0] is not e.points[0][0]
    assert e.is_closed() and c.scale(1.0, about_point=ORIGIN).is_closed()


def test_put_start_and_end_on_refuses_a_captured_end_before_moving_anything() -> None:
    captured = ValueTracker(1.0).node.read("value", 0, captured=True)
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT])
    before = np.array(p.points)
    with pytest.raises(TypeError, match="captured"):
        p.put_start_and_end_on(point([0, 0, captured]), point([2, 1, captured]))
    assert np.array_equal(p.points, before) and tuple(p.node.translation) == (0.0, 0.0, 0.0)


def test_a_refused_transform_writes_no_style() -> None:
    captured = ValueTracker(1.0).node.read("value", 0, captured=True)
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP])
    sheen, width, before = np.array(p.sheen_direction), p.get_stroke_width(), np.array(p.points)
    with pytest.raises(TypeError, match="captured"):
        p.rotate(0.4, about_point=point([captured, 0, 0]))
    with pytest.raises(TypeError, match="captured"):
        p.scale(captured, scale_stroke=True)
    assert np.array_equal(p.sheen_direction, sheen) and p.get_stroke_width() == width
    assert np.array_equal(p.points, before)
    p.scale(ValueTracker(2.0).value, scale_stroke=True)  # a live factor scales the stroke too
    assert isinstance(p.get_stroke_width(), X.Expr)


# -- review round 4 (9712fbd5) ----------------------------------------------------------------

def test_an_appended_circle_drawn_through_an_owner_stays_closed() -> None:
    c = circle(R)
    InWorld(c).shift(2 * UP)  # appending bakes the owner's transform into the points
    d = VMobject(expression_points=True)
    d.append_vectorized_mobject(c)
    assert list(d.node.verbs) == [V.MoveTo] + [V.CubicTo] * 8 and d.is_closed()


def test_close_path_agrees_with_is_closed_under_a_node_translation_set_directly() -> None:
    c = circle(R)
    c.node.translation = (0.0, 2.0, 0.0)
    assert c.is_closed()
    c.close_path()  # closed already: no line is added
    assert list(c.node.verbs) == [V.MoveTo] + [V.CubicTo] * 8


def test_the_smoother_keeps_its_own_closure_predicate_through_an_expression_scale() -> None:
    # ends 5e-7 apart: the same for the verbs (1e-6), not for Manim's smoother (1e-8 + 1e-5 a)
    corners = [ORIGIN, UP, RIGHT, (5e-7, 0, 0)]
    e = VMobject(expression_points=True).set_points_as_corners(corners).scale(R, about_point=ORIGIN).make_smooth()
    ref = VMobject().set_points_as_corners(corners).scale(1.0, about_point=ORIGIN).make_smooth()
    assert np.allclose(at(e.points, radius(1.0)), ref.points)


def test_new_points_give_the_same_verbs_on_a_reused_path_and_a_fresh_one() -> None:
    points = circle(R).points  # equal expressions are one object: the same values as below
    reused = circle(R)
    assert reused.is_closed()  # by the seam's alias
    reused._set_points(points)
    fresh = VMobject(expression_points=True)._set_points(points)
    assert list(reused.node.verbs) == list(fresh.node.verbs)
    assert not reused.is_closed() and not fresh.is_closed()  # new points drop the alias


# -- review of the Close removal (a276ce1e): closure reads with no Close to lean on -------------
# Each is the pinned Manim's answer (0.20.1, the numbers of `_seam_paths` on a constant path).

def _cubic(p, start, h1, h2, end):
    return p.start_new_path(start).add_cubic_bezier_curve_to(h1, h2, end)


def test_close_path_reads_numeric_ends_where_the_node_places_them() -> None:
    # Ends 5e-7 apart, 5e-5 once the node's scale of 100 takes them to the scene: open there,
    # so `close_path` adds the line Manim adds (a fourth curve) and the engine strokes it.
    corners = [ORIGIN, 0.02 * UP, 0.02 * RIGHT, (5e-7, 0, 0)]
    for p in (VMobject(expression_points=True), VMobject()):
        p.set_points_as_corners(corners)
        p.node.scale = (100.0, 100.0, 1.0)
        assert not p.is_closed()
        p.close_path()
        assert len(p.points) == 16 and p.is_closed()


def test_a_node_scale_of_a_runtime_input_leaves_closure_on_the_own_points() -> None:
    # the transform cannot place a number at build: the ends are compared as the path holds them
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN])
    p.node.scale = (R, R, 1.0)
    assert p.is_closed()
    p.close_path()  # closed already: no line, and nothing read as a number
    assert list(p.node.verbs) == [V.MoveTo] + [V.CubicTo] * 3


def test_close_path_draws_back_to_the_start_of_the_last_subpath_where_the_node_places_it() -> None:
    # Two curves meeting 5e-7 apart in the path's own units, 5e-5 once the node's scale of 100
    # places them: two subpaths there, so the line ends on the second's start (Manim's x = 2.00005).
    for p in (VMobject(expression_points=True), VMobject()):
        _cubic(p, (0, 0, 0), (0, 0.01, 0), (0.02, 0.02, 0), (0.02, 0.01, 0))
        _cubic(p, (0.0200005, 0.01, 0), (0.01, -0.01, 0), (0, 0.005, 0), (0.0000005, 0, 0))
        p.node.scale = (100.0, 100.0, 1.0)
        assert len(p.get_subpaths()) == 2 and not p.is_closed()
        p.close_path()
        assert len(p.points) == 12 and np.allclose(np.asarray(p.points[-1], dtype=float), (2.00005, 1, 0))


def test_an_append_joins_at_the_last_curves_end_through_an_expression_map() -> None:
    # Two curves apart, the second ending within 1e-13 (float noise) of the first's start,
    # then a new path started elsewhere: the append drops that start and joins at the second
    # curve's end.
    def build(mk):
        p = mk()
        _cubic(p, (1, 1, 0), UP, UP, (2, 0, 0))
        _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), (1 + 1e-13, 1, 0))
        return p.start_new_path((7, 7, 0))
    e, c = _both(build)
    e.scale(R, about_point=ORIGIN)
    c.scale(1.0, about_point=ORIGIN)
    for p, mk in ((e, lambda: VMobject(expression_points=True)), (c, VMobject)):
        other = mk().start_new_path(p.points[0]).add_line_to((3, 3, 0))
        p.append_vectorized_mobject(other)
        assert len(p.points) == 12 and len(p.get_subpaths()) == 2  # Manim's: the line continues the curve
        assert list(p.node.verbs) == [V.MoveTo, V.CubicTo, V.MoveTo, V.CubicTo, V.CubicTo]


def test_is_closed_reads_a_pending_start_as_the_last_point() -> None:
    # a planar loop split in z, a curve apart, then a new path started at the loop's end
    def build(mk):
        p = mk()
        _cubic(p, (1, 1, 0), UP, UP, (2, 0, 0))
        _cubic(p, (2, 0, 2), UP, UP, (1 + 1e-13, 1, 0))
        _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), (6, 5, 0))
        return p.start_new_path((1 + 1e-13, 1, 0))
    e, c = _both(build)
    e.scale(R, about_point=ORIGIN)
    assert len(e.points) == len(c.points) == 13 and e.points[-1][0] is not e.points[0][0]
    assert e.is_closed() and c.scale(1.0, about_point=ORIGIN).is_closed()

    # no subpath ends near the start: the pending start is the only point paired with it
    def lone(mk):
        p = mk()
        _cubic(p, (1, 1, 0), UP, UP, (2, 0, 0))
        _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), (6, 5, 0))
        return p.start_new_path((1 + 1e-13, 1, 0))
    e, c = _both(lone)
    e.scale(R, about_point=ORIGIN)
    assert len(e.points) == len(c.points) == 9
    assert e.is_closed() and c.scale(1.0, about_point=ORIGIN).is_closed()


def test_a_subcurve_reads_the_planar_seam_of_the_path_it_was_cut_from() -> None:
    # a curve apart, then two that meet in the plane (2 apart in z) and come back within
    # 1e-13 (float noise)
    def build(mk):
        p = mk()
        _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), (6, 5, 0))
        _cubic(p, (1, 1, 0), UP, UP, (2, 0, 0))
        return _cubic(p, (2, 0, 2), UP, UP, (1 + 1e-13, 1, 0))
    e, c = _both(build)
    e.scale(R, about_point=ORIGIN)
    for p in (e, c):
        s = p.get_subcurve(1 / 3, 1)
        assert s.is_closed()
        s.close_path()  # closed already: Manim keeps its two curves
        assert len(s.points) == 8


# -- review of the fix round (a7f1a7fd): a closure read answers once, at build ----------------
# It says "closed" only where that holds whatever the map does later: ends one object, or
# numbers no more than `NOISE_FLOOR` apart, stay one under any map; ends only within
# Manim's tolerance are one only under a constant map, where they are decided as numbers
# at the mapped points; under a map that varies they read as an open path's. Each
# expected read is the pinned Manim's (0.20.1) on the same numbers.

def _seam(mk, gap: float):
    """Two curves, the second starting `gap` from the first's end (in y, at 0) and ending
    `gap` from the first's start (in x, at 0), where Manim's tolerance is its 1e-6."""
    p = mk()
    _cubic(p, (0, 1, 0), (0, 2, 0), (1, 1, 0), (1, 0, 0))
    return _cubic(p, (1, gap, 0), (2, 1, 0), (1, 2, 0), (gap, 1, 0))


def _reads(p) -> tuple:
    """Every closure read, each on its own copy: is_closed, the number of subpaths, the
    points close_path adds, and the subpaths after appending a line from the first point."""
    closing, appended = p.copy(), p.copy()
    closing.close_path()
    other = VMobject(expression_points=True).start_new_path(appended.points[0]).add_line_to((3, 3, 0))
    appended.append_vectorized_mobject(other)
    return (p.is_closed(), len(p.get_subpaths()), len(closing.points) - len(p.points),
            len(appended.get_subpaths()))


_OPEN, _CLOSED = (False, 2, 4, 3), (True, 1, 0, 1)
_VARYING = {
    "runtime_input": lambda p: p.scale(R, about_point=ORIGIN),
    "time": lambda p: p.scale(1.0 + 0.5 * X.time(), about_point=ORIGIN),
    "tracker": lambda p: p.scale(ValueTracker(1.0).value, about_point=ORIGIN),
}


@pytest.mark.parametrize("gap", [0.0, 1e-13, 1e-12], ids=["equal", "noise", "floor"])
@pytest.mark.parametrize("varying", sorted(_VARYING))
def test_ends_one_up_to_the_noise_floor_read_closed_under_any_map(varying, gap) -> None:
    p = _VARYING[varying](_seam(lambda: VMobject(expression_points=True), gap))
    assert _reads(p) == _CLOSED


@pytest.mark.parametrize("gap", [2e-12, 1e-9, 5e-7], ids=["past_floor", "1e-9", "5e-7"])
@pytest.mark.parametrize("varying", sorted(_VARYING))
def test_ends_only_within_tolerance_read_open_under_a_map_that_varies(varying, gap) -> None:
    assert _reads(_seam(VMobject, gap)) == _CLOSED  # within Manim's tolerance where they stand
    p = _VARYING[varying](_seam(lambda: VMobject(expression_points=True), gap))
    assert _reads(p) == _OPEN


@pytest.mark.parametrize("gap, manim", [(5e-9, _CLOSED), (5e-8, _OPEN), (5e-7, _OPEN)],
                         ids=["inside", "outside", "review"])
@pytest.mark.parametrize("how", ["scale", "node_scale"])
def test_under_a_constant_map_the_ends_are_read_where_it_lands_them(how, gap, manim) -> None:
    # A factor of 100 as constant arithmetic lands the gap at 100 gap: inside Manim's 1e-6
    # or outside it. The review's row: 5e-7 apart under a node scale of const(50) + const(50).
    factor = X.const(50.0) + X.const(50.0)
    p = _seam(lambda: VMobject(expression_points=True), gap)
    if how == "scale":
        p.scale(factor, about_point=ORIGIN)
    else:
        p.node.scale = (factor, factor, 1.0)
    assert _reads(p) == manim
    assert _reads(_seam(VMobject, gap).scale(100.0, about_point=ORIGIN)) == manim


def test_an_approximate_last_curve_end_is_no_alias_under_a_runtime_scale() -> None:
    # The re-read's repro: the second curve ends 7e-7 from the first's start (2.1e-6 at R = 3,
    # outside Manim's tolerance); the append of a cubic from the first start to the second
    # end makes three subpaths, open.
    p = VMobject(expression_points=True)
    _cubic(p, ORIGIN, UP, UR, RIGHT)
    _cubic(p, (5, 5, 0), (5, 6, 0), (6, 6, 0), (7e-7, 0, 0))
    p.start_new_path((9, 9, 0)).scale(R, about_point=ORIGIN)
    first, second_end = p.points[0], p.get_subpaths()[1][-1]
    other = VMobject(expression_points=True)
    other.add_cubic_bezier_curve(first, UP, UP, second_end)
    p.append_vectorized_mobject(other)
    assert len(p.get_subpaths()) == 3 and not p.is_closed()


_SHAPES = {  # the pinned Manim's reads at radii 1e-3, 1 and 1e3 alike (but see the dashed circle)
    "circle": (lambda r: G.Circle(radius=r), _CLOSED),
    "arc_whole": (lambda r: G.Arc(radius=r, start_angle=0.3, angle=TAU), _CLOSED),
    "annulus": (lambda r: G.Annulus(inner_radius=r / 2, outer_radius=r), _OPEN),  # its two rings
    # a source-path contract, not Manim parity: Manim's DashedVMobject holds no points of its
    # own (its is_closed raises); here the path keeps its source circle's points and closure
    "dashed_circle": (lambda r: G.DashedVMobject(G.Circle(radius=r)), _CLOSED),
}
_RADII = {"tracker": lambda: ValueTracker(1.0).value, "runtime_input": lambda: R}


@pytest.mark.parametrize("varying", sorted(_RADII))
@pytest.mark.parametrize("shape", sorted(_SHAPES))
def test_a_round_shape_of_a_varying_radius_reads_as_manims_at_every_constant_radius(shape, varying) -> None:
    # Manim's own seam is float noise (2.4e-16 of the radius), under the floor: the reads hold
    # whatever the radius becomes, as they do in Manim from 1e-3 to 1e3.
    build, manim = _SHAPES[shape]
    e = build(_RADII[varying]())
    assert e.expression_points and _reads(e) == manim
    assert all(e.consider_points_equals(s[0], s[-1]) for s in e.get_subpaths())
    smoothed = e.copy().make_smooth()
    for r in (1e-3, 1.0, 1e3):
        c = build(r)
        assert _reads(c) == manim
        ref = c.copy().make_smooth().points
        np.testing.assert_allclose(at(smoothed.points, radius(r)), ref, rtol=0, atol=1e-12 * r)


# -- the fourth read (bfbcf464..cd737d94), each as it was met; parked work (C3 cut the head) ----

def test_a_full_arc_from_a_negative_start_smooths_as_manims_open_solver() -> None:
    # Manim's smoother tests closure with a signed tolerance at the start anchor: from a start
    # with x < 0 it takes the open-curve solver though `is_closed` is true.
    e = G.Arc(radius=R, start_angle=2.0, angle=TAU).make_smooth()
    assert np.allclose(at(e.points[1], radius(1.0)), (-0.627665, 0.743801, 0), atol=1e-6)


def test_a_node_scale_that_varies_reads_numeric_ends_by_the_floor() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP, (5e-7, 0, 0)])
    p.node.scale = (R, R, 1.0)  # 1.5e-6 apart at R = 3: Manim reads it open there
    assert not p.is_closed()


def test_a_translation_that_varies_reads_numeric_ends_by_the_floor() -> None:
    # 2e-5 apart near x = 3 (inside Manim's relative tolerance), near x = 0 at R = 3 (outside)
    p = VMobject(expression_points=True).set_points_as_corners([(3, 0, 0), (3, 1, 0), (3 + 2e-5, 0, 0)])
    p.shift(point([-R, 0, 0]))
    assert not p.is_closed()


def test_numeric_ends_a_varying_map_leaves_numeric_read_as_manim_at_every_value() -> None:
    # The fourth read's item 4: the stretch in x leaves both ends' x at 0 and their y apart by
    # 5e-7 whatever R is, and the pinned Manim reads that closed at R = 3, 1e6, -1 and 0.
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP, (0, 5e-7, 0)])
    p.stretch(R, 0, about_point=ORIGIN)
    assert p.is_closed()
    p.close_path()
    assert len(p.points) == 12


@pytest.mark.xfail(strict=True, reason="the unit arc's seam at start angle 1e5 is 4.3e-12 apart (forming the end "
                   "angle), past NOISE_FLOOR; the cure is a full turn's end made bit-equal to its start at "
                   "construction (geometry/arc.py, V4's lane), which pinned Manim keeps at 32 points")
def test_a_full_arc_from_a_large_start_angle_reads_closed() -> None:
    e = G.Arc(radius=R, start_angle=100000.0, angle=TAU)
    assert e.is_closed()
    e.close_path()
    assert len(e.points) == 32


# -- review round 5 (b93a8e60) ----------------------------------------------------------------

def test_a_constant_circle_drawn_through_an_expression_owner_stays_closed_when_appended() -> None:
    src = circle(1.0, expression_points=False)
    InWorld(src).shift(point([0, R, 0]))
    d = VMobject(expression_points=True)
    d.append_vectorized_mobject(src)
    assert list(d.node.verbs) == [V.MoveTo] + [V.CubicTo] * 8 and d.is_closed()


def test_a_constant_path_reads_its_closure_through_its_node() -> None:
    line = VMobject().set_points_as_corners([ORIGIN, RIGHT])
    line.node.scale = (0.0, 1.0, 1.0)  # its ends, as read, coincide
    assert line.is_closed()


def test_a_refused_append_writes_no_alias() -> None:
    d = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP])
    s = TL.Scene(fps=30)
    s.add(d)
    s.timeline = TL.Sequential(d.animate.shift(UP))
    closed, alias = d.is_closed(), d._alias
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        d.append_vectorized_mobject(circle(R))
    assert d._alias == alias and d.is_closed() == closed


# -- the merges' review (#101 over #84 and #93) -----------------------------------------------

@pytest.mark.parametrize("view", ["live", "animate"])
def test_a_point_replacement_on_a_view_is_refused_before_the_node_changes(view) -> None:
    p = circle(1.0)
    p.node.translation = (4.0, 7.0, 0.0)
    before = tuple(p.node.translation), p.node.points
    with pytest.raises((NotImplementedError, TypeError)):
        getattr(p, view).set_anchors_and_handles([ORIGIN], [(R, 0, 0)], [RIGHT], [UP])
    assert (tuple(p.node.translation), p.node.points) == before


def test_next_to_with_an_expression_buff_moves_no_depth() -> None:
    s = TL.Scene()
    r = s.core.runtime_input("buff", 0.5, min=0, max=1)
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN])
    p.next_to(ORIGIN, RIGHT, buff=r)
    assert all(not is_expr(c) and c == 0 for c in p.get_all_points()[:, 2])
    s.add(InWorld(p))
    s.to_wire()  # a horizontal move on an in-world plane: no depth to refuse


def test_the_off_plane_check_classifies_symbolic_depths_without_reading_them() -> None:
    def scene():
        s = TL.Scene()
        return s, s.core.runtime_input("depth", 1.0, min=0, max=2)

    s, r = scene()
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, (0, 1, r), ORIGIN])
    s.add(InWorld(p))
    with pytest.raises(ValueError, match="depth varies with an expression.*InWorld of its own"):
        s.to_wire()  # the plane's refusal with its rewrite, not a read of the runtime input
    s, r = scene()
    flat = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, (0, 1, r), ORIGIN])
    flat.node.scale = (1.0, 1.0, 0.0)  # the node flattens z: the points' depths draw nothing
    s.add(InWorld(flat))
    s.to_wire()


def test_a_shape_that_paints_its_path_with_an_expression_passes_it_to_its_members() -> None:
    class Glowing(VMobject):
        expression_points = True

        def generate_points(self) -> None:
            self.add(VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP]))
            self.node.fill_color = (R, 0.0, 0.0)

    g = Glowing()
    assert g[0].node.base("fill_color")[0] is R  # copied as stored, never evaluated


class _Counted:
    """Counts the calls of a function a module calls by name."""

    def __init__(self, fn):
        self.fn, self.calls = fn, 0

    def __call__(self, *args, **kwargs):
        self.calls += 1
        return self.fn(*args, **kwargs)


@pytest.mark.parametrize("exprs", [False, True], ids=["number path", "expression path"])
def test_the_plane_check_does_no_per_point_python_work_where_it_need_not(monkeypatch, exprs) -> None:
    from palladion.mobject import embed

    n = 10_000
    pts = np.zeros((n, 3))
    pts[:, 0] = np.linspace(0, 1, n)
    p = VMobject(expression_points=exprs).set_points_as_corners(pts)
    InWorld(p)
    fold, is_expr_ = _Counted(embed.fold), _Counted(embed.is_expr)
    monkeypatch.setattr(embed, "fold", fold)
    monkeypatch.setattr(embed, "is_expr", is_expr_)
    if not exprs:  # a float array goes to numpy whole
        embed.refuse_off_plane(p)
        assert fold.calls + is_expr_.calls < 50
    p.node.scale = (1.0, 1.0, 0.0)  # no depth reaches the plane: the depths are never collected
    monkeypatch.setattr(type(p), "_own_depths", lambda self: pytest.fail("collected the depths of a flattened path"))
    fold.calls = is_expr_.calls = 0
    embed.refuse_off_plane(p)
    assert fold.calls + is_expr_.calls < 50


@pytest.mark.parametrize("mask", [1, [0], [1, 0, 1]])
def test_next_to_broadcasts_its_coordinate_mask_as_manims_arithmetic(mask) -> None:
    a = square().next_to(ORIGIN, UR, buff=0.5, coor_mask=mask)
    full = square().next_to(ORIGIN, UR, buff=0.5)
    m = np.broadcast_to(np.asarray(mask), (3,))
    assert np.allclose(a.get_center(), square().get_center() + (full.get_center() - square().get_center()) * m)


def test_a_symbolic_paint_reaches_every_member_by_its_own_paint_rules() -> None:
    from palladion.mobject.style import STROKE_WIDTH_UNIT
    from palladion.theme.colors import BLUE, RED, srgb_to_linear
    from palladion.three_d import ParametricSurface

    class Lit(VMobject):
        expression_points = True

        def generate_points(self) -> None:
            self.add(ParametricSurface(lambda u, v: (u, v, 0)).set_fill(BLUE, opacity=1.0))
            self.add(VGroup(VMobject()))
            self.set_fill(RED, X.time(), family=False)

    lit = Lit(stroke_width=0)
    surface, group = lit[0], lit[1]
    assert np.allclose(surface.node.base("base_color"), srgb_to_linear(RED))
    assert repr(surface.node.base("opacity")) == repr(X.time())
    assert group.get_fill_color() == RED and repr(group.get_fill_opacity()) == repr(X.time())
    assert tuple(group[0].node.fill_color) == tuple(RED) and group[0].node.stroke_width == 0 * STROKE_WIDTH_UNIT

    class Varying(VMobject):
        expression_points = True

        def generate_points(self) -> None:
            self.add(VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UP]))
            self.add(ParametricSurface(lambda u, v: (u, v, 0)))
            self.node.fill_color = (R, 0.0, 0.0)

    with pytest.raises(NotImplementedError, match="ParametricSurface.*colour"):
        Varying()  # a surface's material holds a colour linear: an expression colour is refused, not skipped
