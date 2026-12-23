"""`mob.fix_in_frame()`: held where it stands on screen while the 2D camera moves, over the picture."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.timeline import view as V

from .wiremodel import Model

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def plate(key="plate", **more):
    return P.Square(side_length=1, key=key, **more).to_corner(P.UL)


def scene():
    s = P.Scene(fps=10)
    dot = P.Dot(key="dot", z_index=5)
    s.add(dot)
    return s, dot


def zoom(s):
    s.play(s.camera.frame.animate.scale(.5).shift(P.RIGHT))


def tops(s) -> list[str]:
    m = Model(s.to_wire())
    return [m.keys[i] or m.types[i] for i, p in enumerate(m.parents) if p == 0]


def test_it_is_the_same_at_every_frame_while_the_picture_moves(tmp_path, pld_ir):  # noqa: F811
    s, _ = scene()
    held = plate(stroke_width=6).fix_in_frame()
    s.play(P.FadeIn(held))
    zoom(s)
    ev = _run(s, tmp_path, pld_ir)
    last = len(ev.frames)
    after, before = ev.node("plate", last - 1), ev.node("plate", 10)
    assert after["visible"] and after["world"] == before["world"]
    assert after["properties"]["stroke_scale"] == before["properties"]["stroke_scale"]
    assert ev.node("dot", last - 1)["world"] != ev.node("dot", 10)["world"]


@pytest.mark.parametrize("moves", [True, False])
def test_it_stands_over_the_picture_whether_the_camera_moves_or_not(moves):
    s, dot = scene()
    held = plate().fix_in_frame()
    later = P.Dot(key="later", z_index=9)
    s.play(P.FadeIn(held))
    s.play(P.FadeIn(later))
    if moves:
        zoom(s)
    assert tops(s) == [V.VIEW_TYPE, "plate"]
    assert held.z_index == 0


def test_a_scene_that_holds_nothing_emits_what_it_did(monkeypatch):
    s, _ = scene()
    s.play(P.FadeIn(plate()))
    wire = s.to_wire()
    monkeypatch.setattr(V, "emit", lambda scene, compiler=None: None)
    assert s.to_wire() == wire


def test_a_group_holds_what_it_has_and_what_joins_it():
    s, _ = scene()
    a, b, c = plate("a"), plate("b"), plate("c")
    group = P.VGroup(a, P.VGroup(b)).fix_in_frame()
    group.add(c)
    s.play(P.FadeIn(group))
    zoom(s)
    assert tops(s) == [V.VIEW_TYPE, "a", "b", "c"]
    copy = group.copy()
    s, _ = scene()
    s.add(copy)
    zoom(s)
    assert len(tops(s)) == 4


@pytest.mark.parametrize("about", [
    lambda m: P.Create(P.SurroundingRectangle(m)), lambda m: P.FadeIn(P.BackgroundRectangle(m)),
    lambda m: P.Create(P.Underline(m)), lambda m: P.Create(P.Cross(m)), lambda m: P.FadeIn(P.Brace(m)),
    lambda m: P.Circumscribe(m), lambda m: P.Flash(m), lambda m: P.FocusOn(m), lambda m: P.Indicate(m),
    lambda m: m.animate.shift(P.DOWN), lambda m: P.FadeOut(m), lambda m: P.Transform(m, P.Circle()),
], ids="rectangle background underline cross brace circumscribe flash focus indicate shift out transform".split())
@pytest.mark.parametrize("first", [True, False], ids=["held first", "held after"])
def test_what_is_made_about_it_is_held_with_it(about, first):
    s, _ = scene()
    held = plate()
    if first:
        held.fix_in_frame()
    play = about(held)
    if not first:
        held.fix_in_frame()
    s.play(P.FadeIn(held))
    s.play(play)
    zoom(s)
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    assert [m.keys[i] for i, p in enumerate(m.parents) if p == view] == ["dot"]


def test_two_that_are_held_turn_into_one_another():
    for change in (P.ReplacementTransform, P.FadeTransform, P.TransformFromCopy):
        s, _ = scene()
        a, b = plate("a").fix_in_frame(), P.Circle(key="b").fix_in_frame()
        s.play(P.FadeIn(a))
        s.play(change(a, b))
        zoom(s)
        assert {"a", "b"} <= set(tops(s))


def test_a_counter_of_the_picture_shows_the_pictures_value(tmp_path, pld_ir):  # noqa: F811
    s, dot = scene()
    count = P.DecimalNumber(dot.live.get_x(), key="count").to_corner(P.UR).fix_in_frame()
    s.add(count)
    s.play(dot.animate.shift(P.RIGHT))
    zoom(s)
    _run(s, tmp_path, pld_ir)
    m = Model(s.to_wire())
    view = m.types.index(V.VIEW_TYPE)
    assert m.parents[m.node("count")] == 0
    frames = {r.Frame() for r in m.reads if r.Node() == m.node("dot") and r.Channel() != 0}
    assert frames == {view}  # its place in the picture, not on screen


@pytest.mark.parametrize("change", [P.ReplacementTransform, P.TransformFromCopy, P.FadeTransform])
@pytest.mark.parametrize("which", [0, 1])
def test_a_change_across_the_camera_is_refused(change, which):
    s, _ = scene()
    pair = plate("a"), P.Circle(key="b")
    pair[which].fix_in_frame()
    s.play(P.FadeIn(pair[0]))
    s.play(change(*pair))
    with pytest.raises(NotImplementedError, match=r"held in the frame .*Call fix_in_frame\(\) on both, or on neither"):
        s.to_wire()


def test_what_follows_across_the_camera_is_refused():
    s, dot = scene()
    held = plate().fix_in_frame()
    held.always.next_to(dot, P.UP)
    s.add(held)
    with pytest.raises(NotImplementedError, match="'plate' is placed by where Dot 'dot' stands"):
        s.to_wire()


def test_what_cannot_be_held():
    s, _ = scene()
    s.add(P.NumberPlane().fix_in_frame())
    with pytest.raises(NotImplementedError, match='lines="manim"'):
        s.to_wire()
    s, _ = scene()
    row = P.Flex(plate("a"), plate("b"), key="row")
    row[0].fix_in_frame()
    s.add(row)
    with pytest.raises(NotImplementedError, match="'a' is held in the frame .* 'row', which holds it, is not"):
        s.to_wire()


def test_when_it_is_said():
    s, _ = scene()
    held = plate()
    with pytest.raises(NotImplementedError, match="held in the frame for the whole scene"):
        held.animate.fix_in_frame()
    s.play(P.FadeIn(held))
    with pytest.raises(Exception, match="held in the frame for the whole scene: call fix_in_frame"):
        held.fix_in_frame()


def test_the_names_manim_has_lead_here():
    s, _ = scene()
    with pytest.raises(Exception, match=r"write `mob.fix_in_frame\(\)`"):
        s.add_fixed_in_frame_mobjects(plate())
    with pytest.raises(NotImplementedError, match=r"write `mob.fix_in_frame\(\)`"):
        s.camera.frame.add(plate())


def test_over_a_3d_scene_it_is_flat_as_it_was():
    from palladion.core import Surface

    s, _ = scene()
    mesh = Surface(positions=np.zeros((3, 3)), indices=np.array([[0, 1, 2]]))
    mesh.key = "mesh"
    s.core.root.add(mesh)
    s.add(plate().fix_in_frame())
    drawn = [t for t in tops(s) if "default_light" not in t]  # lamps of a scene that states none draw nothing
    assert drawn[-1] == "plate" and V.VIEW_TYPE not in drawn
