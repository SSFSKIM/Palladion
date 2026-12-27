"""`x.placement` and `set(placement=...)`: an object goes back to where it stood, whatever moved it since."""

from __future__ import annotations

import random

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.ink import ink
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


@pytest.fixture
def film(tmp_path, pld_ir):  # noqa: F811
    return lambda scene: _run(scene, tmp_path, pld_ir)


def world(ev, key, frame) -> np.ndarray:
    return np.array([float.fromhex(v) for v in ev.node(key, frame)["world"]])


def middle(ev, key, frame) -> np.ndarray:
    p = ev.points(key, frame)
    return (p.min(axis=0) + p.max(axis=0)) / 2


def same_place(ev, keys, a, b) -> None:
    for key in keys:
        np.testing.assert_allclose(world(ev, key, a), world(ev, key, b), atol=1e-5, err_msg=key)


def square(key="a") -> P.Square:
    return P.Square(1., key=key)


def some_things(kind):
    """An object, and the keys of what is drawn in it."""
    if kind == "a shape":
        return square().rotate(.3).shift(2 * P.RIGHT), "a"
    if kind == "a group":
        return P.VGroup(square().shift(2 * P.RIGHT), P.VGroup(P.Circle(.4, key="b"))), "ab"
    if kind == "a layout":
        grid = P.Grid(columns=2, column_gap=.3)
        for key in "ab":
            grid.add(square(key))
        return P.Group(grid).shift(P.UP), "ab"
    if kind == "axes":
        ax = P.Axes(x_range=(0, 3), y_range=(0, 3), x_length=3, y_length=3)
        ax.add(P.Dot(ax.c2p(1, 1), key="a"))
        return ax, "a"
    if kind == "a text":
        return P.Text("home", key="a").shift(P.LEFT), "a"
    assert kind == "a solid"
    return P.Cube(key="a").shift(P.RIGHT), "a"


KINDS = "a shape", "a group", "a layout", "axes", "a text", "a solid"


@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("seed", [0, 1, 2, 5])  # (5: a first move of a shape that takes no time)
def test_it_goes_back_whatever_moved_it(film, kind, seed):
    rng = random.Random(f"{kind} {seed}")
    x, keys = some_things(kind)
    scene = P.Scene(fps=10)
    scene.add(x)
    scene.wait(.1)  # so that a first move that takes no time doesn't have it elsewhere in the first frame
    home, moves = x.placement, [
        lambda: x.animate.shift(rng.uniform(-2, 2) * P.RIGHT + P.UP),
        lambda: x.animate.scale(rng.choice((.4, 1.7))),
        lambda: x.animate.scale(.6).to_corner(P.UL),
        lambda: P.Rotate(x, rng.uniform(-3, 3)),
        lambda: P.Rotate(x, 2., about_point=P.ORIGIN),
        lambda: x.animate.place_in(P.Area(-3, 0, 0, 2)),
        lambda: x.animate(run_time=0).shift(P.DOWN)]
    for move in rng.sample(moves[:-2] if kind in ("a layout", "axes") else moves, 4):
        try:
            scene.play(move())
        except (NotImplementedError, DiagnosticError) as e:  # a placement in an area is refused after a turn of some kinds
            assert isinstance(e, NotImplementedError) or "is turned, not by a quarter turn" in str(e)
    scene.play(x.animate.set(placement=home))
    scene.wait(.2)
    ev = film(scene)
    same_place(ev, keys, 0, len(ev.frames) - 1)


@pytest.mark.parametrize("kind", KINDS)
def test_at_a_line_after_a_play_it_is_there_at_once(film, kind):
    x, keys = some_things(kind)
    scene = P.Scene(fps=10)
    scene.add(x)
    home = x.placement
    scene.play(x.animate.scale(.5).shift(P.UP))
    scene.play(P.Rotate(x, 1.))
    away = x.placement
    scene.wait(.1)
    x.set(placement=home)
    scene.wait(.3)
    x.placement = away
    scene.wait(.3)
    x.shift(P.RIGHT)
    x.placement = home
    scene.wait(.3)
    ev = film(scene)
    for frame, same in ((21, 0), (24, 20), (27, 0)):
        same_place(ev, keys, same, frame)


def test_what_changed_inside_stays_changed(film):
    x, _ = some_things("a layout")
    a = x[0][0]
    scene = P.Scene(fps=10)
    scene.add(x)
    home = x.placement
    scene.play(x.animate.scale(.5).to_corner(P.UL))
    scene.play(a.animate.scale(2))
    scene.play(x.animate.set(placement=home))
    ev = film(scene)
    last = len(ev.frames) - 1
    same_place(ev, "b", 0, last)
    assert np.ptp(ev.points("a", last)[:, 0]) == pytest.approx(2 * np.ptp(ev.points("a", 0)[:, 0]), abs=1e-4)


