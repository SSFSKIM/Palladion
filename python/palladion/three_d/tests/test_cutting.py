"""Solids cut open: what the package says of `x.cut_by(...)`, read where the engine reads it. `gone` asks of a point of the
scene whether it is taken from a surface at a frame, by the Cutters that act on it, where they stand and whether they show."""

import json
import math
import subprocess

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.core import meshes
from palladion.ir import schema_fb as schema
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear
from palladion.three_d.coloring import NotClosedWarning

from .gltf_maker import Maker
from .test_model import CUBE, FACES

IN = (lambda p: p[2] > 0, lambda p: abs(p).max() < .5, lambda p: p @ p < .25,
      lambda p: p[0] ** 2 + p[1] ** 2 < .25 and abs(p[2]) < .5)  # package.fbs CutterShape


class Built(Evaluated):
    def __init__(self, pld, scene, tmp):
        super().__init__(pld, scene, tmp)
        dump = subprocess.run([pld, "dump", str(self.package)], capture_output=True, text=True, check=True).stdout
        self.nodes = json.loads(dump)["composition"]["nodes"]
        self.at = {n.get("key"): i for i, n in enumerate(self.nodes)}

    def cutters(self, key) -> list:
        """The Cutters that act on a node, by their places in the list."""
        out, i = set(), self.at[key]
        while i >= 0:
            out |= set(self.nodes[i].get("cut_by") or ())
            i = self.nodes[i]["parent"]
        return sorted(out)

    def world(self, i, frame):
        n = self.frames[frame][str(self.nodes[i]["id"])]
        w = np.array([float.fromhex(v) for v in n["world"]]).reshape(4, 4).T
        return w[:3, :3], w[:3, 3], bool(n["visible"])

    def gone(self, key, p, frame=0) -> bool:
        for i in self.cutters(key):
            M, t, seen = self.world(i, frame)
            shape = self.nodes[i]["kind"]["value"].get("shape", 0)
            if seen and IN[shape](np.linalg.solve(M, np.array(p, float) - t)):
                return True
        return False

    def shown(self, key, frame) -> bool:
        return self.world(self.at[key], frame)[2]

    def kind(self, key) -> dict:
        return self.nodes[self.at[key]]["kind"]

    def body(self, key) -> bool:
        return bool(self.kind(key)["value"].get("body"))


@pytest.fixture
def built(pld_ir, tmp_path):  # noqa: F811
    def build(*shown, scene=None):
        s = scene or P.Scene(fps=10, default_lights=False)
        s.add(*shown)
        if s.timeline is None:
            s.wait(.1)
        return Built(pld_ir, s, tmp_path)
    return build


@pytest.fixture
def scene():
    return P.Scene(fps=10, default_lights=False)


def test_all_on_one_side_of_its_middle_is_gone(built) -> None:
    f = built(P.Box(3, 1, 2, key="it").shift((5, 1, 0)).cut_by(P.HalfSpace(P.RIGHT)))
    assert f.gone("it", (5.1, 1, 0)) and not f.gone("it", (4.9, 1, 0)) and f.body("it")


@pytest.mark.parametrize("make, inside, outside", [
    (lambda: P.Box(1, 2, 3).rotate(math.pi / 4, axis=P.OUT).move_to((1, 0, 0)), (1.6, -.6, 1.4), (1.6, .6, 1.4)),
    (lambda: P.Cube(2).move_to((1, 0, 0)), (1.9, .9, .9), (2.1, 0, 0)),
    (lambda: P.Prism((1, 2, 3)), (.4, .9, 1.4), (.6, 0, 0)),
    (lambda: P.Sphere((1, 0, 0), radius=2), (2.9, 0, 0), (2.5, 1.4, 0)),
    (lambda: P.Cylinder(1, 4, direction=P.RIGHT), (1.9, .9, 0), (0, .8, .8)),
    (lambda: P.HalfSpace(P.UP + P.RIGHT, at=(1, 1, 0)), (1.2, .9, 7), (1.2, .7, 7)),
], ids=["box", "cube", "prism", "sphere", "cylinder", "half space"])
@pytest.mark.parametrize("along", [True, False])
def test_each_shape_takes_what_lies_in_it_wherever_the_solid_stands(built, make, inside, outside, along) -> None:
    it = P.Box(3, 1, 2, key="it").rotate(1, axis=(1, 2, 3)).shift((4, 0, 1))
    cutter = make()
    f = built(it.cut_by(cutter, goes_along=along))
    assert f.gone("it", inside) and not f.gone("it", outside)


def test_what_cuts_is_not_drawn_and_counts_in_no_box_and_no_paint(built) -> None:
    it, shape = P.Sphere(key="it"), P.Box(9, 9, 9, key="shape").shift((5, 0, 0))
    both = P.Group(it, shape)
    it.cut_by(shape)
    both.set_color(P.RED).set_opacity(.5)
    assert both.width == pytest.approx(2) and shape.width == 9 and np.allclose(shape.get_center(), (5, 0, 0))
    f = built(both)
    assert [n["key"] for n in f.nodes if n["kind"]["type"] == "Surface"] == ["it"] and f.kind("shape")["type"] == "Group"


def test_an_opened_solid_turns_grows_and_stays_opened(built, scene) -> None:
    it = P.Box(3, 1, 2, key="it")
    it.cut_by(P.HalfSpace(P.RIGHT, at=(.5, 0, 0)))
    scene.add(it)
    scene.play(it.animate(rate_func=linear).rotate(math.pi / 2, axis=P.OUT).shift((0, 2, 0)).scale(2))
    f = built(scene=scene)
    assert f.gone("it", (.6, 0, 0)) and not f.gone("it", (.4, 0, 0))
    assert f.gone("it", (0, 3.1, 0), -1) and not f.gone("it", (0, 2.9, 0), -1)


def test_a_plane_that_stands_in_the_scene_sweeps_through_a_head_that_turns(built, scene) -> None:
    head, plane = P.Sphere(radius=2, key="it"), P.HalfSpace(P.RIGHT, at=(3, 0, 0))
    head.cut_by(plane, goes_along=False)
    scene.add(head)
    scene.play(plane.animate(rate_func=linear).shift((-6, 0, 0)), P.Rotate(head, 1, axis=P.OUT))
    assert np.allclose(plane.get_center(), (-3, 0, 0))
    plane.shift((2, 0, 0))
    scene.wait(.2)
    f = built(scene=scene)
    assert not f.gone("it", (1.9, 0, 0)) and f.gone("it", (.1, 0, 0), 5) and not f.gone("it", (-.1, 0, 0), 5)
    assert f.gone("it", (-.9, 0, 0), -1) and not f.gone("it", (-1.1, 0, 0), -1)


def test_what_goes_along_is_moved_and_turned_in_the_scene_s_directions(built, scene) -> None:
    it = P.Box(3, 1, 2, key="it").rotate(math.pi / 2, axis=P.OUT)
    plane = P.HalfSpace(P.UP, at=(0, 1, 0))
    it.cut_by(plane)
    scene.add(it)
    scene.play(plane.animate.shift((0, -1, 0)))
    scene.play(P.Rotate(plane, math.pi / 2, axis=P.OUT))
    f = built(scene=scene)
    assert not f.gone("it", (0, .9, 0)) and f.gone("it", (0, 1.1, 0))
    assert f.gone("it", (0, .1, 0), 10) and not f.gone("it", (0, -.1, 0), 10)
    assert f.gone("it", (-.1, 0, 0), -1) and not f.gone("it", (.1, 0, 0), -1)


