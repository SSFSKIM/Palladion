"""Handles, collections and owners (C3 AD2, Z4): what a scene and the timeline receive,
how a path's control points reach its node, and what a copy is."""

from __future__ import annotations

import os
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion.animation import FadeIn
from palladion.core import Dash
from palladion.core import Path as CorePath
from palladion.ir import schema_fb as fb
from palladion.layout import Flex
from palladion.mobject import Group, InWorld, Mobject, VGroup, VMobject, point
from palladion.plot import Axes
from palladion.theme import DOWN, ORIGIN, RIGHT, UP, UR
from palladion.timeline import Scene, Sequential, Wait

V = fb.PathVerb


def tri(key=None) -> VMobject:
    return VMobject(key=key).set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN])


def test_a_path_reaches_its_node_as_cairo_is_told() -> None:
    p = VMobject(key="p")
    p.start_new_path((0, 0, 0)).add_cubic_bezier_curve_to((0.4, 2.2, 0), (1.7, -1.6, 0), (2, 0.3, 0))
    p.start_new_path((3, 0, 0)).add_line_to((4, 0, 0)).add_line_to((4, 1, 0)).close_path()
    n = p.node
    assert isinstance(n, CorePath) and n.type_name == "VMobject" and n.key == "p"
    # no Close: whether a stroked subpath closes is the engine's, in scene units (C3 AD4)
    assert list(n.verbs) == [V.MoveTo, V.CubicTo, V.MoveTo, V.CubicTo, V.CubicTo, V.CubicTo]
    pts = n.points.reshape(-1, 2)
    assert np.allclose(pts[:4], [(0, 0), (0.4, 2.2), (1.7, -1.6), (2, 0.3)]) and np.allclose(pts[4], (3, 0))
    assert np.array_equal(pts[-1], pts[4])  # close_path's line ends on the subpath's start
    p.shift(UP)
    assert np.allclose(n.points.reshape(-1, 2)[0], (0, 1))


# Ends 5e-7 apart: one point by Manim's `consider_points_equals_2d` (1e-6 + 1e-5 |x|) in
# the path's own units, two once a scale of 100 takes them to the scene.
SEAM = [ORIGIN, 0.02 * UP, 0.02 * RIGHT, (5e-7, 0, 0)]


def test_a_path_whose_ends_meet_only_in_its_own_units_states_no_close() -> None:
    # The engine decides closure on the points in scene units (C1's K5.c); a Close the SDK
    # wrote from its own units would reach the stroker closed where Manim leaves it open.
    p = VMobject(key="p").set_points_as_corners(SEAM)
    ends = p.node.points.reshape(-1, 2)[[0, -1]]
    assert p.consider_points_equals_2d(*ends)  # the ends meet in the path's own units
    p.node.scale = (100.0, 100.0, 1.0)
    assert not p.is_closed()  # Manim's own test, on the points as read in the scene
    assert list(p.node.verbs) == [V.MoveTo] + [V.CubicTo] * 3


def _outline(pld_ir, name: str, corners, *, closed: bool | int, scale=(1.0, 1.0, 1.0), dash=None,
             edit=None) -> bytes:
    """The stroke's outline as the renderer draws it: `pld-overlay-pdl` (the renderer's own
    stroker, after the evaluator's dashing and trimming) on frame 0 of a scene holding the
    path built from `corners` and then `edit`, given an explicit Close where `closed` (at
    the end, or before the verb of that index)."""
    tool = Path(pld_ir.exe).parents[2] / "bin" / "pld-overlay-pdl"
    if not tool.is_file():
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail(f"PALLADION_REQUIRE_PLD_IR=1 and no {tool}: build the release preset")
        pytest.skip(f"no {tool} (build the release preset)")
    s = Scene()
    p = VMobject(key="p").set_points_as_corners(corners)
    if edit is not None:
        edit(p)
    p.node.scale = scale
    if dash is not None:
        p.node.dash = dash
    if closed is not False:
        at = len(p.node.verbs) if closed is True else closed
        p.node.verbs = np.insert(p.node.verbs, at, V.Close).astype(np.uint8)
    s.add(p)
    s.timeline = Sequential(Wait(0.1))
    built = pld_ir.build(s, name)
    assert built.returncode == 0, built.stderr
    out = pld_ir.tmp / f"{name}.pdl"
    run = subprocess.run([str(tool), str(pld_ir.tmp / f"{name}.pldn"), "--frame", "0", "--size", "640x360",
                          "--out", str(out)], capture_output=True, text=True)
    assert run.returncode == 0, run.stderr
    return out.read_bytes()