@pytest.mark.parametrize("kind", ["a layout", "axes"])
def test_a_part_goes_back_in_what_holds_it(film, kind):
    """Its place is among the others, wherever the whole has gone since."""
    x, _ = some_things(kind)
    whole = x if kind == "axes" else x[0]
    part = x.submobjects[-1] if kind == "axes" else whole[0]
    scene = P.Scene(fps=10)
    scene.add(x)
    home, there = part.placement, whole.placement
    scene.play(part.animate.shift(P.UP).scale(.5))
    scene.play(whole.animate.scale(.5).shift(2 * P.LEFT))
    scene.play(part.animate.set(placement=home))
    scene.play(whole.animate.set(placement=there))
    ev = film(scene)
    same_place(ev, "a", 0, len(ev.frames) - 1)


def test_it_goes_straight_and_the_short_way_round(film):
    """The members of a group keep together on the way."""
    a, b = square().shift(2 * P.RIGHT), square("b").shift(3 * P.RIGHT)
    group, scene = P.VGroup(a, b), P.Scene(fps=20)
    scene.add(group)
    home = group.placement
    scene.play(P.Rotate(group, 1.5 * P.PI), run_time=.5)
    scene.play(group.animate.shift(4 * P.LEFT + 2 * P.UP).scale(.5), run_time=.5)
    scene.play(group.animate(rate_func=P.linear).set(placement=home))
    ev = film(scene)
    n = len(ev.frames) - 1
    start, end = ((middle(ev, "a", f) + middle(ev, "b", f)) / 2 for f in (n - 20, n))
    for f in range(n - 20, n + 1):
        t = (f - n + 20) / 20
        one, two = middle(ev, "a", f), middle(ev, "b", f)
        np.testing.assert_allclose((one + two) / 2, start + t * (end - start), atol=1e-4)
        assert np.linalg.norm(two - one) == pytest.approx(.5 + .5 * t, abs=1e-4)
        assert np.arctan2(*(two - one)[1::-1]) == pytest.approx(-.5 * P.PI * (1 - t), abs=1e-4)  # a quarter, not three


@pytest.mark.parametrize("together", [True, False, "at a line"])
def test_what_follows_a_value_goes_on_following_it(film, together):
    t, a = P.ValueTracker(0.), square()
    a.move_to((t.value, 0, 0))
    scene = P.Scene(fps=10)
    scene.add(a)
    home = a.placement
    scene.play(a.animate.shift(2 * P.UP).scale(.5))
    scene.play(P.Rotate(a, 1.))
    if together == "at a line":
        a.placement = home
    else:
        scene.play(a.animate.set(placement=home), *[t.animate.set_value(2)] * together)
    scene.play(t.animate.set_value(3))
    ev = film(scene)
    last = len(ev.frames) - 1
    np.testing.assert_allclose(world(ev, "a", last) - world(ev, "a", 0), [0.] * 12 + [3., 0., 0., 0.], atol=1e-5)


def test_what_a_value_turns_goes_on_turning(film):
    t, a = P.ValueTracker(0.), square()
    a.rotate(t.value).shift(P.RIGHT)
    scene = P.Scene(fps=10)
    scene.add(a)
    home = a.placement
    scene.play(P.Sequential(a.animate.scale(.5).shift(P.UP), a.animate.set(placement=home)))
    scene.play(t.animate.set_value(1.))
    ev = film(scene)
    p, q = (ev.points("a", f)[0] - middle(ev, "a", f) for f in (0, len(ev.frames) - 1))
    np.testing.assert_allclose(middle(ev, "a", len(ev.frames) - 1), [1, 0, 0], atol=1e-5)
    np.testing.assert_allclose(q[:2], [np.cos(1) * p[0] - np.sin(1) * p[1], np.sin(1) * p[0] + np.cos(1) * p[1]], atol=1e-5)


@pytest.mark.parametrize("during", [lambda a: a.animate.shift(P.UP), lambda a: P.Rotate(a, 1.),
                                    lambda a: a.animate.scale(.5)])
