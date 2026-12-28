"""`P.Mark`: where a mark lies and which way it faces, by the thing at the script's line; what the package says of it; what is refused."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.nodes import SurfaceMark
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.frame import linear_of

CLEAR = np.zeros((20, 40, 4), np.uint8) + 128


@pytest.fixture
def scene():
    return P.Scene(fps=10, default_lights=False)


def ways(mark) -> np.ndarray:
    """The directions of its right, its top and its front, as rows."""
    return linear_of(mark.node).astype(float).T


def written(scene) -> tuple:
    """The composition, and its marks as `(node, SurfaceMark, Thrown)` by key."""
    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
    out = {}
    for i in range(comp.NodesLength()):
        n = comp.Nodes(i)
        if n.KindType() == fb.NodeKind.SurfaceMark:
            m, t = fb.SurfaceMark(), fb.Thrown()
            m.Init(n.Kind().Bytes, n.Kind().Pos)
            t.Init(m.Source().Bytes, m.Source().Pos)
            out[(n.Key() or b"").decode()] = n, m, t
    return comp, out


def keys(comp, m) -> set:
    return {(comp.Nodes(m.On().Only(k)).Key() or b"").decode() for k in range(m.On().OnlyLength())}


def test_it_lies_where_the_thing_is_nearest_and_faces_out() -> None:
    m = P.Mark(P.RED, on=P.Sphere(radius=2).shift(3 * P.RIGHT), at=(3, -9, 0), width=.5, height=.25)
    assert np.allclose(m.get_center(), (3, -2, 0), atol=.01)
    assert np.allclose(ways(m), [(1, 0, 0), (0, 0, 1), (0, -1, 0)], atol=.02)
    assert m.width == pytest.approx(.5, abs=.01) and m.height == pytest.approx(.25, abs=.01)


def test_of_several_things_it_is_the_nearest_ones() -> None:
    near, far = P.Box(1, 1, 1), P.Box(1, 1, 1).shift(5 * P.UP)
    m = P.Mark(P.RED, on=[near, far], at=(.2, 4, .1), width=.1)
    assert np.allclose(m.get_center(), (.2, 4.5, .1)) and np.allclose(ways(m)[2], P.DOWN)


@pytest.mark.parametrize("out, up, top", [
    (P.LEFT, None, P.OUT), (P.OUT, None, P.UP), (P.IN, None, P.UP), (P.OUT + P.RIGHT, None, (-math.sqrt(.5), 0, math.sqrt(.5))), (P.OUT, P.RIGHT + P.OUT, P.RIGHT),
])
def test_its_top_points_up(out, up, top) -> None:
    m = P.Mark(P.RED, on=P.Box(), at=(9, 9, 9), facing=out, up=up, width=1)
    x, y, z = ways(m)
    assert np.allclose(z, np.array(out) / np.linalg.norm(out)) and np.allclose(y, top) and np.allclose(np.cross(x, y), z)


def test_a_picture_keeps_its_shape_and_a_colour_without_a_size_has_no_edge(scene) -> None:
    ball, picture = P.Sphere(key="ball"), P.ImagePaint(CLEAR)
    scene.add(ball, P.Mark(picture, on=ball, at=(0, -1, 0), height=.5, key="wide"), P.Mark(P.BLUE, on=ball, facing=P.OUT, key="snow"),
              P.Mark(P.BLUE, on=ball, facing=P.OUT, width=.4, depth=3, key="deep"))
    _, by = written(scene)
    n, m, t = by["wide"]
    assert (t.Size().X(), t.Size().Y(), t.Near(), t.Far()) == (1, .5, -1, 1)
    assert m.MapsLength() == 1 and m.Maps(0).Kind() == fb.SurfaceMapKind.Color and m.Maps(0).Alpha()
    _, m, t = by["snow"]
    assert t.Size() is None and t.Near() == -math.inf and t.Far() == math.inf and not m.MapsLength()
    assert (by["deep"][2].Size().Y(), by["deep"][2].Far()) == (.4, 3)
    assert t.Full() == pytest.approx(math.radians(60)) and t.None_() == pytest.approx(math.radians(80))


def test_it_is_laid_at_the_line_that_made_it_or_moved_it_last(scene) -> None:
    box = P.Box(key="box")
    scene.add(box, P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2, key="first"))
    later = P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2, key="made before, moved after")
    slides = P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2, sticks=False, key="slides")
    early = P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2, key="made before")
    scene.play(box.animate.shift(P.RIGHT))
    later.shift(P.RIGHT)
    made = P.Mark(P.RED, on=box, at=(1, -1, 0), width=.2, key="second")
    assert made.get_center()[0] == pytest.approx(1)  # on the box where it is by now
    scene.add(made, later, slides, early)
    scene.wait(.1)
    _, by = written(scene)
    first = by["second"][1].LaidAt()
    assert first.Kind() == fb.TimeAnchorKind.IntervalEnd
    assert (by["made before, moved after"][1].LaidAt().Kind(), by["made before, moved after"][1].LaidAt().Index()) == (first.Kind(), first.Index())
    assert by["first"][1].LaidAt() is None and by["made before"][1].LaidAt() is None and by["slides"][1].LaidAt() is None
    assert by["first"][1].Sticks() and not by["slides"][1].Sticks()


def lain(comp, m) -> dict:
    """How the things stood as it was laid, where that is said: a 3 x 4 matrix by key."""
    return {(comp.Nodes(m.Laid(k).On()).Key() or b"").decode(): m.Laid(k).WayAsNumpy().reshape(4, 3).T for k in range(m.LaidLength())}


def test_what_is_edited_at_the_moment_of_laying_takes_it_along(scene) -> None:
    box = P.Box(key="box")
    m = P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2, key="m")
    scene.add(box, m)
    box.shift(2 * P.RIGHT)
    scene.play(box.animate.shift(P.UP))
    late = P.Mark(P.RED, on=box, at=(2, 0, 0), width=.2, key="late")
    scene.add(late)
    box.shift(P.UP)
    scene.wait(.1)
    comp, by = written(scene)
    assert np.allclose(lain(comp, by["m"][1])["box"], np.eye(3, 4))  # and not at x = 2, where the film has it from its start
    assert np.allclose(lain(comp, by["late"][1])["box"][:, 3], (2, 1, 0))  # though it is at y = 2 by the moment


def test_a_play_of_both_moves_it_once(scene) -> None:
    box, other = P.Box(key="box"), P.Box(key="other")
    m = P.Mark(P.RED, on=[box, other], at=(0, -1, 0), width=.2, key="m")
    both = P.Group(box, m)
    scene.add(both, other)
    scene.play(m.animate.shift(.1 * P.OUT))
    scene.play(both.animate.shift(P.RIGHT))
    both.shift(P.UP)
    scene.play(P.Rotate(both, 1))
    scene.play(P.FadeOut(both, shift=P.DOWN))
    comp, by = written(scene)
    n, m, _ = by["m"]
    steps = [m.Taken(k) for k in range(m.TakenLength())]
    assert [[(comp.Nodes(t.On(k)).Key() or b"").decode() for k in range(t.OnLength())] for t in steps] == [["box"]] * 4
    assert [t.WayIsNone() for t in steps] == [True, False, True, True]
    assert np.allclose(steps[1].WayAsNumpy().reshape(4, 3).T, [(1, 0, 0, 0), (0, 1, 0, 1), (0, 0, 1, 0)])
    assert steps[1].Since().Index() == steps[1].Until().Index() and steps[0].Until().Kind() == fb.TimeAnchorKind.IntervalEnd
    assert all(comp.Nodes(t.By()).Key() == b"m" for t in steps if t.WayIsNone())
    alone = fb.ScenePackage.GetRootAs(container.read(scene.to_wire(at=2.5)).ir, 0).Composition()
    assert alone.TracksLength()


def test_a_play_that_moves_each_its_own_way_is_a_move_of_the_mark(scene) -> None:
    box = P.Box(key="box")
    m = P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2, key="m")
    scene.add(box, m)
    scene.play(P.Group(box, m).animate.arrange(P.RIGHT))
    assert not written(scene)[1]["m"][1].TakenLength()


def test_an_edit_of_both_before_the_film_leaves_it_where_it_is(scene) -> None:
    box = P.Box(key="box")
    m = P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2, key="m")
    box.shift(2 * P.RIGHT)
    both = P.Group(m, box)
    both.rotate(math.pi / 2).shift(P.UP)
    scene.add(both)
    comp, by = written(scene)
    way, mark = lain(comp, by["m"][1])["box"], linear_of(m.node).astype(float)
    at = np.array(m.get_center()) - way[:, 3]
    assert np.allclose(way[:, :3].T @ at, (0, -.5, 0)) and np.allclose(way[:, :3].T @ mark[:, 2], P.DOWN)


def test_a_copy_of_both_has_it_where_the_original_has(scene) -> None:
    box = P.Box(key="box")
    m = P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2, key="m")
    both = P.Group(box, m)
    scene.add(both)
    scene.play(box.animate.shift(2 * P.RIGHT))
    scene.play(both.animate.shift(P.UP))
    other = both.copy()
    other[0].node.key, other[1].node.key = "box 2", "m 2"
    scene.add(other)
    scene.play(both.animate.shift(P.UP), other.animate.shift(P.DOWN))
    comp, by = written(scene)
    _, m, _ = by["m 2"]
    assert keys(comp, m) == {"box 2"} and np.allclose(lain(comp, m)["box 2"], np.eye(3, 4))
    assert [comp.Nodes(m.Taken(k).By()).Key() for k in range(m.TakenLength())] == [b"m", b"m 2"]  # once as the original went, once by itself
    assert {(comp.Nodes(m.Taken(k).On(0)).Key()) for k in range(m.TakenLength())} == {b"box 2"}


def test_where_a_mark_goes_may_follow_a_value(scene) -> None:
    box = P.Box(key="box")
    scene.add(box, P.Mark(P.RED, on=box, at=(P.time(), -1, 0), facing=P.DOWN, width=.2, sticks=False))
    assert len(written(scene)[1]) == 1


def test_over_copies_it_is_thrown_from_where_it_stands(scene) -> None:
    pair = P.Copies(P.Box(), P.Rows(place=[(0., 0., 0.), (3., 0., 0.)]))
    m = P.Mark(P.RED, on=pair, at=(0, -2, 0), facing=P.DOWN, width=.2, sticks=False)
    assert np.allclose(m.get_center(), (0, -2, 0))
    with pytest.raises(DiagnosticError, match="copies"):
        P.Mark(P.RED, on=pair, at=(0, -2, 0), width=.2)


def test_what_a_sheer_one_states_later_it_states_in_every_frame(scene) -> None:
    box = P.Box(key="box")
    m = P.Mark(None, on=box, facing=P.UP, sheer=True, coat=1, key="m")
    scene.add(box, m)
    scene.wait(1)
    scene.play(m.animate.set(roughness=.1))
    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire(at=.5)).ir, 0).Composition()
    assert fb.PropertyId.Roughness in {comp.Tracks(k).Property() for k in range(comp.TracksLength())}


def test_what_it_lies_on_and_is_made_of(scene) -> None:
    a, b = P.Box(key="a"), P.Group(P.Box(key="b"), P.Sphere(key="c").shift(3 * P.UP))
    scene.add(a, b, P.Mark("#9a8f86", on=[a, b[1]], facing=P.LEFT, sheer=True, coat=1, blend="multiply", side="both", soft=.1, key="wet"),
              P.Mark(P.RED, facing=P.LEFT, roughness=.2, emission=P.RED, key="all"))
    comp, by = written(scene)
    n, m, _ = by["wet"]
    stated = {n.Properties(k).Id() for k in range(n.PropertiesLength())}
    assert keys(comp, m) == {"a", "c"} and m.Sheer() and m.Sides() == fb.MarkSides.Both and m.Soft() == .1 and n.Blend() == fb.BlendMode.Multiply
    assert fb.PropertyId.Coat in stated and fb.PropertyId.Roughness not in stated and fb.PropertyId.Metalness not in stated
    n, m, _ = by["all"]
    assert m.On() is None and not m.Sheer()
    assert {fb.PropertyId.Roughness, fb.PropertyId.Emission} <= {n.Properties(k).Id() for k in range(n.PropertiesLength())}


def test_a_copy_of_a_thing_and_its_mark_lies_on_the_copy() -> None:
    box = P.Box()
    both = P.Group(box, P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2))
    other = both.copy()
    assert other[1].node.on == (other[0].node,) and both[1].node.on == (box.node,)
    assert both[1].copy().node.on == (box.node,)


def test_it_is_an_object_like_any_other(scene) -> None:
    box = P.Box()
    m = P.Mark(P.RED, on=box, at=(0, -1, 0), width=.2)
    scene.add(box)
    scene.play(P.FadeIn(m))
    scene.play(m.animate.shift(.2 * P.OUT).set_color(P.BLUE).set_opacity(.5))
    scene.play(P.Rotate(m, 1, axis=P.UP), m.animate.set(roughness=.1))
    m.set_z_index(3)
    scene.play(P.FadeOut(m))
    assert len(written(scene)[1]) == 1


def test_a_frame_by_itself_has_the_thing_as_it_stood_when_it_was_laid(scene) -> None:
    ball, box = P.Sphere(key="ball"), P.Box(key="box").shift(4 * P.LEFT)
    scene.add(ball, box)
    scene.play(ball.animate.shift(P.RIGHT))
    m = P.Mark(P.RED, on=ball, at=(1, -1, 0), width=.2, key="m")
    scene.add(m)
    scene.play(ball.animate.shift(P.UP), run_time=2)
    scene.wait()
    alone = scene.to_wire(at=2.5)
    comp = fb.ScenePackage.GetRootAs(container.read(alone).ir, 0).Composition()
    tracks = [comp.Tracks(k) for k in range(comp.TracksLength())]
    of = {(comp.Nodes(t.Node()).Key() or b"").decode(): t.ClipsLength() for t in tracks}
    assert of.get("ball") == 2  # where it was at 1 s is asked too


@pytest.mark.parametrize("make, code, says", [
    (lambda b: P.Mark(P.ImagePaint(CLEAR), on=b, at=(0, 0, 0)), "MARK_INVALID", "how large"),
    (lambda b: P.Mark(P.RED, at=(0, 0, 0)), "MARK_INVALID", "which way it faces"),
    (lambda b: P.Mark(P.RED, on=b, at=(P.time(), 0, 0)), "MARK_INVALID", "follows a value"),
    (lambda b: P.Mark(P.RED, on=[], facing=P.UP), "MARK_INVALID", "names nothing"),
    (lambda b: P.Mark(P.RED, on=P.Circle(), facing=P.UP), "MARK_INVALID", "holds no surface"),
    (lambda b: P.Mark(P.RED, on=P.Mark(P.RED, on=b, facing=P.UP), facing=P.UP), "MARK_INVALID", "a mark itself"),
    (lambda b: P.Mark(P.RED, on=b, facing=P.UP, blend="screen"), "MARK_INVALID", "multiplies"),
    (lambda b: P.Mark(P.RED, on=b, facing=P.UP, side="top"), "MARK_INVALID", "one of"),
    (lambda b: P.Mark(P.RED, on=b, facing=P.UP, width=0), "MARK_INVALID", "above 0"),
    (lambda b: P.Mark(P.RED, on=b, facing=P.UP, up=P.UP), "MARK_INVALID", "its top"),
    (lambda b: P.Mark(P.RED, on=b, facing=(0, 0, 0)), "MARK_INVALID", "a direction"),
    (lambda b: P.Mark(P.RED, on=b, facing=P.UP, color=P.BLUE), "MARK_INVALID", "said twice"),
    (lambda b: P.Mark(None, on=b, facing=P.UP), "MARK_INVALID", "paint has a colour"),
    (lambda b: P.Mark(P.ImagePaint(CLEAR, alpha_cutoff=.5), on=b, at=(0, 0, 0), width=1), "MARK_INVALID", "cuts no holes"),
    (lambda b: P.Mark(P.Text("1998"), on=b, facing=P.UP), "NOT_DRAWN_YET", "a drawing"),
    (lambda b: P.Mark(lambda x, y, z: x, on=b, facing=P.UP), "NOT_DRAWN_YET", "rule of the place"),
    (lambda b: P.Mark(P.RED, on=b, around=True), "NOT_DRAWN_YET", "round"),
    (lambda b: P.Mark(P.RED, on=b, facing=P.UP, roughness=P.ImagePaint(CLEAR)), "NOT_DRAWN_YET", "only its colour"),
])
def test_what_it_cannot_be_is_said_by_name(make, code, says) -> None:
    with pytest.raises(DiagnosticError) as e:
        make(P.Box())
    assert e.value.code == code and says in str(e.value)


def test_it_is_not_drawn_on_bit_by_bit(scene) -> None:
    box = P.Box()
    scene.add(box)
    scene.play(P.Create(P.Mark(P.RED, on=box, facing=P.UP)))
    with pytest.raises(DiagnosticError, match="not drawn on bit by bit"):
        scene.to_wire()


def test_the_core_names_its_sides() -> None:
    with pytest.raises(ValueError, match="sides"):
        SurfaceMark(sides="top")


def test_without_a_place_it_is_for_the_rows_of_a_table(scene) -> None:
    ball = P.Sphere(key="ball")
    scene.add(ball, P.Mark(P.RED, on=ball))
    with pytest.raises(DiagnosticError) as e:
        scene.to_wire()
    assert e.value.code == "MARK_INVALID" and "where does it lie" in str(e.value)


def test_strewn_over_a_thing_they_lie_on_it_and_go_along(scene) -> None:
    ball, wall = P.Sphere(key="ball"), P.Box(key="wall").shift(3 * P.RIGHT)
    rows = P.Rows.on(ball, 40, tint=lambda r: r.random("tint"))
    scene.add(ball, wall, P.Copies(lambda r: P.Mark(P.RED, width=.1, opacity=r.tint, key="spot"), rows),
              P.Copies(P.Mark(P.BLUE, on=[ball, wall], width=.1, key="both"), rows), P.Copies(P.Mark(P.BLUE, width=.1, sticks=False, key="light"), rows))
    comp, by = written(scene)
    _, spot, _ = by["spot"]
    assert keys(comp, spot) == {"ball"} and spot.GoesAlong() and spot.Sticks() and not spot.LaidLength() and spot.LaidAt() is None
    assert keys(comp, by["both"][1]) == {"ball", "wall"} and by["both"][1].GoesAlong()
    assert not by["light"][1].GoesAlong() and not by["light"][1].Sticks()


def test_rows_of_ones_own_lay_marks_that_stick(scene) -> None:
    sand = P.Box(8, 8, .2, key="sand")
    prints = P.Rows(place=[(0, 0, .1), (1, 0, .1)], turn=[0, .3])
    scene.add(sand, P.Copies(P.Mark(P.BLACK, on=sand, width=.2, height=.4, key="print"), prints))
    comp, by = written(scene)
    _, m, _ = by["print"]
    assert keys(comp, m) == {"sand"} and m.Sticks() and not m.GoesAlong()


@pytest.mark.parametrize("fade", [P.FadeIn, P.FadeOut])
def test_a_thing_fades_with_its_paint_once(scene, fade):
    wall = P.Box(key="wall")
    paint = P.Mark(P.RED, on=wall, at=(0, -1, 0), opacity=.7, key="paint")
    together = P.Group(wall, paint)
    if fade is P.FadeOut:
        scene.add(together)
    scene.play(fade(together))
    comp, _ = written(scene)
    assert [comp.Nodes(t.Node()).Key() for t in (comp.Tracks(i) for i in range(comp.TracksLength()))
            if t.Property() == fb.PropertyId.Opacity] == [b"wall"]


def test_only_the_paint_on_the_other_wall_fades_by_itself(scene):
    wall, other = P.Box(key="wall"), P.Box(key="other")
    paint = P.Mark(P.RED, on=[wall, other], at=(0, -1, 0), key="paint")
    together = P.Group(wall, paint)
    scene.add(together, other)
    scene.play(P.FadeOut(together, shift=P.UP))
    comp, marks = written(scene)
    fades = {comp.Nodes(t.Node()).Key() for t in (comp.Tracks(i) for i in range(comp.TracksLength())) if t.Property() == fb.PropertyId.Opacity}
    assert {tuple(keys(comp, m)): n.Key() in fades for n, m, _ in marks.values()} == {("wall",): False, ("other",): True}


def test_prints_fade_with_the_ground_but_can_fade_alone(scene):
    wall = P.Box(key="wall")
    prints = P.Copies(P.Mark(P.BLACK, on=wall, width=.2), P.Rows(place=[(0, -1, 0)]), key="prints")
    scene.play(P.FadeIn(P.Group(wall, prints)))
    scene.play(P.FadeOut(prints))
    comp, _ = written(scene)
    fades = {comp.Nodes(t.Node()).Key(): t.ClipsLength() for t in (comp.Tracks(i) for i in range(comp.TracksLength()))
             if t.Property() == fb.PropertyId.Opacity}
    assert fades == {b"wall": 1, b"prints": 1}


def test_fading_back_in_restores_the_paints_authored_opacity(scene):
    wall = P.Box(key="wall")
    paint = P.Mark(P.RED, on=wall, at=(0, -1, 0), key="paint")
    together = P.Group(wall, paint)
    scene.add(together)
    scene.play(paint.animate.set_opacity(.2))
    scene.play(P.FadeOut(together))
    scene.play(P.FadeIn(together))
    comp, _ = written(scene)
    track, = (t for t in (comp.Tracks(i) for i in range(comp.TracksLength())) if t.Property() == fb.PropertyId.Opacity and comp.Nodes(t.Node()).Key() == b"paint")
    assert track.ClipsLength() == 2
    tween = fb.Tween()
    reset = track.Clips(1).Content()
    tween.Init(reset.Bytes, reset.Pos)
    for endpoint in (tween.From(), tween.To()):
        opacity = fb.Constant()
        opacity.Init(endpoint.Bytes, endpoint.Pos)
        assert opacity.Values(0) == 1


def test_a_fading_glass_keeps_its_own_transmission_beneath_the_paint(scene):
    pane = P.Box(opacity=.3, key="glass")
    paint = P.Mark(P.RED, on=pane, at=(0, -1, 0), key="paint")
    both = P.Group(pane, paint)
    scene.add(both)
    scene.play(P.FadeOut(both))
    comp, _ = written(scene)
    glass = next(comp.Nodes(i) for i in range(comp.NodesLength()) if comp.Nodes(i).Key() == b"glass")
    # A pane's own opacity says how much of it shows through the paint. Only an enclosing fade acts on both.
    assert [t.Node() for t in (comp.Tracks(i) for i in range(comp.TracksLength())) if t.Property() == fb.PropertyId.Opacity] == [glass.Parent()]


def test_prints_over_two_walls_fade_on_the_one_that_stays(scene):
    a, b = P.Box(key="a"), P.Box(key="b")
    paint = P.Mark(P.BLACK, on=[a, b], width=.2)
    prints = P.Copies(paint, P.Rows(place=[(0, -1, 0)]), key="prints")
    scene.add(a, b, prints)
    scene.play(P.FadeOut(P.Group(a, prints)))
    comp, _ = written(scene)
    fading = {t.Node() for t in (comp.Tracks(i) for i in range(comp.TracksLength())) if t.Property() == fb.PropertyId.Opacity}
    seen = {}
    for i in range(comp.NodesLength()):
        node = comp.Nodes(i)
        if node.KindType() != fb.NodeKind.SurfaceMark:
            continue
        mark = fb.SurfaceMark()
        mark.Init(node.Kind().Bytes, node.Kind().Pos)
        held = []
        while i >= 0:
            held.append(i)
            i = comp.Nodes(i).Parent()
        assert b"prints" in [comp.Nodes(k).Key() for k in held]
        seen[frozenset(keys(comp, mark))] = bool(fading.intersection(held))
    assert seen == {frozenset(["a"]): False, frozenset(["b"]): True}


def test_a_painted_shader_takes_its_fade_above_its_own_opacity(scene):
    from palladion.shader.tests.test_materials import marble

    wall = P.Box(key="glass", material=marble())
    paint = P.Mark(P.RED, on=wall, at=(0, -1, 0))
    scene.play(P.FadeIn(P.Group(wall, paint), reverse_rate_function=True))
    scene.wait()
    comp, _ = written(scene)
    glass = next(comp.Nodes(i) for i in range(comp.NodesLength()) if comp.Nodes(i).Key() == b"glass")
    fade, = (t for t in (comp.Tracks(i) for i in range(comp.TracksLength())) if t.Property() == fb.PropertyId.Opacity)
    assert fade.Node() == glass.Parent() and not fade.Clips(0).Release()


def test_a_painted_pane_uses_the_clock_of_the_enclosing_animation(scene):
    from palladion.timeline.tests.wiremodel import Model

    pane = P.Box(opacity=.3, key="glass")
    paint = P.Mark(P.RED, on=pane, at=(0, -1, 0))
    scene.play(P.AnimationGroup(P.FadeIn(P.Group(pane, paint), rate_func=P.linear), rate_func=lambda t: t * t))
    model = Model(scene.to_wire())
    fade = model.comp.Nodes(model.node("glass")).Parent()
    spans = {i: (0, 10) for i in range(len(model.labels))}

    def read(frame, node, channel, prop, comp, captured, left=False):
        return model.value(node, prop, frame, spans, left=left)[comp]

    assert model.value(fade, fb.PropertyId.Opacity, 5, spans, unset=(1.,), reads=read) == pytest.approx((.25,))