def test_a_group_is_cut_by_one_shape_that_stands_in_the_scene(built, scene) -> None:
    a, b, words = P.Sphere(key="a"), P.Cube(key="b").shift((3, 0, 0)), P.Sphere(key="whole").shift((6, 0, 0))
    group, plane = P.Group(a, P.Group(b, words)), P.HalfSpace(P.UP)
    group.cut_by(plane, leave=words)
    P.Group(a, b).set(inside=P.RED)
    scene.add(group)
    scene.play(group.animate.shift((0, 1, 0)))
    f = built(scene=scene)
    assert f.cutters("a") == f.cutters("b") and len(f.cutters("a")) == 1 and not f.cutters("whole")
    assert f.gone("a", (0, .1, 0), -1)
    assert [n["key"] for n in f.nodes if any(p["id"] == schema.PropertyId.CutColor for p in n.get("properties") or ())] == ["a", "b"]


def test_in_the_group_it_moves_with_the_others_once(built, scene) -> None:
    a, plane = P.Sphere(key="it"), P.HalfSpace(P.UP)
    group = P.Group(a, plane)
    a.cut_by(plane)
    group.shift((0, 2, 0))
    late = P.Group(P.Sphere(key="late"))
    late[0].cut_by(other := P.HalfSpace(P.UP))
    late.add(other)
    late.shift((0, 2, 0))
    f = built(group, late)
    for key in ("it", "late"):
        assert f.gone(key, (0, 2.1, 0)) and not f.gone(key, (0, 1.9, 0)), key


def test_one_shape_cuts_several_and_goes_along_with_the_first(built, scene) -> None:
    skin, heart, plane = P.Sphere(radius=2, key="skin"), P.Sphere(key="heart"), P.HalfSpace(P.RIGHT)
    for x in (skin, heart):
        x.cut_by(plane)
    f = built(P.Group(skin, heart).shift((1, 0, 0)))
    assert all(f.gone(k, (1.1, 0, 0)) and not f.gone(k, (.9, 0, 0)) for k in ("skin", "heart"))


def test_several_shapes_leave_a_slab(built) -> None:
    f = built(P.Sphere(key="it").cut_by(P.HalfSpace(P.UP, at=(0, .2, 0)), P.HalfSpace(P.DOWN, at=(0, -.2, 0))))
    assert [f.gone("it", (0, y, 0)) for y in (-.3, -.1, .1, .3)] == [True, False, False, True]


def test_the_copy_is_cut_as_the_original_and_what_is_said_of_it_then_takes_that_place(built) -> None:
    heart = P.Box(1, 2, 3, key="heart").cut_by(P.HalfSpace(P.RIGHT))
    other, same = heart.copy().cut_by(P.HalfSpace(P.LEFT)), heart.copy().shift((5, 0, 0))
    other.node.key, same.node.key = "other", "same"
    f = built(heart, other, same)
    assert f.gone("heart", (.1, 0, 0)) and not f.gone("heart", (-.1, 0, 0))
    assert f.gone("other", (-.1, 0, 0)) and not f.gone("other", (.1, 0, 0))
    assert f.gone("same", (5.1, 0, 0)) and not f.gone("same", (4.9, 0, 0))
    assert len({*f.cutters("heart"), *f.cutters("other"), *f.cutters("same")}) == 3


def test_a_copy_shares_the_shape_that_stands_in_the_scene_and_a_group_s_copy_has_its_own(built) -> None:
    a = P.Sphere(key="a").cut_by(P.HalfSpace(P.UP), goes_along=False)
    b = a.copy().shift((0, 5, 0))
    group = P.Group(c := P.Sphere(key="c"), plane := P.HalfSpace(P.UP))
    c.cut_by(plane)
    moved = group.copy().shift((0, 5, 0))
    b.node.key, moved[0].node.key = "b", "moved"
    f = built(a, b, group, moved)
    assert f.gone("b", (0, 4.5, 0)) and not f.gone("moved", (0, 4.5, 0)) and f.gone("moved", (0, 5.1, 0))


def test_whole_again_before_a_play_leaves_nothing_of_the_cut(built) -> None:
    it, plane = P.Box(1, 2, 3, key="it").shift((1, 0, 0)), P.HalfSpace(P.UP)
    assert it.cut_by(plane).cut_by(None) is it
    assert np.allclose(plane.get_center(), (1, 0, 0))
    f = built(it)
    assert not any(n["kind"]["type"] in ("Cutter", "Group") for n in f.nodes[1:]) and not f.body("it")


def test_a_line_after_a_play_cuts_there_and_makes_whole_there(built, scene) -> None:
    it = P.Box(3, 1, 2, key="it")
    scene.add(it)
    scene.play(it.animate(rate_func=linear).shift((0, 2, 0)).rotate(math.pi / 2, axis=P.OUT))
    assert it.cut_by(plane := P.HalfSpace(P.UP)) is it
    assert np.allclose(plane.get_center(), (0, 2, 0))
    scene.wait(1)
    scene.play(it.animate.shift((0, 1, 0)))
    assert np.allclose(plane.get_center(), (0, 3, 0))
    it.cut_by(None)
    scene.wait(1)
    it.cut_by(plane)
    scene.wait(1)
    f = built(scene=scene)
    assert not any(f.gone("it", (0, y, 0), 5) for y in (-3, 3))
    assert f.gone("it", (0, 2.1, 0), 15) and not f.gone("it", (0, 1.9, 0), 15)
    assert f.gone("it", (0, 3.1, 0), 29) and not f.gone("it", (0, 2.9, 0), 29)
    assert not any(f.gone("it", (0, y, 0), 35) for y in (-3, 3, 9))
    assert f.gone("it", (0, 3.1, 0), 45) and len(f.cutters("it")) == 1


def test_another_cut_after_a_play_takes_the_place_of_the_first(built, scene) -> None:
    a = P.Sphere(key="a").shift((-3, 0, 0)).cut_by(P.HalfSpace(P.UP))
    scene.add(a)
    scene.wait(1)
    a.cut_by(P.HalfSpace(P.DOWN)).set(inside=P.RED)
    scene.wait(1)
    copy = a.copy().shift((3, 0, 0))
    copy.node.key = "copy"
    scene.add(copy)
    scene.wait(1)
    f = built(scene=scene)
    assert [f.gone("a", (-3, y, 0), 5) for y in (-.1, .1)] == [False, True]
    assert [f.gone("a", (-3, y, 0), 15) for y in (-.1, .1)] == [True, False]
    assert [f.gone("copy", (0, y, 0), 25) for y in (-.1, .1)] == [True, False] and len(f.cutters("copy")) == 1
    assert f.prop("a", "cut_color", 5) == f.prop("a", "base_color", 5)
    assert np.allclose(f.prop("a", "cut_color", 15), P.Sphere(inside=P.RED).node.cut_color)


def test_a_part_ends_its_share_of_a_cut_and_the_group_s_next_takes_the_place_of_the_rest(built, scene) -> None:
    a, b = P.Sphere(key="a").shift((-3, 0, 0)), P.Sphere(key="b").shift((3, 0, 0))
    group = P.Group(a, b)
    scene.add(group)
    scene.wait(1)
    group.cut_by(P.HalfSpace(P.UP))
    scene.wait(1)
    b.cut_by(None)
    scene.wait(1)
    group.cut_by(P.HalfSpace(P.DOWN))
    scene.wait(1)
    f = built(scene=scene)
    gone = lambda k, x, t: [f.gone(k, (x, y, 0), t) for y in (-.1, .1)]  # noqa: E731
    assert [gone("a", -3, t) for t in (5, 15, 25, 35)] == [[False, False], [False, True], [False, True], [True, False]]
    assert [gone("b", 3, t) for t in (5, 15, 25, 35)] == [[False, False], [False, True], [False, False], [True, False]]