@pytest.mark.parametrize("starts", [1., 1.5])
def test_it_ends_there_whatever_else_moves_it_meanwhile(film, during, starts):
    a, scene = square(), P.Scene(fps=10)
    scene.add(a)
    home = a.placement
    scene.play(a.animate.shift(3 * P.RIGHT).scale(2))
    scene.play(during(a).at(1.), a.animate.set(placement=home).at(starts))
    scene.wait(.2)
    ev = film(scene)
    same_place(ev, "a", 0, len(ev.frames) - 1)


def _follows(during, starts):
    t, a, scene = P.ValueTracker(0.), square(), P.Scene(fps=10)
    a.move_to((t.value, 0, 0))
    scene.add(a)
    home = a.placement
    scene.play(a.animate.shift(3 * P.UP).scale(2))
    scene.play(during(a).at(1.), a.animate.set(placement=home).at(starts))
    scene.play(t.animate.set_value(3))
    return scene


@pytest.mark.parametrize("during", [lambda a: P.Rotate(a, 1.), lambda a: a.animate.scale(.5)])
@pytest.mark.parametrize("starts", [1., 1.5])
def test_what_follows_a_value_ends_there_too_and_goes_on_following_it(film, during, starts):
    ev = film(_follows(during, starts))
    last = len(ev.frames) - 1
    np.testing.assert_allclose(world(ev, "a", last) - world(ev, "a", 0), [0.] * 12 + [3., 0., 0., 0.], atol=1e-5)


@pytest.mark.parametrize("starts", [1., 1.5])
def test_what_follows_a_value_is_not_put_back_while_something_else_moves_its_place(starts):
    with pytest.raises(DiagnosticError, match="its translation follows a value.*Put the two in a Sequential"):
        _follows(lambda a: a.animate.shift(P.UP), starts).to_wire()


def test_the_placement_of_a_copy_and_of_a_shape_alike(film):
    a, scene = square().rotate(.2), P.Scene(fps=10)
    small, other = a.copy().scale(.4).rotate(1.).to_corner(P.UL), square("b").scale(2).shift(3 * P.RIGHT)
    scene.add(a, other)
    first, second = a.placement, other.placement
    scene.play(a.animate.set(placement=small.placement))
    np.testing.assert_allclose(a.get_center(), small.get_center(), atol=1e-6)
    assert a.width == pytest.approx(small.width)
    scene.play(a.animate.set(placement=second), other.animate.set(placement=first))
    ev = film(scene)
    last = len(ev.frames) - 1
    np.testing.assert_allclose(ev.points("a", last), ev.points("b", 0), atol=1e-4)
    np.testing.assert_allclose(ev.points("b", last), ev.points("a", 0), atol=1e-4)


def test_members_that_came_and_went(film):
    a, b, c = square().shift(2 * P.RIGHT), square("b").shift(3 * P.RIGHT + P.UP), square("c").shift(4 * P.RIGHT)
    group, scene = P.VGroup(a, b), P.Scene(fps=10)
    home = group.placement
    group.add(c)
    group.remove(b)
    scene.add(group, b)
    scene.play(group.animate.scale(.5).shift(3 * P.LEFT))
    scene.play(P.Rotate(group, 1.))
    scene.play(group.animate.set(placement=home))
    ev = film(scene)
    same_place(ev, "abc", 0, len(ev.frames) - 1)  # the newcomer goes along, the one that left stands still


def test_a_group_with_a_label_kept_beside_a_part_of_it(film):
    a, b = square().shift(P.RIGHT), square("b")
    b.always.next_to(a, P.UP)
    group, scene = P.VGroup(a, b), P.Scene(fps=10)
    scene.add(group)
    home = group.placement
    scene.play(group.animate.scale(.5).shift(2 * P.LEFT))
    scene.play(P.Rotate(group, 1.))
    scene.play(group.animate.set(placement=home))
    group.shift(P.DOWN)
    group.placement = home
    scene.wait(.2)
    ev = film(scene)
    last = len(ev.frames) - 1
    same_place(ev, "ab", 0, last)
    same_place(ev, "ab", 0, last - 2)
    for f in range(20, last):  # beside it all the way
        assert middle(ev, "b", f)[0] == pytest.approx(middle(ev, "a", f)[0], abs=1e-3)