def test_the_engine_leaves_a_seam_open_that_is_apart_in_scene_units(pld_ir) -> None:
    # Against the same path given an explicit Close: alike where the ends meet in the scene
    # (the engine joins them itself), different where they do not.
    met, apart, scale = [*SEAM[:-1], ORIGIN], SEAM, (100.0, 100.0, 1.0)
    assert _outline(pld_ir, "met", met, closed=False, scale=scale) == _outline(pld_ir, "met_c", met, closed=True,
                                                                               scale=scale)
    assert _outline(pld_ir, "apart", apart, closed=False, scale=scale) != _outline(pld_ir, "apart_c", apart,
                                                                                   closed=True, scale=scale)


# A unit square from its corner at the origin, stated with no Close (perimeter 4).
SQUARE = [ORIGIN, RIGHT, UR, UP, ORIGIN]


def test_a_dash_pattern_clear_of_the_seam_draws_alike_with_or_without_a_close(pld_ir) -> None:
    # Dashes on [0, 1] and [2, 3]: none crosses the start corner, so the Close changes nothing
    # drawn (what makes the test below about the seam).
    dash = Dash(pattern=(1.0, 1.0))
    assert _outline(pld_ir, "clear", SQUARE, closed=False, dash=dash) == _outline(pld_ir, "clear_c", SQUARE,
                                                                                  closed=True, dash=dash)


def test_a_trimmed_whole_square_is_joined_by_the_engine_as_a_closed_one_is(pld_ir) -> None:
    # The engine's partial emission writes a Close only where the source has one, so a whole
    # subpath of a trimmed path stated with no Close reaches the stroker open and is joined by
    # the stroke's own test in scene units (C1's K5.c): drawn as the explicit Close draws it.
    def whole(p):
        p.node.trim_start, p.node.trim_end = 0.0, 1.0

    def square_then_line(p):  # the square whole, the line after it cut at half its length
        p.start_new_path((2, 0, 0)).add_line_to((3, 0, 0))
        p.node.trim_start, p.node.trim_end = 0.0, 0.9

    for name, edit, at in (("whole", whole, True), ("partial", square_then_line, 5)):
        assert _outline(pld_ir, name, SQUARE, closed=False, edit=edit) == _outline(pld_ir, f"{name}_c", SQUARE,
                                                                                   closed=at, edit=edit)


class OutlinesDiffer(AssertionError):
    """Two outlines, both drawn, that differ: the one failure the dash-seam xfail expects (a
    failed build or stroke is not it)."""


@pytest.mark.xfail(strict=True, raises=OutlinesDiffer, reason=(
    "the engine merges a closed seam's head and tail dashes only from a Close verb (cpp/curve/src/dash.cpp "
    "pattern_dashes, Spline::Subpath::closed); V2's head makes dashing decide closure in the engine, as the "
    "stroke does (C1's K5.c), and this test flips to passing at the merge of V2's branch"))
def test_a_dash_across_the_seam_of_a_closed_path_is_one_joined_dash(pld_ir) -> None:
    # Pattern 2.5 on, 1 off on the square of perimeter 4: dashes on [0, 2.5] and [3.5, 4], the
    # second running into the first at the start corner. Manim's closed path draws them as one
    # dash turning the corner with a join; the SDK states no Close (C3 AD4), so the engine
    # must find the seam closed itself and draw what the explicit Close draws.
    dash = Dash(pattern=(2.5, 1.0))
    stated = _outline(pld_ir, "seam", SQUARE, closed=False, dash=dash)
    closed = _outline(pld_ir, "seam_c", SQUARE, closed=True, dash=dash)
    if stated != closed:
        raise OutlinesDiffer("the dash across the seam is drawn as two capped pieces, not one joined dash")


