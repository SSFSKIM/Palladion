"""A typeset node's control-point edits before the timeline (`apply_function`,
`make_smooth`) as one warp at the scene's start (C3 AD8; V5 M4): the map composes the
edits in the node's own coordinates, so a later base edit of its transform comes after
them as Manim's does after its points are bent; the compile writes it at the scene's
first instant."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion.glyphs.structure import Item, RecordedStructure, Structure, SyntaxNode
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject import InWorld, RecordedBoxes, VGroup, VMobject, using_measure_provider
from palladion.mobject.frame import frame_of
from palladion.tex import MathTex
from palladion.theme import ORIGIN, OUT, RED, RIGHT, UP
from palladion.timeline import Scene, Sequential

BOXES = RecordedBoxes({"a+b": (0.0, -0.25, 2.0, 0.75)})


@pytest.fixture
def boxes():
    with using_measure_provider(BOXES) as p:
        yield p


# "a+b" as three glyphs 0.5 em apart, for the edits of an equation drawn by its glyph nodes.
_ITEMS = tuple(Item(source=(i, i + 1), node=i + 1, ink=(0.5 * i + 0.05, -0.01, 0.5 * i + 0.45, 0.6),
                    origin=(0.5 * i, 0.0), glyph=1000 + i, font="Fake") for i in range(3))
STRUCTURES = RecordedStructure({"a+b": Structure(_ITEMS, (SyntaxNode(None, 0, 3, "ScopeRoot"),
                                                          *(SyntaxNode(0, i, i + 1, "Char") for i in range(3))))})


@pytest.fixture
def glyphs():
    with using_measure_provider(STRUCTURES) as p:
        yield p


def bend(p):
    return np.array([p[0] + 0.1 * p[1] ** 2, p[1] + 0.2 * np.sin(p[0]), p[2]])


def lean(p):
    return np.array([p[0] + 0.3 * p[1], p[1], p[2]])


def scene_map(eq):
    fn, smooth = eq._base_warp_scene()
    return lambda x, y: tuple(float(v) for v in fn(0.0, x, y)), smooth


def to_scene(eq, local):
    f = frame_of(eq)
    return (np.asarray(f.M, dtype=float) @ np.array([*local, 0.0]) + np.asarray(f.t, dtype=float))[:2]


@pytest.mark.parametrize("local", [(0.3, 0.1), (-0.7, 0.4), (1.1, -0.2)])
def test_the_edits_compose_as_manims_on_the_points(boxes, local) -> None:
    """A point of the outline goes where Manim's goes: bent where it stood, then shifted,
    then leaned where it then stood."""
    eq = MathTex("a+b")
    eq.get_center()  # centred on its ink at first need, as Manim centres when it is made
    p0 = to_scene(eq, local)
    eq.apply_function(bend)
    eq.shift(RIGHT + 0.5 * UP)
    eq.apply_function(lean)
    expected = lean(np.array([*(bend(np.array([*p0, 0.0]))[:2] + [1.0, 0.5]), 0.0]))[:2]
    S, smooth = scene_map(eq)
    np.testing.assert_allclose(S(*to_scene(eq, local)), expected, rtol=0, atol=1e-12)
    assert not smooth


def test_make_smooth_comes_last_and_once(boxes) -> None:
    eq = MathTex("a+b")
    eq.make_smooth()
    S, smooth = scene_map(eq)
    assert smooth and S(0.25, -0.5) == (0.25, -0.5)
    with pytest.raises(NotImplementedError, match="after make_smooth"):
        eq.apply_function(bend)
    eq2 = MathTex("a+b")
    eq2.apply_function(bend)
    eq2.make_smooth()
    assert eq2._base_warp_scene()[1]


def test_a_read_of_the_points_after_a_bend_is_refused(boxes) -> None:
    eq = MathTex("a+b")
    eq.apply_function(bend)
    with pytest.raises(NotImplementedError, match="bent by apply_function"):
        eq.get_center()
    eq.scale(2, about_point=ORIGIN)  # no read: given about a point
    eq.shift(RIGHT)


def test_a_family_edits_its_paths_and_warps_its_outlines(boxes) -> None:
    path = VMobject().set_points_as_corners([ORIGIN, RIGHT, UP])
    eq = MathTex("a+b")
    VGroup(path, eq).apply_function(lean)
    np.testing.assert_allclose(path.points[3], lean(np.array([1.0, 0.0, 0.0])), atol=1e-12)
    assert eq._base_warp_scene() is not None


def test_the_compile_writes_one_warp_of_no_length_at_the_scenes_start(boxes) -> None:
    eq = MathTex("a+b")
    eq.node.key = "eq"
    eq.apply_function(bend)
    eq.make_smooth()
    scene = Scene(fps=30)
    scene.add(eq)
    c = container.read(scene.to_wire())
    pkg = fb.ScenePackage.GetRootAs(c.ir, 0)
    comp = pkg.Composition()
    eq_id = next(i for i in range(comp.NodesLength()) if comp.Nodes(i).Key() == b"eq")
    tracks = [comp.Tracks(i) for i in range(comp.TracksLength())]
    (track,) = [t for t in tracks if t.Node() == eq_id and t.Property() == fb.PropertyId.Geometry]
    assert track.ClipsLength() == 1
    clip = track.Clips(0)
    assert clip.ContentType() == fb.ClipContent.WarpClip
    warp = fb.WarpClip()
    warp.Init(clip.Content().Bytes, clip.Content().Pos)
    assert warp.SmoothHandles()
    iv = comp.Timing().Intervals(clip.Interval())
    assert (iv.Min(), iv.Preferred(), iv.Max()) == (0, 0, 0)
    first = scene.to_wire()
    second = scene.to_wire()  # from another line: the compile's writes are rolled back, and no site is the caller's
    assert first == second


def test_an_item_of_a_layout_is_refused(boxes) -> None:
    from palladion.layout import Flex

    eq = MathTex("a+b")
    Flex(eq)
    with pytest.raises(NotImplementedError, match="an item of a layout"):
        eq.make_smooth()


def test_a_copy_keeps_the_edits(boxes) -> None:
    eq = MathTex("a+b")
    eq.apply_function(bend)
    twin = eq.copy()
    (a, _), (b, _) = scene_map(eq), scene_map(twin)
    assert a(0.25, 0.5) == b(0.25, 0.5)
    twin.make_smooth()
    assert not eq._base_warp_scene()[1] and twin._base_warp_scene()[1]


def test_an_item_of_a_layout_edited_before_it_joins_builds(boxes) -> None:
    from palladion.layout import Flex

    eq = MathTex("a+b")
    eq.make_smooth()
    Flex(eq)


def test_a_function_reads_the_planes_depth_as_z(boxes) -> None:
    eq = MathTex("a+b")
    eq.get_center()
    eq.shift(2.0 * OUT)
    p0 = to_scene(eq, (0.3, 0.1))
    eq.apply_function(lambda p: np.array([p[0] + 0.3 * p[2], p[1], p[2]]))
    S, _ = scene_map(eq)
    np.testing.assert_allclose(S(*p0), (p0[0] + 0.6, p0[1]), rtol=0, atol=1e-12)


@pytest.mark.parametrize(("refused", "control", "names"), [
    (lambda eq: eq.apply_function(lambda p: p if p[0] > 0 else -p),
     lambda eq: eq.apply_function(lambda p: np.array([np.where(p[0] > 0, p[0], -p[0]), p[1], p[2]])),
     r"cannot be traced.*bool\(\)"),
    (lambda eq: eq.apply_function(lambda p: np.array([p[0], p[1], p[2] + 1.0])), lambda eq: eq.apply_function(bend),
     "moves z"),
    (lambda eq: eq.rotate(0.5, axis=RIGHT).apply_function(bend), lambda eq: eq.rotate(0.5).apply_function(bend),
     "turned out of the scene's plane"),
    (lambda eq: eq.shift([X.time(), 0.0, 0.0]).apply_function(bend),
     lambda eq: eq.shift([1.0, 0.0, 0.0]).apply_function(bend), "its place is an expression"),
    (lambda eq: eq.shift(2.0 * OUT).apply_function(lambda p: np.array([p[0], p[1], 0.0])),
     lambda eq: eq.apply_function(lambda p: np.array([p[0], p[1], 0.0])), "keeps z only on the plane z = 0"),
], ids=["a Python branch", "a function that moves z", "turned out of the plane", "a place that is an expression",
        "z kept only on z = 0, at a depth"])
def test_a_refused_edit_beside_the_nearest_that_builds(boxes, refused, control, names) -> None:
    with pytest.raises((NotImplementedError, TypeError), match=names):
        refused(MathTex("a+b"))
    eq = control(MathTex("a+b"))
    scene = Scene(fps=30)
    scene.add(eq)
    scene.to_wire()


# -- a family with paths ------------------------------------------------------------------
def test_a_path_in_a_family_with_an_outline_is_mapped_once(boxes) -> None:
    """Each path's own points, once: a path's child is not mapped again by its parent."""
    outer = VMobject().set_points_as_corners([ORIGIN, RIGHT])
    inner = VMobject().set_points_as_corners([UP, UP + RIGHT])
    outer.add(inner)
    VGroup(outer, MathTex("a+b")).apply_function(lean)
    np.testing.assert_allclose(inner.points[0], lean(UP), rtol=0, atol=1e-12)
    np.testing.assert_allclose(outer.points[3], lean(RIGHT), rtol=0, atol=1e-12)


def test_a_path_holding_an_outline_maps_its_points_and_warps_the_outline(boxes) -> None:
    alone = VMobject().set_points_as_corners([ORIGIN, RIGHT, UP]).apply_function(bend)
    path = VMobject().set_points_as_corners([ORIGIN, RIGHT, UP])
    eq = MathTex("a+b")
    path.add(eq)
    path.apply_function(bend)
    np.testing.assert_allclose(path.points, alone.points, rtol=0, atol=1e-12)
    assert eq._base_warp_scene() is not None


def test_a_refusal_in_a_family_comes_before_any_member_changes(boxes) -> None:
    near = VMobject().set_points_as_corners([ORIGIN, RIGHT])
    far = VMobject().set_points_as_corners([10 * RIGHT, 11 * RIGHT])
    before = near.points.copy()

    def f(p):
        if not isinstance(p[0], X.Expr) and p[0] > 5:
            raise ValueError("far")
        return lean(p)

    eq = MathTex("a+b")
    with pytest.raises(ValueError, match="far"):
        VGroup(near, far, eq).apply_function(f)
    assert np.array_equal(near.points, before) and "_base_warp" not in eq.__dict__


def test_a_receivers_other_handle_factor_is_refused_for_an_outline(boxes) -> None:
    path = VMobject().set_points_as_corners([ORIGIN, RIGHT, UP])
    before = path.points.copy()
    eq = MathTex("a+b")
    g = VGroup(path, eq)
    g.pre_function_handle_to_anchor_scale_factor = 0.5
    with pytest.raises(NotImplementedError, match=r"0\.5 of their distance"):
        g.apply_function(lean)
    assert np.array_equal(path.points, before) and "_base_warp" not in eq.__dict__


# -- views ----------------------------------------------------------------------------------
def test_a_view_refuses_the_edit_naming_its_base_form(boxes) -> None:
    eq = MathTex("a+b")
    with pytest.raises(NotImplementedError, match=r"under `\.animate`.*make_smooth\(\) before the timeline"):
        eq.animate.shift(RIGHT).make_smooth()
    # Manim's `.animate.apply_function(f)` is ApplyPointwiseFunction's animation, named with the
    # builder's arguments, before the outline's own refusal; the form named builds.
    with pytest.raises(NotImplementedError, match=r"MANIM_FORM_UNSUPPORTED: `\.animate\.apply_function\(f\)` of "
                                                  r"<MathTex>.*Write `ApplyPointwiseFunction\(f, mob, run_time=1\)`"):
        eq.animate.apply_function(bend)
    with pytest.raises(TypeError, match=r"`\.live`.*make_smooth\(\) before the timeline"):
        eq.live.make_smooth()
    assert "_base_warp" not in eq.__dict__
    from palladion.animation import ApplyPointwiseFunction

    scene = Scene(fps=30)
    scene.add(eq)
    scene.timeline = Sequential(ApplyPointwiseFunction(bend, eq, run_time=1))
    scene.to_wire()


# -- reads after the edit -------------------------------------------------------------------
@pytest.mark.parametrize("edit", [lambda eq: eq.apply_function(bend), lambda eq: eq.make_smooth()],
                         ids=["apply_function", "make_smooth"])
def test_every_read_of_the_edited_outline_is_refused(boxes, edit) -> None:
    eq = MathTex("a+b")
    edit(eq)
    for read in (eq.get_center, lambda: eq.width, lambda: eq.height, eq.ink_box, lambda: eq.font_size,
                 lambda: VGroup(eq).get_center()):
        with pytest.raises(NotImplementedError, match="before the timeline"):
            read()


def test_a_read_through_declared_glyphs_is_refused(glyphs) -> None:
    eq = MathTex("a+b")
    g = eq.declare_glyphs()[1]
    eq.apply_function(bend)
    for read in (eq.get_center, g.get_center, lambda: eq[0].get_center(), lambda: InWorld(eq).get_center()):
        with pytest.raises(NotImplementedError, match="before the timeline"):
            read()


# -- an equation drawn by its glyph nodes ---------------------------------------------------
def glyph_warps(scene, eq) -> int:
    c = container.read(scene.to_wire())
    comp = fb.ScenePackage.GetRootAs(c.ir, 0).Composition()
    keys = {i for i in range(comp.NodesLength()) if comp.Nodes(i).KindType() == fb.NodeKind.Glyph}
    tracks = [comp.Tracks(i) for i in range(comp.TracksLength())]
    return len(keys), sum(1 for t in tracks if t.Node() in keys and t.Property() == fb.PropertyId.Geometry
                          and t.ClipsLength() == 1 and t.Clips(0).ContentType() == fb.ClipContent.WarpClip)


def test_a_term_coloured_then_the_equation_bent(glyphs) -> None:
    """Declared by a part's colour, the glyphs are bent as Manim bends its members: each
    point where it stood, the equation's later move after."""
    eq = MathTex("a+b")
    eq[0].set_color(RED)  # declares the glyphs
    g = eq.declare_glyphs()[1]
    p0 = g.get_center()
    eq.apply_function(bend)
    eq.shift(RIGHT)
    S, _ = scene_map(eq)
    np.testing.assert_allclose(S(*(p0[:2] + [1.0, 0.0])), bend(p0)[:2] + [1.0, 0.0], rtol=0, atol=1e-12)
    scene = Scene(fps=30)
    scene.add(eq)
    n, warped = glyph_warps(scene, eq)
    assert n == 3 and warped == 3


