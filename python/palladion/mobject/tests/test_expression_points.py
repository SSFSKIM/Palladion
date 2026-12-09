"""A path whose control points are expressions (C3 AD6; V3's M5): the node is an
`ExprPath`, chosen at construction; the base state holds numbers and `Expr`s; the
structure (subpath splits, closes) is decided by equal numbers or by the same
expression object; reads reduce to expressions, and a read that needs a number raises
root I1's guard at the author's line."""

from __future__ import annotations

import json
import math
import subprocess

import numpy as np
import pytest

from palladion import expr as X
from palladion import timeline as TL
from palladion.core import ExprPath
from palladion.core import Path as CorePath
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import ValueTracker, Vector, VGroup, VMobject, point
from palladion.theme import DL, DOWN, DR, LEFT, ORIGIN, OUT, RIGHT, UL, UP, UR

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


def test_an_arc_of_a_trackers_radius_emits_cubics_closed_where_its_numbers_were_equal() -> None:
    t = ValueTracker(1.0)
    c = circle(t.value)
    n = c.node
    assert list(n.verbs) == [V.MoveTo] + [V.CubicTo] * 8 + [V.Close]
    assert len(n.points) == 2 * (1 + 3 * 8) and all(isinstance(x, X.Expr) for x in n.points)
    reads = {leaf.owner for x in n.points for leaf in X.leaves(x) if leaf.op == Op.Read}
    assert {(r.node, r.captured) for r in reads} == {(t.node, False)}
    for r in (0.5, 2.0):
        ref = circle(r, expression_points=False).node.points
        assert np.allclose([ev(x, radius(r)) for x in n.points], ref, atol=1e-12)


def test_a_constant_leaf_is_emitted_and_read_as_a_number() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UR, ORIGIN])
    n = p.node
    assert isinstance(n, ExprPath) and list(n.verbs) == [V.MoveTo] + [V.CubicTo] * 3 + [V.Close]
    assert all(x.op == Op.Const for x in n.points)
    ref = VMobject().set_points_as_corners([ORIGIN, RIGHT, UR, ORIGIN]).node.points
    assert [x.value for x in n.points] == list(ref)
    pts = p.points
    assert pts.dtype == object and pts.shape == (12, 3) and all(type(c) is float for c in pts.reshape(-1))
    assert p.width == 1.0 and p.height == 1.0 and np.array_equal(p.get_center(), (0.5, 0.5, 0))
    assert p.get_arc_length() == pytest.approx(2 + math.sqrt(2))  # numbers: a length is one


# -- structure, decided without evaluating -------------------------------------------------

def test_a_rectangle_around_a_live_target_closes_by_the_identity_of_its_corners() -> None:
    target = square().shift(RIGHT * 2)
    live = target.live
    buff = 0.25
    ul, ur = live.get_corner(UL) + buff * UL, live.get_corner(UR) + buff * UR
    dr, dl = live.get_corner(DR) + buff * DR, live.get_corner(DL) + buff * DL
    rect = VMobject(expression_points=True).set_points_as_corners([ul, ur, dr, dl, ul])
    n = rect.node
    assert list(n.verbs) == [V.MoveTo] + [V.CubicTo] * 4 + [V.Close]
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
    assert list(rect.node.verbs) == [V.MoveTo] + [V.CubicTo] * 4 + [V.Close]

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
    assert list(p.node.verbs) == [V.MoveTo] + [V.CubicTo] * 3 + [V.Close] and p.is_closed()

    q = VMobject(expression_points=True)
    q.add_cubic_bezier_curve(ORIGIN, UP, point([R, 1, 0]), point([R, 0, 0]))
    q.add_cubic_bezier_curve(point([R, 0, 0]), RIGHT, RIGHT, point([R * 2, 0, 0]))  # the same Expr: continues
    q.add_cubic_bezier_curve(point([R * 2, 0.0, 0]), DOWN, DOWN, ORIGIN)  # an equal Expr is the same object
    q.add_cubic_bezier_curve(point([R * 1.0 + R, 0.0, 0]), DOWN, DOWN, ORIGIN)  # another Expr: a new subpath
    assert list(q.node.verbs) == [V.MoveTo, V.CubicTo, V.CubicTo, V.CubicTo, V.Close, V.MoveTo, V.CubicTo]
    assert len(q.get_subpaths()) == 2


def test_close_path_closes_a_path_moved_by_an_expression() -> None:
    p = VMobject(expression_points=True).set_points_as_corners([point([R, 0, 0]), UP, RIGHT])
    p.shift(point([0, R, 0]))  # the translation, not the points
    p.close_path()
    assert list(p.node.verbs) == [V.MoveTo] + [V.CubicTo] * 3 + [V.Close]


# -- edits -----------------------------------------------------------------------------------

def test_an_expression_scale_and_stretch_map_the_points_by_object_arithmetic() -> None:
    p = square().copy()
    e = VMobject(expression_points=True).set_points_as_corners([ORIGIN, RIGHT, UR, UP, ORIGIN])
    e.stretch(R, 0).scale(R, about_point=ORIGIN).shift(RIGHT)
    assert list(e.node.verbs) == [V.MoveTo] + [V.CubicTo] * 4 + [V.Close]
    for r in (0.5, 2.0):
        ref = p.copy().stretch(r, 0).scale(r, about_point=ORIGIN).shift(RIGHT)
        assert np.allclose(at(e.points, radius(r)), ref.points)
        assert ev(e.width, radius(r)) == pytest.approx(r * r) and ev(e.height, radius(r)) == pytest.approx(r)
    t = ValueTracker(2.0)
    e.stretch(t.value, 1, about_edge=DOWN)  # a tracker's value, about an edge that is an expression
    assert e.node.points and list(e.node.verbs)[-1] == V.Close
    e.apply_matrix(np.array([[R, 0], [0, 1]], dtype=object))
    assert list(e.node.verbs)[-1] == V.Close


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