@pytest.mark.parametrize("moved", ["before", "after", "both"])
@pytest.mark.parametrize("move", ["a shift", "a turn"])
def test_a_layout_one_of_whose_items_a_morph_has_changed(film, move, moved):
    """It is drawn as its items from then on: they go back with it, and the new one where it is among them."""
    x, _ = some_things("a layout")
    scene = P.Scene(fps=10)
    scene.add(x, P.Dot(x.live.get_corner(P.UR), key="corner"))
    home = x.placement

    def go():
        scene.play(x.animate.scale(.5).shift(3 * P.RIGHT) if move == "a shift" else P.Rotate(x, 1., about_point=P.LEFT))

    if moved != "after":
        go()
    scene.play(P.Transform(x[0][1], x[0][1].copy().scale(.6)))
    if moved != "before":
        go()
    scene.play(x.animate.set(placement=home))
    scene.wait(.2)
    ev = film(scene)
    last = len(ev.frames) - 1
    same_place(ev, "a", 0, last)
    np.testing.assert_allclose(middle(ev, "corner", last), middle(ev, "corner", 0) - [.2, 0, 0], atol=1e-4)  # it is smaller


def test_a_member_a_morph_has_changed_goes_along_with_the_others(film):
    a, b = square().shift(2 * P.RIGHT), square("b").shift(4 * P.RIGHT)
    group, scene = P.VGroup(a, b), P.Scene(fps=10)
    scene.add(group, P.Dot(group.live.get_left(), key="edge"))
    home = group.placement
    scene.play(group.animate.scale(.5).shift(3 * P.LEFT))
    scene.play(P.Transform(a, a.copy().scale(.5)))
    scene.play(group.animate.set(placement=home))
    ev = film(scene)
    last = len(ev.frames) - 1
    same_place(ev, "b", 0, last)
    np.testing.assert_allclose(middle(ev, "edge", last), [1.75, 0, 0], atol=1e-4)  # half as large, where it was


def test_a_placement_taken_after_a_member_was_replaced(film):
    """It is that of what stands in the group then."""
    a, b, new = square(), square("b").shift(2 * P.RIGHT), square("new").scale(.5).shift(2 * P.RIGHT)
    group, scene = P.VGroup(b, a), P.Scene(fps=10)
    scene.add(group)
    scene.play(P.ReplacementTransform(b, new))
    scene.play(group.animate.shift(P.UP))
    home = group.placement
    scene.play(group.animate.scale(.5).shift(P.LEFT))
    scene.play(group.animate.set(placement=home))
    ev = film(scene)
    same_place(ev, ["a", "new"], 20, len(ev.frames) - 1)


def test_it_leaves_no_turn_behind_where_nothing_turned(film):
    """A stretch of what a play has turned is a lean, and refused."""
    a, scene = square(), P.Scene(fps=10)
    scene.add(a)
    home = a.placement
    scene.play(a.animate.shift(P.UP))
    scene.play(a.animate.set(placement=home))
    scene.play(a.animate.stretch(2, 0))
    ev = film(scene)
    assert np.ptp(ev.points("a", len(ev.frames) - 1), axis=0)[:2] == pytest.approx([2, 1], abs=1e-4)


def test_before_the_film():
    a, twin = square().shift(P.RIGHT), square("b")
    group = P.VGroup(a, P.Text("one").shift(P.UP))
    home, was = group.placement, [m.get_center() for m in group]
    group.scale(3).rotate(1.).shift(P.UP)
    a.stretch(2, 0)
    group.set(placement=home)
    np.testing.assert_allclose([m.get_center() for m in group], was, atol=1e-6)
    np.testing.assert_allclose(a.get_vertices(), square().shift(P.RIGHT).get_vertices(), atol=1e-9)
    twin.set(placement=a.rotate(.4).placement)
    np.testing.assert_allclose(twin.get_vertices(), a.get_vertices(), atol=1e-9)


def test_before_the_film_in_space_and_beside_what_it_follows():
    a, b = square(), square("b")
    home, was = a.placement, a.get_vertices()
    a.rotate(1., axis=P.UP).rotate(.4, axis=P.RIGHT)
    np.testing.assert_allclose(a.set(placement=home).get_vertices(), was, atol=1e-8)
    b.always.next_to(a, P.UP)
    group = P.VGroup(a, b)
    home, was = group.placement, b.node.base("translation")
    group.scale(2).rotate(.3).shift(P.UP)
    group.set(placement=home)
    np.testing.assert_allclose(a.get_vertices(), square().get_vertices(), atol=1e-8)
    assert str(b.node.base("translation")) == str(was)


def test_what_came_to_stand_in_another_place():
    ax = P.Axes(x_range=(0, 3), y_range=(0, 3), x_length=3, y_length=3).scale(.5).shift(P.RIGHT)
    t = P.Text("one").shift(P.LEFT)
    home, was = t.placement, t.get_center()
    ax.add(t)
    t.shift(P.UP)
    np.testing.assert_allclose(t.set(placement=home).get_center(), was, atol=1e-9)
    s = P.Text("two").shift(P.LEFT)
    home = s.placement
    P.Flex().add(s)
    with pytest.raises(ValueError, match="stood by itself when .* stands in <Flex> now"):
        s.set(placement=home)