def test_a_glyph_moved_then_the_equation_bent(glyphs) -> None:
    eq = MathTex("a+b")
    g = eq.declare_glyphs()[1]
    g.shift(0.5 * UP)
    p0 = g.get_center()  # where Manim's points of the glyph stand when the function maps them
    eq.apply_function(bend)
    eq.shift(RIGHT)
    S, _ = scene_map(eq)
    np.testing.assert_allclose(S(*(p0[:2] + [1.0, 0.0])), bend(p0)[:2] + [1.0, 0.0], rtol=0, atol=1e-12)


def test_some_glyphs_of_an_equation_are_refused(glyphs) -> None:
    eq = MathTex("a+b")
    g = eq.declare_glyphs()
    with pytest.raises(NotImplementedError, match="the whole equation"):
        VGroup(g[0], g[1]).apply_function(bend)
    assert "_base_warp" not in eq.__dict__


def test_a_glyphs_own_move_after_the_bend_is_refused(glyphs) -> None:
    eq = MathTex("a+b")
    g = eq.declare_glyphs()[1]
    eq.apply_function(bend)
    for edit in (lambda: g.shift(RIGHT), lambda: VGroup(g).shift(RIGHT), lambda: g.scale(2, about_point=ORIGIN)):
        with pytest.raises(NotImplementedError, match="move the glyph before the bend"):
            edit()
    eq.shift(RIGHT)  # the whole equation moves after it, as Manim's does