@pytest.mark.parametrize("line", [False, True], ids=["before the first play", "after one"])
@pytest.mark.parametrize("held", ["group", "arrow", "arrow but its tip"])
def test_a_part_s_own_cut_and_that_of_the_whole_both_act(built, scene, held, line) -> None:
    if held == "group":
        part, other = P.Box(3, 1, 1, key="part"), P.Sphere(key="other").shift((0, 5, 0))
        whole, leave = P.Group(part, other), None
    else:
        whole = P.Arrow3D((-1.5, 0, 0), (1.5, 0, 0), thickness=.5)
        part, leave = whole.rod, whole.tip if held != "arrow" else None
        part.node.key = "part"
    if line:
        scene.add(whole)
        scene.wait(1)
    part.cut_by(P.HalfSpace(P.LEFT, at=(-1, 0, 0)))
    whole.cut_by(P.HalfSpace(P.UP, at=P.ORIGIN), leave=leave)
    whole.cut_by(P.HalfSpace(P.DOWN, at=P.ORIGIN), leave=leave)
    f = built(whole) if not line else built(scene=(scene.wait(1), scene)[1])
    assert [f.gone("part", p, -1) for p in ((-1.2, .1, 0), (0, .1, 0), (0, -.1, 0))] == [True, False, True]
    assert len(f.cutters("part")) == (3 if line else 2)


def test_the_same_shape_said_again_of_more_or_less_goes_on_going_along(built) -> None:
    arrow, plane = P.Arrow3D((0, 0, 0), (3, 0, 0), thickness=.2), P.HalfSpace(P.UP)
    arrow.rod.node.key = "rod"
    arrow.cut_by(plane, leave=arrow.tip)
    arrow.cut_by(plane)
    arrow.cut_by(plane, leave=arrow.tip)
    arrow.shift((0, 5, 0))
    assert np.allclose(plane.get_center(), (1.5, 5, 0), atol=.5) and plane.get_center()[1] == pytest.approx(5)
    f = built(arrow)
    assert f.gone("rod", (1, 5.1, 0)) and not f.gone("rod", (1, 4.9, 0)) and len(f.cutters("rod")) == 1


def test_goes_along_can_be_said_anew_before_the_first_play(built, scene) -> None:
    a, b = P.Sphere(key="a"), P.Sphere(key="b").shift((3, 0, 0))
    a.cut_by(plane := P.HalfSpace(P.UP)).cut_by(plane, goes_along=False)
    b.cut_by(other := P.HalfSpace(P.UP), goes_along=False).cut_by(other)
    P.Group(a, b).shift((0, 5, 0))
    assert plane.get_center()[1] == 0 and other.get_center()[1] == pytest.approx(5)
    scene.add(a, b)
    scene.wait(1)
    with pytest.raises(ValueError, match="goes along with .* since an earlier line"):
        b.cut_by(other, goes_along=False)
    with pytest.raises(ValueError, match="goes along with nothing from here on"):
        a.cut_by(plane, leave=[])
    f = built(scene=scene)
    assert f.gone("a", (0, 4.5, 0)) and f.gone("b", (3, 5.1, 0)) and not f.gone("b", (3, 4.9, 0))


def test_a_shape_that_goes_along_with_what_leaves_first_is_refused(built, scene) -> None:
    skin, heart, plane = P.Sphere(radius=2, key="skin"), P.Sphere(key="heart"), P.HalfSpace(P.UP)
    skin.cut_by(plane)
    heart.cut_by(plane)
    scene.add(skin, heart)
    scene.wait(1)
    scene.play(P.FadeOut(skin))
    scene.wait(1)
    with pytest.raises(DiagnosticError, match="cuts <Sphere key='heart'> and goes along with <Sphere key='skin'>, which is not in the film"):
        scene.to_wire()


def test_a_shape_that_goes_along_with_what_is_never_shown_is_refused(scene) -> None:
    skin, heart, plane = P.Sphere(radius=2), P.Sphere(), P.HalfSpace(P.UP)
    skin.cut_by(plane)
    scene.add(heart.cut_by(plane))
    scene.wait(1)
    with pytest.raises(DiagnosticError, match="which is not in the film for as long"):
        scene.to_wire()


def test_two_cut_as_one_group_or_by_what_stands_in_the_scene_may_leave_one_by_one(built, scene) -> None:
    pairs = []
    for k, x in enumerate((-4, 4)):
        skin, heart = P.Sphere(radius=2, key=f"skin{k}").shift((x, 0, 0)), P.Sphere(key=f"heart{k}").shift((x, 0, 0))
        pairs.append((skin, heart))
    P.Group(*pairs[0]).cut_by(P.HalfSpace(P.UP))
    plane = P.HalfSpace(P.UP)
    for m in pairs[1]:
        m.cut_by(plane, goes_along=False)
    late = P.Sphere(key="late").shift((0, 0, 3))
    pairs[0][1].cut_by(P.HalfSpace(P.LEFT))
    scene.add(*pairs[0], *pairs[1])
    scene.wait(1)
    scene.play(P.FadeOut(pairs[0][0], pairs[1][0]))
    scene.add(late)
    scene.wait(1)
    f = built(scene=scene)
    for k, x in enumerate((-4, 4)):
        assert f.gone(f"heart{k}", (x + .1, .1, 0), -1) and not f.gone(f"heart{k}", (x + .1, -.1, 0), -1)


def test_one_that_comes_later_may_be_cut_by_what_goes_along_with_the_first(built, scene) -> None:
    skin, heart, plane = P.Sphere(radius=2, key="skin"), P.Sphere(key="heart"), P.HalfSpace(P.UP)
    skin.cut_by(plane)
    heart.cut_by(plane)
    scene.play(P.FadeIn(skin))
    scene.play(P.FadeIn(heart))
    scene.play(P.FadeOut(heart))
    scene.play(P.FadeOut(skin))
    scene.wait(1)
    skin, heart, plane = P.Sphere(radius=2), P.Sphere(key="other"), P.HalfSpace(P.UP)
    scene.add(skin.cut_by(plane), heart.cut_by(plane))
    scene.wait(1)
    heart.cut_by(None)  # and so may the first leave before it
    scene.play(P.FadeOut(skin))
    scene.wait(1)
    f = built(scene=scene)
    assert f.gone("heart", (0, .1, 0), 15) and f.gone("other", (0, .1, 0), 55) and not f.gone("other", (0, .1, 0), 65)


def test_a_do_after_a_move_in_its_play_is_refused_where_the_place_counts(built, scene) -> None:
    def film(*items, **said):
        s, ball = P.Scene(fps=10, default_lights=False), P.Sphere(key="it")
        s.add(ball)
        s.wait(1)
        s.play(P.Sequential(*(i(ball) for i in items), P.Do(ball.cut_by, P.HalfSpace(P.UP, **({"at": (0, 3, 0)} | said.pop("half", {}))), **said),
                            ball.animate.shift((0, 1, 0)), P.Wait(1)))
        return s
    moved = lambda b: b.animate.shift((0, 3, 0))  # noqa: E731
    for items in ([moved], [lambda b: P.Do(b.shift, (0, 3, 0))]):
        with pytest.raises(DiagnosticError, match="moves in the play in which Do.cut_by. cuts it, before it does"):
            film(*items).to_wire()
    f = built(scene=film(moved, goes_along=False))
    assert f.gone("it", (0, 3.1, 0), 21) and not f.gone("it", (0, 2.9, 0), 21) and not f.gone("it", (0, 3.1, 0), 15)
    f = built(scene=film(lambda b: P.Wait(1)))
    assert f.gone("it", (0, 4.1, 0), -1) and not f.gone("it", (0, 3.9, 0), -1)
    with pytest.raises(DiagnosticError, match="moves in the play"):
        film(moved, goes_along=False, half={"at": None}).to_wire()