def test_manims_style_defaults_and_keywords() -> None:
    p = VMobject()
    assert (p.get_fill_opacity(), p.get_stroke_width(), p.get_stroke_opacity()) == (0.0, 4.0, 1.0)
    q = VMobject(color="#58C4DD", fill_opacity=0.5, stroke_width=2)
    assert q.node.fill_color == q.node.stroke_color and q.node.stroke_width == pytest.approx(0.02)
    q.set_stroke(width=8)
    assert q.node.stroke_width == pytest.approx(0.08) and q.stroke_width == pytest.approx(8)


def test_a_collection_has_no_node_and_the_scene_takes_its_members() -> None:
    a, b, c = tri("a"), tri("b"), tri("c")
    a.add(c)  # a family of handles: c's node stays a top-level node
    g = VGroup(a, b)
    assert g.node is None and c.node.parent is None
    s = Scene()
    s.add(g, Group(b))
    assert [n.key for n in s.root.children] == ["a", "c", "b"]
    with pytest.raises(TypeError, match="VMobject"):
        VGroup(Mobject(CorePath([], [])))
    with pytest.raises(ValueError, match="itself"):
        g.add(g)


def test_the_timeline_acts_on_a_collections_members() -> None:
    a, b = tri("a"), tri("b")
    fade = FadeIn(VGroup(a, b))
    assert fade.subjects() == [a.node, b.node]


def test_an_owner_brings_its_members_with_its_node() -> None:
    a, b = tri("a"), tri("b")
    world = InWorld(a, VGroup(b), key="w")
    row = Flex(tri("c"), key="row")
    s = Scene()
    s.add(world, row)
    assert [n.key for n in s.root.children] == ["w", "row"]
    assert [n.key for n in world.node.children] == ["a", "b"]
    world.shift(RIGHT).rotate(np.pi / 2, about_point=ORIGIN)  # it places the plane
    assert np.allclose(world.node.translation, (0, 1, 0)) and world.node.angle == pytest.approx(np.pi / 2)
    assert np.allclose(a.node.points[6:8], (1, 0))  # a member's node keeps its own coordinates
    assert np.allclose(a.get_anchors()[1], (0, 2, 0))  # and every read is on screen (Z4)
    assert np.allclose(world.get_corner(DOWN + RIGHT), (0, 1, 0))
    with pytest.raises(TypeError, match="finished container"):
        row.get_center()


def test_a_wrapped_node_moves_by_its_transform() -> None:
    w = Mobject(CorePath([V.MoveTo, V.LineTo], [(0, 0), (1, 0)]))
    w.shift(UP).scale(2, about_point=ORIGIN)
    assert np.allclose(w.node.translation, (0, 2, 0)) and np.allclose(w.node.scale, (2, 2, 2))
    with pytest.raises(TypeError, match="the build's"):
        w.get_center()


def test_a_copy_is_new_nodes_with_the_same_values() -> None:
    a, b = tri("a"), tri("b")
    a.add(b)
    g = VGroup(a, b)
    h = g.copy()
    a2, b2 = h.submobjects
    assert a2.submobjects[0] is b2  # the family's sharing is kept
    assert a2.node is not a.node and a2.node.key is None and a2.node.verbs is not a.node.verbs
    h.shift(RIGHT)
    assert np.allclose(a.get_center(), tri().get_center()) and np.allclose(a2.get_center() - a.get_center(), RIGHT)
    ax = Axes(x_range=(0, 2, 1), y_range=(0, 2, 1), x_length=2, y_length=2, key="ax")
    ax2 = ax.copy().shift(RIGHT)
    assert np.allclose(ax2.c2p(1, 1) - ax.c2p(1, 1), RIGHT)
    assert ax2.node.children[0] is ax2.x_axis.node and ax2.x_axis.node.parent is ax2.node