# -- where the map is given -----------------------------------------------------------------
def test_on_an_in_world_card_the_map_is_given_in_the_cards_coordinates(boxes) -> None:
    """The evaluator hands a warp the card's own coordinates (`embedding_frame`): the
    author's map, of the scene's, is written in them."""
    eq = MathTex("a+b")
    card = InWorld(eq).shift(3 * RIGHT)
    eq.apply_function(lambda p: np.array([2 * p[0], p[1], p[2]]))
    S, _ = scene_map(eq)
    np.testing.assert_allclose(S(0.5, 0.2), (2 * (0.5 + 3) - 3, 0.2), rtol=0, atol=1e-12)
    scene = Scene(fps=30)
    scene.add(card)
    scene.to_wire()


def test_a_place_that_follows_a_value_after_the_bend_is_refused_naming_the_timeline(boxes) -> None:
    eq = MathTex("a+b")
    eq.apply_function(bend)
    eq.shift([X.time(), 0.0, 0.0])
    scene = Scene(fps=30)
    scene.add(eq)
    with pytest.raises(NotImplementedError, match="ApplyPointwiseFunction") as e:
        scene.to_wire()
    assert "before it follows" not in str(e.value)


def test_a_flipped_equation_is_bent(boxes) -> None:
    eq = MathTex("a+b")
    eq.flip()
    eq.apply_function(bend)
    scene = Scene(fps=30)
    scene.add(eq)
    scene.to_wire()