@pytest.mark.parametrize("do, says", [
    (lambda a: a.set(placement=P.Circle().placement), "two drawings"),
    (lambda a: a.set(placement=P.UP), "takes a placement"),
    (lambda a: a.live.placement, "on a line of the script"),
    (lambda a: a.animate.shift(P.UP).set(placement=a.placement), "leave the move out"),
    (lambda a: a.animate.set(placement=a.placement).shift(P.UP), "an animation of its own after this one"),
    (lambda a: P.Text("one").set(placement=P.Text("two").placement), r"match_height\(b\).move_to\(b\)"),
    (lambda a: (lambda f, b: f.add(a, b) and a.set(placement=b.placement))(P.Flex(), square("b")), r"a place of its own in <Flex>"),
    (lambda a: (lambda e: e[0].set(placement=e[2].placement))(P.MathTex("a", "+", "a")), r"a\.animate\.move_to\(b\)"),
    (lambda a: a.live.set(placement=a.placement), "at each instant")])
def test_what_it_refuses(do, says):
    with pytest.raises((NotImplementedError, TypeError, ValueError), match=says):
        do(square())


@pytest.mark.parametrize("make", [lambda: square(), lambda: P.Text("one"), lambda: P.VGroup(square(), P.Text("two"))])
def test_what_a_transform_drew_as_another_object_is_refused(make):
    x, scene = make(), P.Scene(fps=10)
    home = x.placement
    scene.add(x)
    scene.play(P.Transform(x, P.Circle()))
    with pytest.raises(NotImplementedError, match=r"drawn as another object since .* `ReplacementTransform\(x, y\)`"):
        scene.play(x.animate.set(placement=home))
        scene.to_wire()


def test_a_shape_stretched_in_a_turn_since_leans_back(film):
    a, scene = square(), P.Scene(fps=10)
    a.rotate(.4).shift(P.RIGHT)
    home, there = a.placement, np.array(a.get_vertices(), dtype=float)
    a.rotate(.5).stretch(2, 0).shift(P.UP)
    b = a.copy()
    b.set(placement=home)
    np.testing.assert_allclose(b.get_vertices(), there, atol=1e-9)
    scene.add(a)
    scene.play(a.animate.set(placement=home))
    ev = film(scene)
    np.testing.assert_allclose(ev.points("a", len(ev.frames) - 1)[::4, :2], there[:, :2], atol=1e-4)


def test_a_group_with_nothing_of_what_it_held():
    group = P.VGroup()
    home = group.placement
    for members in ((), (square(),)):
        group.add(*members)
        with pytest.raises(ValueError, match="holds none of what it held"):
            group.set(placement=home)


def test_a_shape_whose_points_changed_is_refused():
    a = square()
    home = a.placement
    a.apply_function(lambda p: p * (1 + p[1]))
    with pytest.raises(ValueError, match="not by a move, a turn or a size"):
        a.set(placement=home)


def test_a_member_that_replaced_another_goes_back_to_its_own_place(film):
    for how in ("one is left", "at a line", "a group replaced whole", "replaced again", "moved before"):
        a, b, new = square(), square("b").shift(2 * P.RIGHT), square("new").scale(.5).shift(2 * P.RIGHT)
        inside = P.VGroup(b) if how == "a group replaced whole" else b
        group, scene = P.VGroup(a, inside), P.Scene(fps=10)
        scene.add(group)
        if how == "moved before":
            scene.play(group.animate.shift(P.UP))
        scene.play(P.ReplacementTransform(inside, P.VGroup(new) if inside is not b else new))
        scene.wait(.2)
        home, frame = group.placement, 21 if how == "moved before" else 11
        scene.play(new.animate.shift(2 * P.UP).scale(2))
        if how == "at a line":
            group.set(placement=home)
            scene.wait(.2)
        elif how == "replaced again":
            scene.play(P.ReplacementTransform(new, square("last").shift(P.DOWN)))
            scene.play(group.animate.shift(P.UP))
            scene.play(group.animate.set(placement=home))
        else:
            scene.play(group.animate.set(placement=home))
        ev = film(scene)
        last = len(ev.frames) - 1
        same_place(ev, ["a"] if how == "replaced again" else ["a", "new"], frame, last)
        if how == "replaced again":  # it came since, and goes along
            np.testing.assert_allclose(middle(ev, "last", last), [0, -1, 0], atol=1e-4)