def test_split_iteration_and_slicing_are_manims() -> None:
    a, b = tri(), tri()
    g = VGroup(a, b)
    assert len(a) == 1 and a[0] is a and list(g) == [a, b] and isinstance(g[0:1], VGroup)
    assert len(VMobject()) == 0


def test_an_expression_translation_reaches_the_node() -> None:
    s = Scene()
    r = s.core.runtime_input("x", 0.0, min=-1, max=1)
    p = tri().shift(point([r, 0, 0]))
    assert p.node.translation[0] is r and p.node.translation[1:] == (0.0, 0.0)
    assert p.points.dtype == object


def test_an_owners_members_follow_add_and_remove_and_the_scene_takes_the_owner() -> None:
    a, b = tri("a"), tri("b")
    world = InWorld(a, key="w")
    world.add(b)
    assert [n.key for n in world.node.children] == ["a", "b"] and world.submobjects == [a, b]
    world.remove(a)
    assert [n.key for n in world.node.children] == ["b"] and a.node.parent is None
    with pytest.raises(ValueError, match="add the InWorld instead"):
        Scene().add(b)


def test_a_vectorized_point_is_an_invisible_anchor() -> None:
    from palladion.mobject import VectorizedPoint

    v = VectorizedPoint((1, 2, 0))
    assert np.allclose(v.get_location(), (1, 2, 0)) and v.width == 0.01 and v.get_stroke_width() == 0
    v.set_location((0, -1, 0))
    assert np.allclose(v.get_center(), (0, -1, 0))
    p = tri().set_fill("#FC6255", 0.5).get_point_mobject()
    assert np.allclose(p.get_center(), (0.5, 0.5, 0)) and p.get_fill_opacity() == 0.5


@pytest.mark.parametrize("kind", ["path", "collection"])
def test_matching_a_style_gives_the_same_full_style(kind) -> None:
    src = tri().set_fill("#58C4DD", 0.6).set_stroke("#FC6255", 7, 0.5)
    dst = tri() if kind == "path" else VGroup()
    dst.match_style(src)
    for simple in (True, False):
        want, got = src.get_style(simple), dst.get_style(simple)
        assert sorted(want) == sorted(got)
        for k, v in want.items():
            assert type(got[k]) is type(v) and np.shape(got[k]) == np.shape(v), k
            if isinstance(v, list):
                assert [tuple(c) for c in got[k]] == [tuple(c) for c in v], k
            elif v is not None:
                assert np.allclose(np.asarray(got[k], dtype=float), np.asarray(v, dtype=float)), k
    assert dst.get_fill_opacity() == 0.6 and dst.get_fill_opacities().shape == (1,)


@pytest.mark.parametrize("owner_first", [False, True], ids=["member first", "owner first"])
def test_a_copy_of_a_family_where_a_member_is_also_an_owners_keeps_one_node(owner_first) -> None:
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Group, Owner, VMobject

    child = VMobject().set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    owner = Owner(CoreGroup(), child)
    g = Group(owner, child) if owner_first else Group(child, owner)
    c = g.copy()
    c_owner, c_child = (c[0], c[1]) if owner_first else (c[1], c[0])
    assert c_child.node is not child.node
    assert c_child.node.parent is c_owner.node
    assert c_owner.node.children == [c_child.node]


def rect(x0, y0, x1, y1, key=None) -> VMobject:
    return VMobject(key=key).set_points_as_corners([(x0, y0, 0), (x1, y0, 0), (x1, y1, 0), (x0, y1, 0), (x0, y0, 0)])


