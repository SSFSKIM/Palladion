"""Values and points (C3 AD3) and a path's base state with an expression translation
(Z4, settled before M2): reads are numbers for constants and expressions otherwise,
and a width over one handle's points stays a number however the handle was moved."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import Group, Vector, VGroup, VMobject, point
from palladion.theme import DOWN, ORIGIN, RIGHT, UP
from palladion.timeline import Scene

S = Scene()
R = S.core.runtime_input("slider", 0.0, min=-5, max=5)

_OPS = {Op.Add: lambda a, b: a + b, Op.Sub: lambda a, b: a - b, Op.Mul: lambda a, b: a * b,
        Op.Div: lambda a, b: a / b, Op.Neg: lambda a: -a, Op.Min: min, Op.Max: max, Op.Sin: math.sin,
        Op.Lt: lambda a, b: float(a < b), Op.Select: lambda c, t, f: t if c else f}


def ev(e, r: float) -> float:
    """`e` at runtime input value `r` (the ops these reads build)."""
    if not isinstance(e, X.Expr):
        return float(e)
    if e.op == Op.Const:
        return e.value
    if e.op == Op.RuntimeInput:
        return r
    return _OPS[e.op](*(ev(a, r) for a in e.args))


def at(p, r: float) -> np.ndarray:
    return np.array([ev(c, r) for c in p])


def square(side: float = 1.0) -> VMobject:
    return VMobject().set_points_as_corners([ORIGIN, RIGHT * side, (side, side, 0), UP * side, ORIGIN])


def test_a_constant_point_is_a_numpy_array_and_an_expression_point_a_vector() -> None:
    c = point([1, 2, 3])  # numpy's, with only an expression index guarded (Static)
    assert isinstance(c, np.ndarray) and not isinstance(c, Vector) and c.dtype == float
    v = point([R, 2, X.const(3.0)])
    assert isinstance(v, Vector) and v[1] == 2.0 and v[2] == 3.0  # constants stay numbers
    w = np.sin(v * 2 + (1, 0, 0))
    assert isinstance(w, Vector) and ev(w[0], 0.25) == pytest.approx(math.sin(1.5))
    assert w[1] == pytest.approx(math.sin(4.0))
    with pytest.raises(DiagnosticError) as e:
        float(v[0])
    assert e.value.code == "RUNTIME_INPUT_READ"


def test_a_shift_by_an_expression_moves_the_translation_and_reads_follow() -> None:
    sq = square()
    sq.shift(point([R, 0, 0]))
    assert sq.node.translation[0] is R and np.array_equal(sq._points[:, 0].min(), 0.0)
    c = sq.get_center()
    assert isinstance(c, Vector) and c[1] == 0.5 and ev(c[0], 2.0) == 2.5
    assert sq.width == 1.0 and sq.height == 1.0  # numbers: one translation cancels
    sq.shift(UP)  # a constant part folds into the points
    assert sq.get_bottom()[1] == 1.0 and sq.node.translation[1] == 0.0


def test_an_edit_about_an_expression_point_maps_the_translation() -> None:
    sq = square().shift(point([R, 0, 0]))
    sq.scale(2)  # about its centre, an expression
    assert sq.width == 2.0
    for r in (-1.0, 0.0, 3.0):
        assert np.allclose(at(sq.get_center(), r), (r + 0.5, 0.5, 0))
        assert np.allclose(at(sq.get_corner(DOWN + RIGHT * -1), r), (r - 0.5, -0.5, 0))
    sq.rotate(math.pi / 2, about_point=ORIGIN)
    for r in (-1.0, 2.0):
        assert np.allclose(at(sq.get_center(), r), (-0.5, r + 0.5, 0))


def test_a_group_of_differently_moved_members_reduces_with_min_and_max() -> None:
    a = square().shift(point([R, 0, 0]))
    b = square().shift(RIGHT * 3)
    g = VGroup(a, b)
    for r in (-4.0, 1.0, 5.0):
        lo, hi = min(r, 3.0), max(r + 1, 4.0)
        assert ev(g.width, r) == pytest.approx(hi - lo)
        assert at(g.get_center(), r)[0] == pytest.approx((lo + hi) / 2)
    b.next_to(a, RIGHT, buff=0.5)  # b now follows a's expression
    assert ev(b.get_left()[0], 1.5) == pytest.approx(3.0)
    assert VGroup(a, b).width == 2.5


def test_a_linear_part_that_is_an_expression_is_refused_naming_the_expression_path() -> None:
    sq = square()
    for edit in (lambda: sq.scale(R), lambda: sq.rotate(R), lambda: sq.stretch(R, 0)):
        with pytest.raises(TypeError, match="expression path"):
            edit()
    with pytest.raises(TypeError, match="expression path"):
        VMobject().set_points_as_corners([ORIGIN, point([R, 1, 0])])


def test_a_choice_that_needs_a_number_obeys_the_escape_rule() -> None:
    a = square().shift(point([X.time(), 0, 0]))
    b = square()
    with pytest.raises(DiagnosticError) as e:
        Group(a, b).sort()
    assert e.value.code == "TIME_VARYING_READ"
    with pytest.raises(DiagnosticError):
        float(a.get_center()[0])


def test_a_coordinate_mask_adds_no_expression() -> None:
    a = square().shift(point([R, R, 0]))
    b = square().move_to(a, coor_mask=np.array([1, 0, 0]))
    assert b.node.translation[0] is R and b.node.translation[1] == 0.0


def test_the_boundary_point_of_differently_moved_members_is_chosen_by_expression() -> None:
    a = square().shift(point([R, 0, 0]))
    b = square().shift(RIGHT * 3)
    p = VGroup(a, b).get_boundary_point(RIGHT)
    assert isinstance(p, Vector)
    for r in (-4.0, 1.0, 2.5, 5.0):
        moved = VGroup(square().shift(RIGHT * r), square().shift(RIGHT * 3))
        assert np.allclose(at(p, r), moved.get_boundary_point(RIGHT))
    assert np.allclose(VGroup(square(), square().shift(UP)).get_boundary_point(UP + RIGHT), (1, 2, 0))


def test_a_grid_of_cells_with_expression_sizes_is_placed_by_expression() -> None:
    def cells(shift):
        wide = VGroup(square().shift(shift), square())  # its width is max(r + 1, 1) - min(r, 0)
        return VGroup(wide, square(0.5), square(), square(2))

    grid = cells(point([R, 0, 0])).arrange_in_grid(2, 2, buff=0.25)
    for r in (-2.0, 0.5, 3.0):
        ref = cells(RIGHT * r).arrange_in_grid(2, 2, buff=0.25)
        for m, n in zip(grid.submobjects, ref.submobjects, strict=True):
            assert np.allclose(at(m.get_center(), r), n.get_center())


def test_a_point_on_a_moved_path_is_a_vector_at_every_proportion() -> None:
    sq = square().shift(point([R, 0, 0]))
    for alpha in (0.0, 0.3, 1.0):
        p = sq.point_from_proportion(alpha)
        assert isinstance(p, Vector) and isinstance(np.sin(p), Vector)
    assert np.allclose(at(sq.point_from_proportion(1.0), 2.0), (2, 0, 0))
    assert isinstance(sq.get_start(), Vector) and isinstance(sq.get_last_point(), Vector)


def test_reads_of_a_path_hand_out_copies() -> None:
    sq = square()
    before = sq.points.copy()
    for read in (sq.get_start_anchors, sq.get_end_anchors, sq.get_anchors, lambda: sq.get_subpaths()[0],
                 lambda: sq.get_nth_curve_points(0), lambda: sq.get_anchors_and_handles()[0], sq.get_all_points):
        got = read()
        if got.flags.writeable:
            got += 10.0
    assert np.array_equal(sq.points, before)
    with pytest.raises(ValueError):
        sq.points[0, 0] = 5.0


def test_the_nodes_transform_is_the_state_reads_observe_and_edits_start_from() -> None:
    sq = square()  # centred at (0.5, 0.5)
    sq.node.translation = (4.0, 0.0, 0.0)  # written on the node directly
    assert np.allclose(sq.get_center(), (4.5, 0.5, 0)) and sq.node.translation == (4.0, 0.0, 0.0)
    sq.node.translation = (2.0, 0.0, 0.0)
    assert np.allclose(sq.get_center(), (2.5, 0.5, 0))  # the read before changed nothing
    sq.node.angle = math.pi / 2
    assert np.allclose(sq.get_center(), (1.5, 0.5, 0)) and sq.node.angle == math.pi / 2
    sq.shift(UP)  # an edit folds the node's constant transform into the points first
    assert np.allclose(sq.get_center(), (1.5, 1.5, 0)) and sq.node.angle == 0.0
    assert sq.node.translation == (0.0, 0.0, 0.0) and np.allclose(sq.node.points.reshape(-1, 2)[0], (2, 1))
    twin = square()
    twin.node.translation = (4.0, 0.0, 0.0)
    twin.shift(UP)  # the same edit with no read in between
    other = square()
    other.node.translation = (4.0, 0.0, 0.0)
    other.get_center()
    other.shift(UP)
    assert np.array_equal(twin.points, other.points)


def test_no_public_read_aliases_the_paths_own_points() -> None:
    p = VMobject().set_points_as_corners([ORIGIN, RIGHT])
    for read in ("get_start_anchors", "get_end_anchors", "get_anchors", "get_start_anchors_local"):
        if hasattr(p, read):
            getattr(p, read)()[0] = [5, 5, 0]  # a copy, never the path's own array
            assert np.allclose(p.get_start(), ORIGIN), read
    assert np.allclose(p.node.points[:2], [0, 0])


def test_a_closed_expression_is_a_constant_however_it_is_built() -> None:
    a = point([X.sin(X.const(0)), 0, 0])
    assert type(a) is not Vector and a.dtype == float and np.array_equal(a, [0, 0, 0])
    line = VMobject().set_points_as_corners([ORIGIN, RIGHT])
    line.scale(X.const(1) + 1)  # a factor of 2, not a varying one
    assert line.width == pytest.approx(2)
    line.shift(point([X.time() + X.cos(X.const(0)), 0, 0]))
    assert line.get_center()[0].op == Op.Add  # the time part stays an expression


def test_splitting_a_shared_expression_visits_each_subexpression_once() -> None:
    import time

    from palladion.mobject.values import split_constant

    x = X.time() + 1
    for _ in range(22):  # 2**22 paths through the graph, 23 distinct sums (seconds, walked as a tree)
        x = x + x
    t0 = time.perf_counter()
    core, c = split_constant(x)
    assert time.perf_counter() - t0 < 0.5
    assert c == 2.0 ** 22


@pytest.mark.parametrize("q, end", [((0, 0, 1, 1), (0, 1, 0)), ((0, 0, 0, 0), (1, 0, 0)),
                                    ((0, 0, math.inf, 1), (1, 0, 0))])
def test_an_authored_rotation_is_normalized_as_the_evaluator_does(q, end) -> None:
    line = VMobject().set_points_as_corners([ORIGIN, RIGHT])
    line.node.rotation = q  # the evaluator draws the unit quaternion; zero or infinite length: none
    assert np.allclose(line.get_end(), end)
    line.shift(ORIGIN)  # folds what it reads into the points
    assert np.allclose(line.points[-1], end)


def test_the_boundary_point_of_nothing_is_refused_as_in_manim() -> None:
    with pytest.raises(ValueError, match="argmax of an empty sequence"):
        VMobject().get_boundary_point(RIGHT)
    assert np.array_equal(VMobject().get_critical_point(RIGHT), ORIGIN)  # Manim's origin, legitimately


def test_matmul_with_a_point_of_expressions_is_sums_of_products() -> None:
    """`M @ v` and `v @ M` on the SDK's `Vector` (what `normalize` of an expression gives)
    compute as numpy's matmul does on a plain object array, a product by 0 or 1 adding no
    node; with numbers alone the result is a float array."""
    from palladion.mobject.helpers import normalize

    M = np.array([[0.0, -1.0, 0.0], [1.0, 0.0, 0.0], [0.0, 0.0, 1.0]])
    unit = M @ normalize(Vector([R, 1.0, 0.0]))  # the owner's form: a direction from normalize, turned
    assert isinstance(unit, Vector) and unit.shape == (3,)
    v = Vector([R, 1.0, 0.0])
    turned = M @ v
    assert isinstance(turned, Vector) and turned.shape == (3,)
    plain = M @ np.array(list(v), dtype=object)
    for r in (-2.0, 0.5, 3.0):
        np.testing.assert_allclose(at(turned, r), [ev(c, r) for c in plain], rtol=0, atol=0)
    assert turned[1] is R and turned[2] == 0.0  # 1 * x adds no node; the z row is 0
    left = Vector([R, 2.0, 0.0]) @ M  # a row on the left
    np.testing.assert_allclose(at(left, 1.5), np.array([1.5, 2.0, 0.0]) @ M, rtol=0, atol=0)
    dot = Vector([R, 2.0, 0.0]) @ Vector([1.0, R, 0.0])  # two vectors: their dot product, a scalar
    assert ev(dot, 0.25) == 0.25 + 2.0 * 0.25
    ref = M @ np.array([1.0, 2.0, 3.0])
    out = np.asarray(M) @ point([1.0, 2.0, 3.0])
    assert out.dtype == float and np.array_equal(out, ref)