def _tilt(g) -> None:  # a turn out of the plane about the glyph's own origin: no depth of its own
    g.node.rotation = (float(np.sin(0.25)), 0.0, 0.0, float(np.cos(0.25)))
    assert float(frame_of(g).t[2]) == 0.0


@pytest.mark.parametrize("move", [lambda g: g.shift(2 * OUT), _tilt], ids=["a depth", "a tilt"])
def test_a_glyph_off_the_equations_plane_is_refused(glyphs, move) -> None:
    """The function reads one depth, the equation's: a glyph at another would be mapped
    as if it stood at the equation's. The remedy the refusal names, the whole equation
    moved instead, is bent."""
    eq = MathTex("a+b")
    move(eq.declare_glyphs()[1])
    with pytest.raises(NotImplementedError, match="a glyph's own move and a bend cannot be combined .*move the "
                                                  "whole equation instead"):
        eq.apply_function(lambda p: np.array([p[0] + p[2], p[1], p[2]]))
    assert "_base_warp" not in eq.__dict__
    whole = MathTex("a+b")
    whole.declare_glyphs()
    whole.shift(2 * OUT)
    whole.apply_function(lambda p: np.array([p[0] + p[2], p[1], p[2]]))
    scene = Scene(fps=30)
    scene.add(whole)
    scene.to_wire()
    eq2 = MathTex("a+b")
    eq2.declare_glyphs()[1].shift(0.5 * UP)  # in the plane: bent where it stands
    eq2.apply_function(lambda p: np.array([p[0] + p[2], p[1], p[2]]))