def test_the_opengl_mobjects_supporting_reads_and_edits_keep_their_meaning() -> None:
    """Names Manim's OpenGL Mobject and VMobject have (the classification's `group`,
    `read`, `style` and `path` families), with their meaning on this one renderer."""
    a, b = rect(0, 0, 2, 1), rect(3, -1, 4, 0)
    assert np.allclose(a.get_bounding_box(), [[0, 0, 0], [1, 0.5, 0], [2, 1, 0]])
    assert np.allclose(VGroup(a, b).get_bounding_box(), [[0, -1, 0], [2, 0, 0], [4, 1, 0]])

    n = tri()
    g = VGroup(a, b)
    assert g.replace_submobject(1, n) is g and list(g) == [a, n]

    grid = tri().get_grid(2, 3, buff=0.5)
    assert len(grid) == 6 and isinstance(grid, VGroup)
    by_hand = VGroup(*(tri() for _ in range(6))).arrange_in_grid(2, 3, buff=0.5)
    assert np.allclose([m.get_center() for m in grid], [m.get_center() for m in by_hand])
    assert np.isclose(tri().get_grid(2, 2, height=3).height, 3)

    filled = rect(0, 0, 1, 1).set_fill(opacity=0.5).set_stroke(opacity=0.25)
    assert filled.get_opacity() == 0.5 and filled.get_colors() == filled.get_stroke_colors()
    unfilled = rect(0, 0, 1, 1).set_fill(opacity=0).set_stroke(opacity=0.25)
    assert unfilled.get_opacity() == 0.25
    bare = rect(0, 0, 1, 1).set_stroke(width=0)
    assert bare.get_colors() == bare.get_fill_colors()

    assert np.allclose(rect(0, 0, 1, 1).get_unit_normal(), [0, 0, 1])  # counter-clockwise
    cw = VMobject().set_points_as_corners([(0, 0, 0), (0, 1, 0), (1, 1, 0), (1, 0, 0), (0, 0, 0)])
    assert np.allclose(cw.get_unit_normal(), [0, 0, -1])
    assert np.allclose(VMobject().get_unit_normal(), [0, 0, 1])  # too few points: OUT


def test_vdict_and_curves_as_submobjects_keep_manims_rules() -> None:
    from palladion.mobject import CurvesAsSubmobjects, VDict

    a, b = tri("a"), tri("b")
    d = VDict({"a": a})
    d["b"] = b
    assert list(d) == [a, b] and d["b"] is b and "b" in d
    del d["b"]  # Manim's: the key goes, the member stays
    assert "b" not in d and list(d) == [a, b]
    with pytest.raises(KeyError, match="not present"):
        d.remove("x")
    with pytest.raises(TypeError, match="VMobject"):
        d["g"] = Group(tri())

    c = CurvesAsSubmobjects(rect(0, 0, 2, 1).set_stroke(width=6))
    assert len(c) == 4 and all(part.get_stroke_width() == 6 for part in c)
    with pytest.raises(ValueError, match="not between 0 and 1"):
        c.point_from_proportion(1.5)


def test_a_grouped_path_and_an_owner_pickle() -> None:
    import pickle

    g = pickle.loads(pickle.dumps(VGroup(tri("a"), tri("b"))))
    assert [m.key for m in g] == ["a", "b"]
    g.add(tri("c"))  # its members know it again
    w = pickle.loads(pickle.dumps(InWorld(tri("p")).shift(RIGHT)))
    assert w.submobjects[0].node.parent is w.node and np.allclose(w.submobjects[0].get_center(), (1.5, 0.5, 0))


def test_visible_is_authored_on_a_node_and_distributed_by_a_collection() -> None:
    from palladion import expr as X

    a, b = tri("a"), tri("b")
    assert a.visible is True
    a.visible = False
    assert a.visible is False and a.node.visible == 0.0
    shown = X.time() > 1
    g = VGroup(a, b)
    g.visible = shown
    assert g.visible is shown and a.visible is shown and b.visible is shown
    assert isinstance(b.node.visible, X.Expr)
    with pytest.raises(TypeError, match="bool or a boolean expression"):
        a.visible = 0.5


