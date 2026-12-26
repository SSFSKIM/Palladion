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
    assert m.width == pytest.approx(.5, abs=.01) and m.depth == pytest.approx(.25, abs=.01)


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
    (lambda b: P.Mark(P.RED, on=b), "MARK_INVALID", "where does it lie"),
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