def dots(scene, *things, name="dot") -> list:
    """The keys of dots on the corners of `things`, whatever draws them."""
    keys = []
    for i, x in enumerate(things):
        for j, corner in enumerate((P.UL, P.DR)):
            keys.append(f"{name} {i} {j}")
            scene.add(P.Dot(x.live.get_corner(corner), .01, key=keys[-1]))
    return keys


MOVES = {"moved": lambda x: x.animate.shift(2 * P.UP), "sized": lambda x: x.animate.scale(2).shift(P.LEFT),
         "turned": lambda x: P.Rotate(x, 1.2, about_point=P.ORIGIN)}


@pytest.mark.parametrize("move", MOVES)
@pytest.mark.parametrize("which", ["a member", "a group in it", "itself"])
def test_what_a_transform_drew_goes_back_to_where_that_stood(film, which, move):
    a, b, c = square(), square("b").shift(2 * P.RIGHT), square("c").shift(2 * P.RIGHT + P.DOWN)
    inside = P.VGroup(b, c) if which == "a group in it" else b
    group, scene = P.VGroup(a, inside), P.Scene(fps=10)
    x = group if which == "itself" else inside
    scene.add(group)
    keys = dots(scene, a, b, group)
    scene.play(P.Transform(x, x.copy().rotate(.4).scale(.5).shift(P.RIGHT)))
    scene.wait(.2)
    home = group.placement
    scene.play(MOVES[move](x))
    scene.play(group.animate.shift(P.DR))
    scene.play(group.animate.set(placement=home))
    ev = film(scene)
    last = len(ev.frames) - 1
    for key in keys:
        np.testing.assert_allclose(middle(ev, key, last), middle(ev, key, 11), atol=1e-4, err_msg=key)