def test_the_compile_keeps_the_authored_visible_base(monkeypatch) -> None:
    """`mob.visible` stores the authored base only. A node the timeline introduces is
    hidden until its introduction by a constant presence step; a constant authored base
    is ANDed into that step (exact), and an expression is combined by M3's live presence:
    the steps go to a presence tracker, which the node's `visible` ANDs with the authored
    predicate. The hand-over leaves every base as authored."""
    from palladion import expr as X
    from palladion.core import Node
    from palladion.timeline import Sequential

    a, b, c = tri("a"), tri("b"), tri("c")
    a.visible = False
    b.visible = False
    shown = X.time() > 1
    c.visible = shown
    seen = {}
    tween = Node.tween

    def record(node, prop, **kw):
        if prop == "visible":
            seen[node.key] = (kw["start"], kw["to"])
        return tween(node, prop, **kw)

    monkeypatch.setattr(Node, "tween", record)
    s = Scene()
    s.add(a)
    s.timeline = Sequential(FadeIn(b), FadeIn(c))
    s.to_wire()
    assert seen.get("b") == (0.0, 0.0) and "c" not in seen  # c's steps are its presence tracker's
    assert a.node.visible == 0.0 and b.node.visible == 0.0 and c.node.visible is not None
    assert isinstance(c.node.visible, X.Expr)  # the authored base, as it was


def test_copies_leave_the_originals_parent_links_as_they_were() -> None:
    a = tri("a")
    g = VGroup(a)
    before = dict(a._parents)
    for _ in range(5):
        g.copy()
    assert a._parents == before


def test_indexing_an_owner_reaches_its_members_as_a_groups_does() -> None:
    """Manim's `__getitem__`, `__iter__` and `__len__` read `split()` (mobject.py:2433),
    which lists the mobject itself only when it has points of its own: an owner's points
    are its members', so it indexes as a group does; a path with members keeps itself first."""
    a, b = tri("a"), tri("b")
    w = InWorld(a, b)
    assert w[0] is a and list(w) == [a, b] and len(w) == 2 and list(w[0:1]) == [a]
    row = Flex(tri("c"), tri("d"))
    assert len(row) == 2 and row[1] is row.submobjects[1]
    p = tri("p").add(b)
    assert list(p) == [p, b] and len(VGroup(a, b)) == 2


def test_surface_paint_is_its_materials_and_undrawn_paint_is_refused() -> None:
    from palladion.core import Camera
    from palladion.mobject import Group
    from palladion.theme.colors import BLUE, RED, srgb_to_linear
    from palladion.three_d import ParametricSurface

    s = ParametricSurface(lambda u, v: (u, v, 0), color=BLUE)
    assert s.get_color() == BLUE  # Manim's reads the colour it was made with
    s.set_color(RED)
    assert s.get_color() == RED and tuple(s.node.base_color) == srgb_to_linear(RED)
    Group(s).set_color(BLUE).set_opacity(0.5)
    assert tuple(s.node.base_color) == srgb_to_linear(BLUE) and s.node.opacity == 0.5
    assert s.get_fill_opacity() == 0.5 and s.get_stroke_width() == 0
    with pytest.raises(NotImplementedError, match="mesh lines"):
        s.set_stroke(width=2)
    with pytest.raises(NotImplementedError, match="no fill_color the package draws"):
        Mobject(Camera()).set_color(RED)


def test_a_varying_stroke_width_reads_clamped_as_a_constant_one() -> None:
    from palladion import expr as X
    from palladion.ir.schema_fb import ExprOp

    p = VMobject().set_points_as_corners([ORIGIN, RIGHT])
    p.set_stroke(width=-1)
    assert p.get_stroke_width() == 0  # Manim's max(0, w)
    p.set_stroke(width=X.time() - 1)  # -1 at t = 0
    w = p.get_stroke_width()
    assert w.op == ExprOp.Max and w.args[0].op == ExprOp.Const and w.args[0].value == 0


def test_a_handles_z_index_is_its_nodes() -> None:
    path = CorePath([], [])
    path.z_index = 5
    m = Mobject(path)
    assert m.z_index == 5
    m.node.z_index = 2  # a direct edit of the node
    assert m.z_index == 2
    g = Group(m).set_z_index(3)
    assert g.z_index == 3 and m.z_index == 3 and path.z_index == 3


