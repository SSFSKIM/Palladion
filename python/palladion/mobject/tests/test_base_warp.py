"""A typeset node's control-point edits before the timeline (`apply_function`,
`make_smooth`) as one warp at the scene's start (C3 AD8; V5 M4): the map composes the
edits in the node's own coordinates, so a later base edit of its transform comes after
them as Manim's does after its points are bent; the compile writes it at the scene's
first instant."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject import RecordedBoxes, VGroup, VMobject, using_measure_provider
from palladion.mobject.frame import frame_of
from palladion.tex import MathTex
from palladion.theme import ORIGIN, OUT, RIGHT, UP
from palladion.timeline import Scene

BOXES = RecordedBoxes({"a+b": (0.0, -0.25, 2.0, 0.75)})


@pytest.fixture
def boxes():
    with using_measure_provider(BOXES) as p:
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
    assert scene.to_wire() == scene.to_wire()  # the compile's writes are rolled back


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