@pytest.mark.parametrize("seed", range(8))
def test_what_a_transform_drew_goes_back_whatever_moved_it(film, seed):
    rng = random.Random(f"drawn {seed}")
    a, b, c = square(), square("b").shift(2 * P.RIGHT), square("c").shift(2 * P.RIGHT + P.DOWN)
    group, scene = P.VGroup(a, P.VGroup(b, c)), P.Scene(fps=10)
    scene.add(group)
    x = rng.choice((group, b, group[1]))
    to = P.VGroup(*(rng.choice((P.Circle, P.Square, P.Triangle))().scale(rng.uniform(.2, .6)).shift(k * P.RIGHT) for k in range(
        rng.choice((len(x.get_family(recurse=True)) // 2 + 1, 1, 4)) if x is not b else 1)))
    scene.play(P.Transform(x, (to if x is not b else to[0]).rotate(rng.uniform(-1, 1)).shift(rng.uniform(-2, 2) * P.UP)))
    scene.wait(.2)
    home = group.placement
    moves = [lambda x: x.animate.shift(rng.uniform(-2, 2) * P.RIGHT + P.UP), lambda x: x.animate.scale(rng.choice((.4, 1.7))),
             lambda x: P.Rotate(x, rng.uniform(-3, 3)), lambda x: P.Rotate(x, 2., about_point=P.ORIGIN),
             lambda x: x.animate(run_time=0).shift(P.DOWN), lambda x: P.AnimationGroup(P.Rotate(x, 1.), x.animate.scale(.7))]
    for move in rng.sample(moves, 3):
        scene.play(move(rng.choice((x, group))))
    scene.play(group.animate.set(placement=home))
    scene.wait(.2)
    ev = film(scene)
    there, back = (ink(ev, k) for k in (11, len(ev.frames) - 1))
    assert len(there) == len(back)
    for (i, p, look), (j, q, now) in zip(there, back):
        assert i == j
        np.testing.assert_allclose(q, p, atol=1e-4)
        np.testing.assert_allclose(now, look, atol=1e-6)


@pytest.mark.parametrize("to", ["a text", "another number of parts", "a copy"])
def test_each_part_that_a_transform_drew_goes_back(film, to):
    a, b = square(), square("b").shift(2 * P.RIGHT)
    group, scene = P.VGroup(a, b), P.Scene(fps=10)
    scene.add(group)
    keys = dots(scene, group) if to == "another number of parts" else dots(scene, a, b, group)
    scene.play(P.Transform(group, P.VGroup(*[P.Square(.5) for _ in range(3)]).arrange(P.DOWN) if to == "another number of parts"
                           else P.VGroup(P.Circle(.2), P.Text("ab")).arrange(P.UP).set_fill(opacity=0).set_stroke(width=2)
                           if to == "a text" else group.copy().shift(P.UP)))
    scene.wait(.2)
    home = group.placement
    if to == "a copy":  # one of its members by itself, too
        scene.play(b.animate.scale(2).shift(P.LEFT))
        np.testing.assert_allclose(group.get_center(), [.75, 1, 0], atol=1e-9)
    scene.play(P.Rotate(group, 1., about_point=P.ORIGIN))
    scene.play(group.animate.set(placement=home))
    ev = film(scene)
    last = len(ev.frames) - 1
    for key in keys:
        np.testing.assert_allclose(middle(ev, key, last), middle(ev, key, 11), atol=1e-4, err_msg=key)


def test_the_placement_of_what_a_transform_drew_given_to_another(film):
    """It is where that drawing stands, not where the object stood before."""
    group, other = (P.VGroup(square(k), square(m).shift(2 * P.RIGHT)) for k, m in ("ab", "cd"))
    twin, scene = other.copy(), P.Scene(fps=10)
    scene.add(group, other.shift(3 * P.DOWN), twin.shift(3 * P.UP))
    keys = [dots(scene, *x, name=name) for x, name in ((group, "group"), (other, "other"), (twin, "twin"))]
    scene.play(P.Transform(group, group.copy().rotate(.5).shift(P.UP)))
    home = group.placement
    scene.play(other.animate.set(placement=home))
    with pytest.raises(ValueError, match="two drawings"):
        square("one").set(placement=home)
    twin.set(placement=home)
    scene.play(P.Transform(twin, twin.copy().shift(2 * P.LEFT)))
    scene.play(twin.animate.set(placement=home))  # and to what is itself drawn anew
    ev = film(scene)
    for of, frame in ((1, 20), (1, 40), (2, 20), (2, 40)):
        for key, there in zip(keys[of], keys[0], strict=True):
            np.testing.assert_allclose(middle(ev, key, frame), middle(ev, there, 20), atol=1e-4, err_msg=f"{key} {frame}")



@pytest.mark.parametrize("move", [*MOVES, "turned in space", "stretched"])
@pytest.mark.parametrize("line", [False, True])
def test_a_line_after_it_reads_it_where_it_is(film, move, line):
    x, new = P.VGroup(square().shift(P.RIGHT), square("b").shift(P.UP)).shift(P.LEFT), square("new").scale(.5)
    scene = P.Scene(fps=10)
    scene.add(x)
    home, there = x.placement, [m.get_center() for m in x]
    scene.play({**MOVES, "turned in space": lambda x: P.Rotate(x, 1., axis=P.UP),
                "stretched": lambda x: x.animate.stretch(2, 0)}[move](x))
    goes = move in MOVES  # one that came since goes along
    if goes:
        x.add(new)
        scene.add(new)
    if line:
        x.set(placement=home)
    else:
        scene.play(x.animate.set(placement=home))
    np.testing.assert_allclose([m.get_center() for m in x][:2], there, atol=1e-6)
    if goes:
        scene.add(P.Dot(new.get_center(), .01, key="read"))
        scene.wait(.2)
        ev = film(scene)
        last = len(ev.frames) - 1
        np.testing.assert_allclose(middle(ev, "read", last), middle(ev, "new", last), atol=1e-5)


def test_a_group_that_a_transform_drew_and_that_took_a_member_since(film):
    a, b, scene = square(), square("b").shift(2 * P.RIGHT), P.Scene(fps=10)
    group = P.VGroup(a)
    scene.add(group)
    scene.play(P.Transform(group, group.copy().shift(2 * P.UP)))
    np.testing.assert_allclose(group.get_center(), [0, 2, 0], atol=1e-9)
    group.add(b)
    np.testing.assert_allclose(group.get_center(), [1, 1, 0], atol=1e-9)
    home = group.placement
    group.shift(P.LEFT)
    group.set(placement=home)
    np.testing.assert_allclose([m.get_center() for m in group], [[0, 2, 0], [2, 0, 0]], atol=1e-9)
    a.add(P.Dot())
    home = a.placement
    a.shift(P.LEFT)
    a.set(placement=home)
    scene.wait(.2)
    ev = film(scene)
    end = len(ev.frames) - 1
    np.testing.assert_allclose([ev.points(k, end)[:, :2].mean(axis=0) for k in "ab"], [[0, 2], [2, 0]], atol=1e-5)


@pytest.mark.parametrize("live", ["a follower", "a line", "a number"])
def test_a_placement_taken_of_a_group_with_a_live_member_and_one_that_a_transform_drew(film, live):
    a, c, scene = square(), square("c").shift(2 * P.RIGHT), P.Scene(fps=10)
    third = {"a follower": lambda: P.Text("w", key="t").always.next_to(a, P.UP),
             "a line": lambda: P.Line(a.live.get_center(), c.live.get_center(), key="t"),
             "a number": lambda: P.DecimalNumber(a.live.get_x(), key="t").shift(2 * P.UP)}[live]()
    group = P.VGroup(a, third, c)
    scene.add(group)
    keys = dots(scene, a, c)
    scene.play(P.Transform(c, P.Circle(.3).shift(2 * P.RIGHT + P.DOWN)))
    scene.wait(.2)
    home = group.placement
    scene.play(group.animate.shift(P.UP))
    scene.play(c.animate.shift(P.RIGHT))
    scene.play(group.animate.set(placement=home))
    ev = film(scene)
    last = len(ev.frames) - 1
    for key in keys:
        np.testing.assert_allclose(middle(ev, key, last), middle(ev, key, 11), atol=1e-4, err_msg=key)


@pytest.mark.parametrize("paints", [lambda x, s: s.play(x.animate.set_color(P.RED)), lambda x, s: s.play(P.FadeToColor(x, P.RED)),
                                    lambda x, s: s.play(x.animate.set_opacity(.5)), lambda x, s: x.set_color(P.RED)])
def test_a_colour_leaves_where_a_drawn_group_stands_known(paints):
    group, scene = P.VGroup(square(), square("b").shift(2 * P.RIGHT)), P.Scene(fps=10)
    scene.add(group)
    scene.play(P.Transform(group, group.copy().shift(P.UP)))
    paints(group[0], scene)
    np.testing.assert_allclose(group.get_center(), [1, 1, 0], atol=1e-9)
    scene.play(group[0].animate.shift(P.UP))
    np.testing.assert_allclose(group.get_center(), [1, 1.5, 0], atol=1e-9)


@pytest.mark.parametrize("edit", [lambda b, g: b.stretch(1.5, 0), lambda b, g: b.apply_matrix([[1, .5], [0, 1]]),
                                  lambda b, g: b.stretch(1.5, 0).stretch(2, 1), lambda b, g: g.stretch(1.5, 0)])
@pytest.mark.parametrize("line", [False, True])
def test_what_a_line_sheared_since_goes_back(film, edit, line):
    a, b, scene = square(), square("b").shift(2 * P.RIGHT), P.Scene(fps=10)
    group = P.VGroup(a, b)
    scene.add(group)
    keys = dots(scene, a, b)
    home = group.placement
    scene.wait(.2)
    scene.play(P.Rotate(group, .7))
    edit(b, group)
    scene.play(b.animate.shift(P.UP))
    if line:
        group.set(placement=home)
    else:
        scene.play(group.animate.set(placement=home))
    scene.wait(.2)
    ev = film(scene)
    last = len(ev.frames) - 1
    for key in keys:
        np.testing.assert_allclose(middle(ev, key, last), middle(ev, key, 1), atol=1e-4, err_msg=key)


@pytest.mark.parametrize("held", ["held by what a play turned", "turned", "turned in space"])
def test_what_an_edit_leaves_leaned_or_turned_goes_back(film, held):
    """Its turn and its lean too, which no clip says before the edit is written at length."""
    b, scene = square("b"), P.Scene(fps=10)
    layer = P.Layer(b)
    scene.add(layer)
    home = b.placement
    scene.wait(.2)
    scene.play(P.Rotate(layer if held.startswith("held") else b, .7, axis=P.RIGHT + P.UP if "space" in held else P.OUT))
    b.stretch(1.5, 0)
    scene.play(b.animate.stretch(.8, 1))
    scene.play(b.animate.set(placement=home))
    scene.wait(.2)
    ev = film(scene)
    for prop in ("angle", "rotation", "skew", "scale", "translation"):
        np.testing.assert_allclose(ev.prop("b", prop, len(ev.frames) - 1), ev.prop("b", prop, 1), atol=1e-6, err_msg=prop)


def test_what_a_line_made_a_text_of_is_refused():
    x, scene = square(), P.Scene(fps=10)
    scene.add(x)
    home = x.placement
    scene.wait(.2)
    x.become(P.Text("ab"))
    with pytest.raises(NotImplementedError, match="has been drawn as another object since"):
        x.set(placement=home)