def test_what_is_refused_after_a_play_leaves_the_film_as_it_was(built, scene) -> None:
    ball, plane = P.Sphere(key="it", color=P.BLUE), P.HalfSpace(P.UP)
    scene.add(ball)
    scene.play(ball.animate.set_color(P.RED))
    with pytest.raises(NotImplementedError, match="none changes from there yet"):
        ball.cut_by(plane).set(inside=P.GOLD)
    ball.cut_by(plane)
    scene.wait(1)
    a, b = P.Sphere(key="a").shift((3, 0, 0)), P.Sphere().shift((6, 0, 0))
    group = P.Group(a, b).cut_by(P.HalfSpace(P.UP), P.HalfSpace(P.LEFT, at=(2.5, 0, 0)), P.HalfSpace(P.IN, at=(0, 0, -.5)))
    scene.add(group)
    scene.wait(1)
    with pytest.raises(DiagnosticError, match="what was cut together ends apart"):
        a.cut_by(None)
    scene.wait(1)
    f = built(scene=scene)
    assert f.gone("it", (0, .1, 0), -1) and not f.gone("it", (0, -.1, 0), -1)
    assert f.gone("a", (3, .1, 0), -1) and f.gone("a", (2.4, -.1, 0), -1) and len(f.cutters("a")) == 3


def test_a_cut_in_a_timeline_is_a_do(built, scene) -> None:
    it = P.Sphere(key="it")
    scene.add(it)
    scene.timeline = P.Sequential(P.Wait(1), P.Do(it.cut_by, P.HalfSpace(P.UP)), P.Wait(1), P.Do(it.cut_by, None), P.Wait(1))
    f = built(scene=scene)
    assert [f.gone("it", (0, .1, 0), k) for k in (5, 15, 25)] == [False, True, False]


def test_the_colour_of_the_faces(built, scene) -> None:
    box = P.Box(inside="#a33a3a", key="it")
    assert box.inside == P.Box().set(inside="#a33a3a").inside == P.ManimColor("#a33a3a") and P.Box().inside is None
    plain = P.Box(color=P.BLUE, key="plain").shift((3, 0, 0))
    scene.add(box, plain)
    scene.play(box.animate.set(inside=P.WHITE), plain.animate.set(inside=P.WHITE))
    f = built(scene=scene)
    assert f.body("it") and f.prop("it", "cut_color", 0)[0] == pytest.approx(((0xa3 / 255 + .055) / 1.055) ** 2.4)
    assert f.prop("plain", "cut_color", 0) == f.prop("plain", "base_color", 0)
    assert f.prop("it", "cut_color", -1) == f.prop("plain", "cut_color", -1) == [1, 1, 1]


def test_the_ready_made_solids_say_whether_they_bound_a_body() -> None:
    bodies = [P.Sphere(), P.Dot3D(), P.Box(), P.Box(2, 2, 2, bevel=.2), P.Cylinder(), P.Cylinder(bevel=.2), P.Cone(), P.Cone(bevel=.1), P.Torus(), P.Line3D(), *P.Arrow3D(),
              P.Extrusion(P.Annulus(), 1), P.Extrusion(P.Square(), 1, bevel=.1), P.SolidOfRevolution([(0, -1), (1, 0), (0, 1)])[0],
              P.SolidOfRevolution(P.Circle(.5).shift(2 * P.RIGHT), axis=P.UP, angle=2)[0], P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 1)]),
              P.Curve3D([(0, 0, 0), (1, 0, 0), (1, 1, 1)], closed=True)]
    sheets = [P.Cone(show_base=False), P.ParametricSurface(lambda u, v: (u, v, 0)), P.Mesh([(0, 0, 0), (1, 0, 0), (0, 1, 0)], [(0, 1, 2)])]
    for m in bodies + sheets:
        said = m.node.bounds_body()
        assert said is (m in bodies), m
        if m.node.mesh is not None:
            assert said == meshes.BoundsBody(m.node.mesh)(), m


def test_a_mesh_says_it_by_its_triangles(built) -> None:
    faces = np.reshape(FACES, (-1, 3))
    apart = CUBE[faces.ravel()]  # each corner stands once for each triangle, as in a file with flat normals
    two = np.vstack([CUBE, CUBE * .5 + .25]), np.vstack([faces, faces + 8])
    for name, mesh, body in [("closed", (CUBE, faces), True), ("apart", (apart, np.arange(36).reshape(-1, 3)), True),
                             ("open", (CUBE, faces[1:]), False), ("inward", (CUBE, faces[:, ::-1]), False), ("overlapping", two, True),
                             ("hollow", (two[0], np.vstack([faces, faces[:, ::-1] + 8])), True),
                             ("sheet", (CUBE, np.vstack([faces[:2], faces[:2, ::-1]])), False)]:
        assert P.Mesh(*mesh).closed is body, name
    f = built(P.Mesh(CUBE, faces, key="it").stretch(-1, 0).cut_by(P.HalfSpace(P.UP)), P.Mesh(CUBE, faces, key="uncut"))
    assert f.body("it") and not f.body("uncut")


def test_closed_overrides_and_says_where_it_cannot_be(built) -> None:
    faces = np.reshape(FACES, (-1, 3))
    assert P.Mesh(CUBE, faces[1:], closed=True).closed and not P.Mesh(CUBE, faces, closed=False).closed
    with pytest.warns(NotClosedWarning, match="CUT_NOT_CLOSED: Mesh.closed=True.*faces inwards"):
        P.Mesh(CUBE, faces[:, ::-1], closed=True)
    ball = lambda u, v: (P.expr.cos(u) * P.expr.sin(v), P.expr.sin(u) * P.expr.sin(v), -P.expr.cos(v))  # noqa: E731
    span = dict(u_range=(0, P.TAU), v_range=(0, P.PI))
    assert P.ParametricSurface(ball, closed=True, inside=P.RED, **span).closed
    with pytest.warns(NotClosedWarning, match="exchange u and v"):
        P.ParametricSurface(lambda u, v: ball(v, u), closed=True, u_range=span["v_range"], v_range=span["u_range"])
    with pytest.raises(ValueError, match="holds no closed solid"):
        P.ParametricSurface(ball, inside=P.RED, **span)
    f = built(P.ParametricSurface(ball, closed=True, key="it", **span).cut_by(P.HalfSpace(P.UP)),
              P.ParametricSurface(ball, key="sheet", **span).cut_by(P.HalfSpace(P.UP)))
    assert f.body("it") and not f.body("sheet") and f.cutters("sheet")