def test_a_copy_copies_arrays_nested_in_its_nodes_fields() -> None:
    from palladion.core import Surface

    m = Mobject(Surface(positions=[[0, 0, 0], [1, 0, 0], [0, 1, 0]], indices=[[0, 1, 2]]))
    c = m.copy()
    c.node.mesh[0][0] = 7
    assert m.node.mesh[0][0] == 0


def test_a_closed_stroke_width_of_zero_on_a_surface_is_zero() -> None:
    from palladion import expr as X
    from palladion.three_d import ParametricSurface

    s = ParametricSurface(lambda u, v: (u, v, 0))
    s.set_stroke(width=X.const(0))
    s.set_stroke(width=X.const(1) - 1)
    assert s.get_stroke_width() == 0
    with pytest.raises(NotImplementedError, match="mesh lines"):
        s.set_stroke(width=X.time())  # a width that varies may not be 0


class _Keyed(VGroup):
    def __init__(self, *members, key=None):
        super().__init__(*members)
        self._key = key

    def _copied(self) -> None:
        super()._copied()
        self._key = None  # a copy is unkeyed, as a node's copy is


def test_a_copy_lets_its_class_reset_what_a_copy_must_not_keep() -> None:
    import pickle

    k = _Keyed(tri(), key="T")
    outer = VGroup(k)
    assert k.copy()._key is None and outer.copy()[0]._key is None  # inside a copied group too
    assert k._key == "T" and pickle.loads(pickle.dumps(k))._key == "T"  # a load is the same object, keyed


def test_a_python_read_during_the_compile_reads_the_authored_base_of_a_clipped_node() -> None:
    """Once the compile has written a clip on a node's property, a read of its handle in
    Python (an animation's `changes()` after an earlier change of it) is still a read of
    its base: the clip is the engine's, the base is what Python holds."""
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner
    from palladion.theme.colors import RED
    from palladion.timeline import Sequential
    from palladion.timeline.animation import Animation

    class Reads(Animation):
        def changes(self):
            m = self.mobject
            self.got = (m.get_center(), m.z_index)
            if m.node.type_name != "Group":
                self.got += (m.get_fill_opacity(), m.get_stroke_width(), m.get_stroke_color(), m.get_fill_color())
            return []

    edits = (lambda m: m.animate.shift(UP), lambda m: m.animate.rotate(1.0), lambda m: m.animate.set_opacity(0.5),
             lambda m: m.animate.set_stroke(RED, width=8), lambda m: m.animate.set_fill(RED, opacity=0.3))
    for make in (lambda: tri().set_fill(opacity=0.6).set_stroke(width=2), lambda: Owner(CoreGroup(), tri())):
        for edit in edits:
            m = make()
            before = (m.get_center(), m.z_index)
            if m.node.type_name != "Group":
                before += (m.get_fill_opacity(), m.get_stroke_width(), m.get_stroke_color(), m.get_fill_color())
            s = Scene(fps=30)
            s.add(m)
            r = Reads(m)
            s.timeline = Sequential(edit(m), r)
            s.to_wire()
            assert np.allclose(r.got[0], before[0]) and r.got[1:] == before[1:]
    from palladion.three_d import ParametricSurface

    surface = ParametricSurface(lambda u, v: (u, v, 0))
    surface.set_fill(opacity=0.6)
    before = (surface.get_fill_color(), surface.get_fill_opacity())
    s = Scene(fps=30)
    s.add(surface)

    class ReadsPaint(Animation):
        def changes(self):
            self.got = (self.mobject.get_fill_color(), self.mobject.get_fill_opacity())
            return []

    r = ReadsPaint(surface)
    s.timeline = Sequential(surface.animate.set_fill(RED, opacity=0.2), r)
    s.to_wire()
    assert r.got == before  # the material's colour and opacity, as authored


_COPIES = {
    "a part's copy": lambda eq: (eq[0], eq[0].copy()),
    "a glyph's copy": lambda eq: (eq[0][0], eq[0][0].copy()),
    "a group's copy of a glyph": lambda eq: (eq[0][0], VGroup(eq[0][0]).copy()),
    "copy.deepcopy of a glyph": lambda eq: (eq[0][0], __import__("copy").deepcopy(eq[0][0])),
    "a pickled glyph": lambda eq: (eq[0][0], __import__("pickle").loads(__import__("pickle").dumps(eq[0][0]))),
}


@pytest.mark.parametrize("how", list(_COPIES))
def test_a_copy_places_the_companions_it_copies_through_its_attributes(how, monkeypatch) -> None:
    """A glyph or selection reaches its typeset through an attribute (`_equation`), not
    its family, so a copy of it copies the typeset too: `_copy_companions` names it, and
    the copy bakes the owners above it (here an InWorld two units over) as it bakes the
    family's, so the copy sits where the original is drawn. The overrides on the glyph
    and selection classes are V6's (its glyph classes, with M6); the monkeypatch here
    stands in for them."""
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex import MathTex
    from palladion.tex.parts import TexGlyph, TexSelection
    from palladion.tex.tests.conftest import FakeStructures

    # V6's glyph classes name their typeset; this tree's tex classes, for the test.
    for cls in (TexGlyph, TexSelection):
        monkeypatch.setattr(cls, "_copy_companions", lambda self: [self._equation], raising=False)
    with using_measure_provider(FakeStructures()):
        eq = MathTex("abc")
        InWorld(eq).shift(2 * RIGHT)
        eq.shift(RIGHT)
        original, copied = _COPIES[how](eq)
        assert copied is not original or how == "a pickled glyph"
        assert np.allclose(copied.get_center(), original.get_center()), how
        glyph = copied[0] if isinstance(copied, VGroup) else copied
        if how != "a pickled glyph":
            assert glyph._equation is not eq
            assert np.allclose(glyph._equation.get_center(), eq.get_center())  # one typeset copy, placed


def test_a_companion_two_copied_handles_share_is_placed_once_before_its_owner(monkeypatch) -> None:
    """One deep copy of a selected glyph, then its selection (both name the typeset),
    then the typeset's owner: the typeset is baked where it is drawn on the first visit, the
    second visit leaves that record while the owner is not copied yet, and the owner's
    copy maps it back, so its translation applies once."""
    import copy

    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex import MathTex
    from palladion.tex.parts import TexGlyph, TexSelection
    from palladion.tex.tests.conftest import FakeStructures

    for cls in (TexGlyph, TexSelection):
        monkeypatch.setattr(cls, "_copy_companions", lambda self: [self._equation], raising=False)
    with using_measure_provider(FakeStructures()):
        eq = MathTex("abc")
        parent = InWorld(eq).shift(2 * RIGHT)
        sel = eq.select_tex("b")
        g2, s2, parent2 = copy.deepcopy((sel[0], sel, parent))
        assert np.allclose(g2.get_center(), sel[0].get_center())
        assert np.allclose(s2.get_center(), sel.get_center())
        assert g2._equation is s2._equation and np.allclose(g2._equation.get_center(), eq.get_center())


def test_a_handle_copies_no_companions_by_default() -> None:
    assert tri()._copy_companions() == [] and InWorld(tri())._copy_companions() == []


def test_a_companion_shared_by_the_family_is_walked_once(monkeypatch) -> None:
    """Every glyph of an equation names the equation: its family is walked once, not once
    per glyph (counted in handles visited)."""
    from palladion.mobject import copying, membership
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex import MathTex
    from palladion.tex.parts import TexGlyph, TexSelection
    from palladion.tex.tests.conftest import FakeStructures

    for cls in (TexGlyph, TexSelection):
        monkeypatch.setattr(cls, "_copy_companions", lambda self: [self._equation], raising=False)
    with using_measure_provider(FakeStructures()):
        eq = MathTex("a" * 50, "b" * 50)
        glyphs = eq.declare_glyphs()
        visited = []
        real = membership.reachable
        monkeypatch.setattr(membership, "reachable", lambda hs: visited.append(len(out := real(hs))) or out)
        got = copying._handles(eq[0])
        assert len(glyphs) == 100 and {id(h) for h in got} == {id(h) for h in real([eq])}
        assert sum(visited) <= 2 * len(got), (sum(visited), len(got))