@pytest.fixture
def machine(tmp_path, monkeypatch):
    """A housing, gears of a closed, an open and an inward mesh, and a lid that is stretched."""
    monkeypatch.setattr("palladion.files.beside", lambda site: tmp_path / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    m = Maker()
    faces = np.reshape(FACES, (-1, 3))
    made = [m.triangle(CUBE, indices=m.rows(list(map(int, f.ravel())), np.uint16)) for f in (faces, faces[1:], faces[:, ::-1])]
    m.add("nodes", name="housing", mesh=made[0], scale=[4, 4, 4])
    m.add("nodes", name="gears", children=[2, 3, 4], translation=[1, 1, 1])
    for name, mesh in zip(("closed", "open", "inward"), made, strict=True):
        m.add("nodes", name=name, mesh=mesh)
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project-1", "project": "test"}))
    (tmp_path / "machine.glb").write_bytes(m.glb())
    return P.Model("machine.glb", height=2, key="machine")


def test_a_model_is_cut_and_its_parts_say_what_they_are(built, machine) -> None:
    assert [machine[k].closed for k in ("housing", "closed", "open", "inward")] == [True, True, False, False]
    machine["open"].closed = True
    f = built(machine.cut_by(P.HalfSpace(P.UP), leave=machine["gears/closed"]))
    names = {n.get("key"): i for i, n in enumerate(f.nodes)}
    assert f.cutters("housing") and f.cutters("open") and f.cutters("inward") and not f.cutters("closed")
    assert [f.body(k) for k in ("housing", "closed", "open", "inward")] == [True, False, True, False]
    c = machine["housing"].get_center()
    assert f.gone("housing", c + (0, .1, 0)) and not f.gone("housing", c - (0, .1, 0)) and names


def test_a_model_that_is_cut_turns_with_its_cut_and_a_part_is_cut_alone(built, machine, scene) -> None:
    machine["housing"].cut_by(box := P.Box(1, 1, 1).move_to(machine["housing"].get_corner((1, 1, 1))))
    scene.add(machine)
    scene.play(P.Rotate(machine, 1, axis=P.OUT, about_point=P.ORIGIN))
    at = box.get_center()
    f = built(scene=scene)
    assert f.gone("housing", at, -1) and not f.gone("housing", at, 0) and not f.cutters("closed")


# -- what is refused -----------------------------------------------------------------------------------------
def test_refusals_say_what_to_write_instead(scene) -> None:
    ball = P.Sphere()
    cases = [
        (lambda: ball.cut_by(P.Box(2, 2, 2, bevel=.1)), ValueError, "leave its bevel= out"),
        (lambda: ball.cut_by(P.Cylinder(bevel=.1)), ValueError, "leave its bevel= out"),
        (lambda: ball.cut_by(P.Cone()), TypeError, "Cone.*what cuts is a P.HalfSpace, a P.Box"),
        (lambda: ball.cut_by(P.Square()), TypeError, "what cuts is a P.HalfSpace"),
        (lambda: ball.cut_by(P.RIGHT), TypeError, "ndarray.*what cuts is a P.HalfSpace"),
        (lambda: ball.cut_by(), TypeError, "give it the shape to take away"),
        (lambda: ball.cut_by(None, P.HalfSpace()), TypeError, "stands alone"),
        (lambda: ball.cut_by(ball), ValueError, "cannot cut itself"),
        (lambda: ball.cut_by(P.HalfSpace(), leave=P.Sphere()), ValueError, "is no part of"),
        (lambda: ball.cut_by(P.HalfSpace(), leave=ball), ValueError, "holds no solid but what leave= names"),
        (lambda: P.Group().cut_by(P.HalfSpace(P.UP, at=P.ORIGIN)), ValueError, "holds no solid"),
        (lambda: P.Circle().cut_by(P.HalfSpace()), DiagnosticError, "P.Layer"),
        (lambda: P.Group(ball, P.Circle()).cut_by(P.HalfSpace()), DiagnosticError, "Circle.*is a drawing.*leave=that"),
        (lambda: ball.cut_by(*(P.HalfSpace(P.UP) for _ in range(5))), DiagnosticError, "cut by 5 shapes, and 4 can act on one solid"),
        (lambda: ball.animate.cut_by(P.HalfSpace()), NotImplementedError, "a line of its own"),
        (lambda: P.HalfSpace(P.ORIGIN), DiagnosticError, "no direction"),
        (lambda: P.Circle().set(inside=P.RED), ValueError, "holds no closed solid"),
        (lambda: P.Cone(show_base=False).cut_by(P.HalfSpace()).set(inside=P.RED), ValueError, "holds no closed solid"),
        (lambda: P.ParametricSurface(lambda u, v: (u, v, P.ValueTracker(1).value * u)).cut_by(P.HalfSpace()), ValueError, "at=point"),
    ]
    for i, (do, kind, says) in enumerate(cases):
        with pytest.raises(kind, match=f"(?s){says}"):
            do()
            pytest.fail(f"case {i} is not refused")
    assert not ball.node.cut_by and not ball.node.children
    group = P.Group(ball)
    machine = P.Arrow3D().cut_by(P.HalfSpace())
    with pytest.raises(ValueError, match="cut as a part of"):
        machine.rod.cut_by(None)
    assert group is not None


def test_refusals_after_a_play(scene) -> None:
    ball, box = P.Sphere(), P.Box().shift((3, 0, 0))
    scene.add(ball, box)
    scene.wait(1)
    with pytest.raises(ValueError, match="the film shows it"):
        ball.cut_by(box)
    plane = P.HalfSpace(P.UP)
    box.cut_by(plane, goes_along=False)
    scene.play(plane.animate.shift(P.UP))
    for k in range(3):
        ball.cut_by(P.HalfSpace(P.UP))
        scene.wait(1)
    ball.cut_by(plane)
    with pytest.raises(DiagnosticError, match="one that ended earlier in the film counts too"):
        ball.cut_by(P.HalfSpace(P.UP))
    assert scene.to_wire()


def test_a_shape_that_cuts_is_moved_sized_and_followed_as_any(built, scene) -> None:
    it, shape = P.Cube(4, key="it"), P.Sphere(radius=1)
    plane = P.HalfSpace(P.UP, at=(0, 5, 0))
    it.cut_by(shape, plane, goes_along=False)
    mark = P.Dot3D(key="mark").always.next_to(shape, P.RIGHT, buff=0)
    scene.add(it, mark)
    scene.play(shape.animate.move_to((1, 0, 0)).scale(1.5), run_time=1, rate_func=linear)
    scene.play(plane.animate.move_to((0, 1, 0)), run_time=1, rate_func=linear)
    scene.play(P.Rotate(plane, P.PI, axis=P.OUT), run_time=1)
    scene.wait(1)
    f = built(scene=scene)
    assert f.gone("it", (.9, 0, 0), 0) and not f.gone("it", (1.1, 0, 0), 0)
    assert f.gone("it", (2.4, 0, 0), 12) and not f.gone("it", (-.6, 0, 0), 12)
    assert f.gone("it", (-1.5, 1.1, 0), 25 - 5) and not f.gone("it", (-1.5, 1.1, 0), 35)
    assert f.gone("it", (-1.5, .9, 0), 35)
    assert f.world(f.at["mark"], 35)[1][0] == pytest.approx(2.5 + P.Dot3D().width / 2, abs=1e-6)


def test_a_cut_solid_comes_and_goes_with_its_cut(built, scene) -> None:
    it, line = P.Box(2, 2, 2, key="it"), P.Line3D((-1, 3, 0), (1, 3, 0), key="line")
    it.cut_by(P.HalfSpace(P.UP))
    line.cut_by(P.HalfSpace(P.LEFT))
    scene.play(P.FadeIn(it), P.Create(line), run_time=1)
    scene.wait(1)
    scene.play(P.FadeOut(it), P.GrowFromCenter(P.Cube(key="new").cut_by(P.HalfSpace(P.UP))), run_time=1)
    scene.add(it)
    scene.wait(1)
    f = built(scene=scene)
    for frame in (5, 15, 25, 35):
        assert f.gone("it", (0, .1, 0), frame) and not f.gone("it", (0, -.1, 0), frame)
    assert f.gone("line", (-.5, 3, 0), 15) and not f.gone("line", (.5, 3, 0), 15)
    assert f.gone("new", (0, .1, 0), 35) and not f.gone("new", (0, -.1, 0), 35)


def test_a_line_through_space_is_cut(built) -> None:
    f = built(P.Curve3D([(0, 0, 0), (1, 0, 0), (2, 1, 0), (3, 1, 1)], key="it").cut_by(P.HalfSpace(P.RIGHT, at=(1.5, 0, 0))))
    assert f.gone("it", (2, 1, 0)) and not f.gone("it", (.5, 0, 0)) and f.body("it")


def test_a_film_in_which_nothing_is_cut_says_nothing_of_it(built) -> None:
    f = built(P.Sphere(key="it"), P.Torus())
    assert not any("cut_by" in n or n["kind"]["type"] == "Cutter" or n["kind"]["value"].get("body") for n in f.nodes)


# -- bodies of several surfaces --------------------------------------------------------------------------------------
CORNERS = [(0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1)]
SIDES = [(0, 1, 2, 3), (4, 5, 6, 7), (0, 1, 5, 4), (2, 3, 7, 6), (0, 3, 7, 4), (1, 2, 6, 5)]  # some of them listed inwards
_NONE = 0xFFFFFFFF


def together(f, keys) -> bool:
    """Whether the first of these surfaces bounds a body with all the others."""
    i, *rest = (f.at[k] for k in keys)
    said = [f.nodes[k]["kind"]["value"] for k in (i, *rest)]
    assert not any(s.get("body") for s in said[1:])
    return bool(said[0].get("body")) and all(s.get("body_with", _NONE) == i for s in said[1:])


def alone(f, keys) -> bool:
    """Whether they are sheets, all of them."""
    said = [f.kind(k)["value"] for k in keys]
    return not any(s.get("body") or s.get("body_with", _NONE) != _NONE for s in said)


FACES_OF = [f"face.{k}" for k in range(6)]


@pytest.mark.parametrize("make, count", [
    (lambda: P.Polyhedron(CORNERS, SIDES), 6), (P.Tetrahedron, 4), (P.Octahedron, 8), (P.Icosahedron, 20), (P.Dodecahedron, 12),
    (lambda: P.ConvexHull3D(*CORNERS, (.5, .5, 2)), 9)], ids=["polyhedron", "tetra", "octa", "icosa", "dodeca", "hull"])
def test_the_faces_of_a_polyhedron_bound_one_body(built, make, count) -> None:
    it = make()
    keys = [f"face.{k}" for k in range(count)]
    assert it.closed and len(it.faces) == count and it.faces[0].closed
    f = built(it.cut_by(P.HalfSpace(P.UP)).set(inside=P.RED))
    assert together(f, keys) and f.prop(keys[0], "cut_color", 0) is not None and it.inside == P.Sphere(inside=P.RED).inside
    # As the package has them, all run round the outside.
    body, = it.faces[0].node.skin.bodies(it.faces[0].node)
    parts = [(m.mesh[0].reshape(-1, 3) + m.translation, m.mesh[1].reshape(-1, 3)[:, ::-1 if id(m) in body.turned else 1]) for m in body.surfaces]
    points = np.concatenate([p for p, _ in parts])
    corners = np.concatenate([t + n for (_, t), n in zip(parts, np.cumsum([0, *(len(p) for p, _ in parts)]))])
    assert meshes.closed(points, corners) and meshes.volume(points, corners) > 0


def test_a_polyhedron_that_nothing_cuts_keeps_its_bytes(built) -> None:
    def wire(skins: bool) -> bytes:
        s, it = P.Scene(fps=10), P.Polyhedron(CORNERS, SIDES, key="it")
        for face in it.faces:
            face.node.skin = face.node.skin if skins else None
        s.add(it)
        s.wait(1)
        return s.to_wire()
    assert wire(True) == wire(False)
    f = built(P.Polyhedron(CORNERS, SIDES, inside=P.RED))
    assert together(f, FACES_OF)  # it has a colour for its cut faces, for a cut to come


def test_a_polyhedron_comes_turns_and_goes_as_one_body(built, scene) -> None:
    it = P.Polyhedron(CORNERS, SIDES).scale(2).cut_by(P.HalfSpace(P.UP))
    scene.play(P.FadeIn(it), run_time=1)
    scene.play(P.Rotate(it, 1), run_time=1)
    scene.play(it.animate.set(inside=P.RED), run_time=1)
    scene.play(P.FadeOut(it), run_time=1)
    scene.wait(1)
    f = built(scene=scene)
    assert together(f, FACES_OF)
    assert not np.allclose(f.prop("face.0", "cut_color", 21), f.prop("face.0", "cut_color", 29))


def test_a_copy_of_a_polyhedron_is_one_body_again(built) -> None:
    it = P.Polyhedron(CORNERS, SIDES)
    other = it.copy().shift((3, 0, 0)).cut_by(P.HalfSpace(P.UP))
    f = built(P.Group(it, other))
    said = [n["kind"]["value"] for n in f.nodes if n["type_name"] == "Face"]
    assert not any(s.get("body") for s in said[:6]) and said[6]["body"] and all(s["body_with"] != _NONE for s in said[7:])


def test_a_face_that_goes_its_own_way_leaves_sheets(built, scene) -> None:
    left = P.Polyhedron(CORNERS, SIDES, inside=P.RED)
    f = built(left.cut_by(P.HalfSpace(P.UP), leave=left.faces[1]))
    assert alone(f, FACES_OF) and not f.cutters("face.1") and f.cutters("face.2")
    lid = P.Polyhedron(CORNERS, SIDES).cut_by(P.HalfSpace(P.UP))
    scene.add(lid)
    scene.play(lid.faces[1].animate.shift(P.OUT))
    with pytest.warns(NotClosedWarning, match="6 surfaces bound one solid, and Face 'face.1' moves, comes or goes by itself"):
        f = built(scene=scene)
    assert alone(f, FACES_OF)
    with pytest.raises(ValueError, match="one side of a solid has none of its own"):
        P.Polyhedron(CORNERS, SIDES).faces[1].inside = P.RED


def test_faces_with_a_hole_are_sheets_unless_the_author_says_so(built) -> None:
    it = P.Polyhedron(CORNERS, SIDES[1:])
    assert not it.closed and alone(built(it.cut_by(P.HalfSpace(P.UP))), FACES_OF[:5])
    f = built(P.Polyhedron(CORNERS, SIDES[1:]).set(closed=True).cut_by(P.HalfSpace(P.UP)))
    assert together(f, FACES_OF[:5])
    f = built(P.Polyhedron(CORNERS, SIDES).set(closed=False).cut_by(P.HalfSpace(P.UP)))
    assert alone(f, FACES_OF)
    with pytest.warns(NotClosedWarning, match="together closed=True: .*bound no volume"):
        P.Polyhedron(CORNERS, SIDES[:1] + [(0, 1, 2)]).closed = True


@pytest.fixture
def skins(tmp_path, monkeypatch):
    """A model of one mesh in several materials, by the triangles of each."""
    monkeypatch.setattr("palladion.files.beside", lambda site: tmp_path / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project-1", "project": "test"}))

    def make(**parts):
        m = Maker()
        rows = [dict(attributes={"POSITION": m.rows(points)}, indices=m.rows(np.ravel(t).tolist(), np.uint16), material=m.add("materials", name=name))
                for name, (points, t) in parts.items()]
        m.add("nodes", name="thing", mesh=m.add("meshes", primitives=rows))
        (tmp_path / "thing.glb").write_bytes(m.glb())
        return P.Model("thing.glb", key="model")
    return make


CUBE_FACES = np.reshape(FACES, (-1, 3))


def test_a_mesh_in_several_materials_is_one_body_and_what_is_closed_in_it_another(built, skins) -> None:
    parts = dict(red=(CUBE, CUBE_FACES[:5]), bolt=(CUBE * .2 + 3, CUBE_FACES), blue=(CUBE, CUBE_FACES[5:]),
                 decal=(CUBE * .1 + 5, CUBE_FACES[:1]))
    it = skins(**parts)
    assert [it[k].closed for k in parts] == [True, True, True, False] and not it.closed
    f = built(it.cut_by(P.HalfSpace(P.UP)).set(inside=P.GOLD))
    assert together(f, ("red", "blue")) and f.body("bolt") and alone(f, ["decal"])
    assert f.prop("red", "cut_color", 0) == f.prop("bolt", "cut_color", 0)
    f = built(skins(**parts))
    assert alone(f, parts)
    it = skins(**parts)
    f = built(it.cut_by(P.HalfSpace(P.UP), leave=it["blue"]))
    assert alone(f, ("red", "blue", "decal")) and f.body("bolt")


def test_a_model_with_a_hole_is_a_body_when_the_author_says_so(built, skins) -> None:
    parts = dict(red=(CUBE, CUBE_FACES[:5]), blue=(CUBE, CUBE_FACES[5:-1]))
    assert alone(built(skins(**parts).cut_by(P.HalfSpace(P.UP))), parts)
    it = skins(**parts)
    it.closed = True
    assert it.closed and together(built(it.cut_by(P.HalfSpace(P.UP))), parts)
    one = skins(red=(CUBE, CUBE_FACES[:-1]))
    one.closed = True
    assert built(one.cut_by(P.HalfSpace(P.UP))).body("thing")
    whole = skins(red=(CUBE, CUBE_FACES[:5]), blue=(CUBE, CUBE_FACES[5:]))
    whole.closed = False
    assert not whole.closed and not whole.copy().closed
    whole.closed = True
    assert whole.closed and together(built(whole.cut_by(P.HalfSpace(P.UP))), parts)
    inwards = skins(red=(CUBE, CUBE_FACES[:5, ::-1]), blue=(CUBE, CUBE_FACES[5:, ::-1]))
    assert not inwards.closed and alone(built(inwards.cut_by(P.HalfSpace(P.UP))), parts)


def test_copies_are_not_cut_and_may_lie_in_what_is(built) -> None:
    rows = P.Rows(place=[(0, 0, 0), (1, 0, 0)])
    many = P.Copies(P.Sphere(radius=.1), rows, key="many")
    with pytest.raises(DiagnosticError, match="Copies.* is one solid drawn many times, and only solids can be cut yet"):
        P.Group(P.Sphere(), many).cut_by(P.HalfSpace(P.UP))
    with pytest.raises(DiagnosticError, match="cut what stands beside it"):
        many.cut_by(P.HalfSpace(P.UP))
    with pytest.raises(DiagnosticError, match="once for each row by P.Copies"):
        P.Copies(P.Sphere().cut_by(P.HalfSpace(P.UP)), rows)
    ball = P.Sphere()
    P.Copies(ball, rows)
    with pytest.raises(DiagnosticError, match="once for each row by P.Copies"):
        ball.cut_by(P.HalfSpace(P.UP))
    f = built(P.Group(P.Sphere(key="it"), many).cut_by(P.HalfSpace(P.UP), leave=many))
    assert f.body("it") and f.cutters("it") and not f.cutters("many")


def test_a_glow_stays_whole_and_light_in_the_air_is_refused(built) -> None:
    sun = P.Sphere(glow=True).cut_by(P.HalfSpace(P.RIGHT))
    late = P.Sphere().shift(3*P.UP).cut_by(P.HalfSpace(P.RIGHT))
    late.set_glow()
    f = built(sun, late)
    assert sum(n["kind"]["type"] == "Density" for n in f.nodes) == 2
    lamp, halo = P.Sphere(), P.Halo(radius=2)
    with pytest.raises(DiagnosticError, match="light or mist in the air"):
        P.Group(lamp, halo).cut_by(P.HalfSpace(P.RIGHT))
    P.Group(lamp, halo).cut_by(P.HalfSpace(P.RIGHT), leave=halo)


def test_what_a_shader_is_made_of_is_cut_too(scene) -> None:
    from palladion.shader.tests.test_materials import NOBODY, Worn, marble

    scene.add(P.Sphere(key="it", color=P.BLUE, material=marble()).cut_by(P.HalfSpace(P.UP)).set(inside=P.RED))
    scene.wait(.1)
    w = Worn(scene)  # the package's bytes, as only a build compiles the shader
    said, node = w.table(w.surfaces[0], schema.Surface), w.nodes[w.surfaces[0]]
    assert said.Body() and said.Shader() == w.shaders[0] != NOBODY and node.CutByLength() == 1
    assert schema.PropertyId.CutColor in [node.Properties(k).Id() for k in range(node.PropertiesLength())]


@pytest.mark.parametrize("animated", [True, False])
def test_a_colour_said_later_takes_no_shader_from_the_faces_before(scene, animated) -> None:
    from palladion.shader.tests.test_materials import marble

    ball, told = (P.Sphere(material=marble(), **more).cut_by(P.HalfSpace(P.UP)) for more in ({}, {"inside": P.BLUE}))
    scene.add(ball, told)
    scene.wait(.1)
    with pytest.raises(NotImplementedError, match="its cut faces show its material's own inside"):
        scene.play(ball.animate.set(inside=P.RED)) if animated else ball.set(inside=P.RED)
    scene.play(told.animate.set(inside=P.RED)) if animated else told.set(inside=P.RED)


def test_a_polyhedron_put_together_before_it_is_cut_is_one_body_where_its_faces_come_at_once(built, scene) -> None:
    it = P.Polyhedron(CORNERS, SIDES)
    scene.play(P.FadeIn(it))
    it.cut_by(P.HalfSpace(P.UP)).set(inside=P.RED)
    scene.wait(1)
    f = built(scene=scene)
    assert together(f, FACES_OF) and f.gone("face.0", (.5, .6, 0), 15) and not f.gone("face.0", (.5, .6, 0), 5)
    assert np.allclose(f.prop("face.0", "cut_color", 15), P.Sphere(inside=P.RED).node.cut_color)


# -- a shape by itself, off the film or on its way ---------------------------------------------------------------------
@pytest.mark.parametrize("along", [True, False])
@pytest.mark.parametrize("off", ["fades", "removed", "after None", "with the solid", "with the solid, the shape too"])
def test_a_shape_that_was_taken_off_the_film_cuts_again(built, scene, off, along) -> None:
    head, plane = P.Sphere(key="it"), P.HalfSpace(P.UP)
    head.cut_by(plane, goes_along=along)
    scene.add(head)
    scene.wait(.5)
    if off == "after None":
        head.cut_by(None)
        scene.wait(.5)
    if off == "removed":
        scene.remove(plane)
        scene.wait(.5)
    else:
        scene.play(P.FadeOut(*{"with the solid": [head], "with the solid, the shape too": [plane, head]}.get(off, [plane])), run_time=.5)
    scene.wait(.5)
    head.cut_by(plane, goes_along=along)
    scene.add(head)
    scene.wait(.5)
    scene.play(P.FadeOut(head), run_time=.5)
    f = built(scene=scene)
    end = len(f.frames) - 8
    assert f.gone("it", (0, .1, 0), end) and not f.gone("it", (0, -.1, 0), end)
    if off != "with the solid":
        assert not f.gone("it", (0, .1, 0), end - 5)


def test_a_shape_that_was_taken_off_the_film_cuts_another_too(built, scene) -> None:
    head, other, plane = P.Sphere(key="head"), P.Sphere(key="other").shift((3, 0, 0)), P.HalfSpace(P.UP)
    head.cut_by(plane, goes_along=False)
    scene.add(head, other)
    scene.wait(.5)
    scene.play(P.FadeOut(plane), run_time=.5)
    other.cut_by(plane, goes_along=False)
    scene.wait(.5)
    f = built(scene=scene)
    assert f.gone("other", (3, .1, 0), -1) and not f.gone("other", (3, .1, 0), 5)
    assert f.gone("head", (0, .1, 0), 3) and not f.gone("head", (0, .1, 0), 11) and not f.gone("head", (0, .1, 0), -1)


@pytest.mark.parametrize("do", [False, True])
def test_a_part_that_a_shape_cuts_again_opens_no_other(built, scene, do) -> None:
    a, b, plane = P.Sphere(key="a"), P.Sphere(key="b").shift((3, 0, 0)), P.HalfSpace(P.UP)
    whole = P.Group(a, b).cut_by(plane)
    scene.add(whole)
    scene.wait(.5)
    scene.play(P.FadeOut(plane), run_time=.5)
    scene.wait(.5)
    if do:
        scene.play(P.Do(a.cut_by, plane, goes_along=False), P.Wait(.5))
    else:
        a.cut_by(plane, goes_along=False)
        scene.wait(.5)
    whole.cut_by(plane)
    scene.wait(.5)
    f = built(scene=scene)
    assert [f.gone("a", (0, .1, 0), t) for t in (3, 12, 17, 22)] == [True, False, True, True]
    assert [f.gone("b", (3, .1, 0), t) for t in (3, 12, 17, 22)] == [True, False, False, True]


@pytest.mark.parametrize("off", ["removed", "faded", "never on"])
@pytest.mark.parametrize("do", [False, True])
def test_a_shape_brings_back_no_solid_it_goes_along_with(built, scene, off, do) -> None:
    a, b, plane = P.Sphere(key="a"), P.Sphere(key="b").shift((3, 0, 0)), P.HalfSpace(P.UP)
    a.cut_by(plane)
    scene.add(*([b] if off == "never on" else [a, b]))
    scene.wait(.5)
    if off == "removed":
        scene.remove(a)
    elif off == "faded":
        scene.play(P.FadeOut(a), run_time=.5)
    scene.wait(.5)
    with pytest.raises(DiagnosticError, match="goes along with <.*key='a'>, which is not in the film for as long"):
        if do:
            scene.play(P.Do(b.cut_by, plane), P.Wait(.5))
        else:
            b.cut_by(plane)
            scene.wait(.5)
        built(scene=scene)


def test_a_solid_cut_while_it_is_off_the_film_comes_back_with_its_own_line(built, scene) -> None:
    a, plane = P.Sphere(key="a"), P.HalfSpace(P.UP)
    a.cut_by(plane)
    scene.add(a)
    scene.wait(.5)
    scene.remove(plane, a)
    scene.wait(.5)
    a.cut_by(plane)
    scene.wait(.5)
    scene.add(a)
    scene.wait(.5)
    f = built(scene=scene)
    assert [f.shown("a", t) for t in (3, 7, 12, 17)] == [True, False, False, True]
    assert f.gone("a", (0, .1, 0), 17)


@pytest.mark.parametrize("along", [True, False])
@pytest.mark.parametrize("play", [True, False], ids=["play", "timeline"])
def test_a_do_brings_a_shape_back_that_its_play_took_off(built, scene, along, play) -> None:
    head, plane = P.Sphere(key="it"), P.HalfSpace(P.UP)
    head.cut_by(plane, goes_along=along)
    scene.add(head)
    items = P.Sequential(P.Wait(1), P.FadeOut(plane), P.Wait(1), P.Do(head.cut_by, plane, goes_along=along), P.Wait(1),
                         P.Do(head.cut_by, plane, goes_along=along), P.Wait(1))
    if play:
        scene.play(items)
    else:
        scene.timeline = items
    f = built(scene=scene)
    assert [f.gone("it", (0, .1, 0), t) for t in (5, 25, 35, 45)] == [True, False, True, True]


def test_what_moves_the_shape_leaves_where_the_solid_stands_known(built, scene) -> None:
    head, plane = P.Sphere(key="it").shift((1, 0, 0)), P.HalfSpace(P.RIGHT)
    group = P.Group(head)
    head.cut_by(plane)
    scene.add(group)
    turn = lambda m, dt: m.shift(dt * P.LEFT)  # noqa: E731
    plane.add_updater(turn)
    scene.wait(1)
    assert np.allclose(head.get_center(), (1, 0, 0)) and np.allclose(group.get_center(), (1, 0, 0)) and head.width == pytest.approx(2)
    plane.clear_updaters()
    mark = P.Dot3D().next_to(head, P.UP, buff=0)
    assert np.allclose(mark.get_center(), (1, 1.08, 0))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        plane.get_center()


@pytest.mark.parametrize("moved", [False, True])
def test_a_shape_that_shrinks_leaves_where_the_solid_stands_known(built, scene, moved) -> None:
    head, box = P.Sphere(key="it"), P.Box(1, 1, 1).shift((1, 1, 1))
    head.cut_by(box)
    scene.add(head)
    scene.wait(.5)
    if moved:
        scene.play(head.animate.shift((1, 0, 0)), run_time=.5)
    scene.play(P.ShrinkToCenter(box), run_time=.5)
    x = 1 if moved else 0
    assert np.allclose(head.get_center(), (x, 0, 0)) and np.allclose(P.Dot3D().next_to(head, P.UP, buff=0).get_center(), (x, 1.08, 0))
    head.cut_by(P.HalfSpace(P.RIGHT))
    scene.play(head.animate.shift((0, 1, 0)), run_time=.5)
    assert np.allclose(head.get_center(), (x, 1, 0))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN.*copy"):  # which has the box too
        head.copy()
    f = built(scene=scene)
    assert f.gone("it", (x + .1, 1, 0), -1) and not f.gone("it", (x - .1, 1, 0), -1)


def test_a_part_is_cut_and_made_whole_over_and_over_by_one_shape(built, scene) -> None:
    a, b, plane = P.Sphere(key="a"), P.Sphere(key="b").shift((3, 0, 0)), P.HalfSpace(P.UP, at=P.ORIGIN)
    group = P.Group(a, b)
    scene.add(group)
    scene.wait(.5)
    for _ in range(5):
        group.cut_by(plane)
        scene.wait(.5)
        a.cut_by(None)
        scene.wait(.5)
    f = built(scene=scene)
    for k in range(5):
        assert f.gone("a", (0, .1, 0), 10 * k + 7) and not f.gone("a", (0, .1, 0), 10 * k + 12)
        assert f.gone("b", (3, .1, 0), 10 * k + 7) and f.gone("b", (3, .1, 0), 10 * k + 12)


def test_a_mesh_given_over_time_is_not_cut_yet(tmp_path, monkeypatch):
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path))
    cloth = P.Mesh.from_samples(12, np.zeros((3, 3, 3)) + np.eye(3), [(0, 1, 2)])
    with pytest.raises(DiagnosticError, match="points are given over time"):
        cloth.cut_by(P.HalfSpace(P.UP))
