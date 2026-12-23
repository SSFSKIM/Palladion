"""Turning 3D objects about any axis: `.animate.rotate(angle, axis)`, `flip`, `Rotate`, alone, in groups and inside the
objects that hold them, against the turn worked out here from where each part stood when the animation began."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests import golden
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.rate import linear

LAST = 12


class Film:
    def __init__(self, pld_ir, tmp_path, *shown):  # noqa: F811
        self.args, self.scene = (pld_ir, tmp_path), P.Scene(fps=LAST)
        self.scene.add(*shown)

    def __call__(self, *acts):
        self.scene.timeline = P.Sequential(P.Wait(.25), *acts, P.Wait(.25))
        pld, tmp = self.args
        self.ev = golden.Evaluated(pld, self.scene, tmp)
        return self

    def world(self, key, frame):
        w = np.array([float.fromhex(v) for v in self.ev.node(key, frame)["world"]]).reshape(4, 4).T
        return w[:3, :3], w[:3, 3]


@pytest.fixture
def film(pld_ir, tmp_path):  # noqa: F811
    return lambda *shown: Film(pld_ir, tmp_path, *shown)


def turn(axis, angle):
    x, y, z = np.asarray(axis, float) / np.linalg.norm(axis)
    K = np.array([[0, -z, y], [z, 0, -x], [-y, x, 0]])
    return np.identity(3) + math.sin(angle) * K + (1 - math.cos(angle)) * K @ K


def same(got, want):
    np.testing.assert_allclose(got[0], want[0], atol=1e-9)
    np.testing.assert_allclose(got[1], want[1], atol=1e-9)


def test_a_solid_turns_about_an_axis_while_it_moves_straight_and_grows(film) -> None:
    box = P.Box(1, 2, 3, key="it").move_to((1, 2, 3))
    f = film(box)(box.animate(rate_func=linear).rotate(2., axis=(1, 1, 0)).shift((0, 0, 4)).scale(3))
    M, c = f.world("it", 0)
    for k in range(LAST + 1):
        r = k / LAST
        same(f.world("it", 3 + k), ((1 + 2 * r) * turn((1, 1, 0), 2 * r) @ M, c + r * np.array((0, 0, 4))))


def test_a_move_written_before_the_turn_goes_the_same_straight_way(film) -> None:
    box = P.Box(1, 2, 3, key="it").move_to((1, 2, 3))
    f = film(box)(box.animate(rate_func=linear).shift((0, 0, 4)).rotate(2., axis=P.RIGHT))
    M, c = f.world("it", 0)
    same(f.world("it", 3 + LAST // 2), (turn(P.RIGHT, 1) @ M, c + (0, 0, 2)))


def test_turns_about_two_axes_are_one_turn_that_ends_as_they_do(film) -> None:
    cone = P.Cone(key="it").move_to((1, 0, 0))
    f = film(cone)(cone.animate.rotate(1., axis=P.RIGHT, about_point=P.ORIGIN).rotate(-2., axis=P.UP, about_point=P.ORIGIN))
    M, c = f.world("it", 0)
    R = turn(P.UP, -2) @ turn(P.RIGHT, 1)
    same(f.world("it", 3 + LAST), (R @ M, R @ c))
    for k in range(LAST):  # rigid all the way
        A = f.world("it", 3 + k)[0]
        np.testing.assert_allclose(A.T @ A, M.T @ M, atol=1e-9)


def test_turns_about_one_axis_add_up_past_a_whole_turn(film) -> None:
    box = P.Cube(key="it")
    f = film(box)(box.animate(rate_func=linear).rotate(4., axis=P.RIGHT).rotate(-4., axis=P.LEFT))
    M, c = f.world("it", 0)
    same(f.world("it", 3 + LAST // 4), (turn(P.RIGHT, 2) @ M, c))


def test_a_second_turn_and_a_place_are_measured_on_the_solid_as_the_first_turn_leaves_it(film) -> None:
    cone = P.Cone(1, 2, key="it")
    f = film(cone)(cone.animate.rotate(P.PI / 2, axis=P.RIGHT, about_edge=P.IN).move_to((5, 0, 0), aligned_edge=P.LEFT))
    M, _ = f.world("it", 0)
    # the tip now points along -y: from x = -1 to 1, y from -1 to 1 about the middle of its height
    same(f.world("it", 3 + LAST), (turn(P.RIGHT, P.PI / 2) @ M, (6, 0, 0)))


def test_an_arrow_turned_and_then_put_beside_a_point(film) -> None:
    arrow = P.Arrow3D((0, 0, 0), (2, 0, 0), thickness=.1, base_radius=.2, key="it")
    f = film(arrow)(arrow.animate.rotate(P.PI / 2, axis=P.DOWN).move_to((3, 0, 0), aligned_edge=P.IN))
    _, tip = f.world("tip", 3 + LAST)
    np.testing.assert_allclose(tip, (3, 0, 2 - .3), atol=1e-9)  # the foot of its cone


def test_a_solid_turned_over_turns_about_out_after_that(film) -> None:
    box = P.Box(1, 2, 3, key="it")
    f = film(box)(P.Rotate(box, 1., axis=P.RIGHT), box.animate.rotate(1.), P.Rotate(box, 1.))
    M, c = f.world("it", 0)
    same(f.world("it", 3 + 3 * LAST), (turn(P.OUT, 2) @ turn(P.RIGHT, 1) @ M, c))


def test_a_flat_shape_and_a_solid_in_a_group_turn_together(film) -> None:
    flat, box = P.Square(1, key="flat").shift((1, 0, 0)), P.Cube(1, key="it").move_to((1, 0, 0))
    both = P.Group(flat, box)
    f = film(both)(both.animate(rate_func=linear).rotate(P.PI / 2, about_point=P.ORIGIN).shift((0, 2, 1)))
    for k in range(LAST + 1):
        np.testing.assert_allclose(f.world("it", 3 + k)[1], np.unique(f.ev.points("flat", 3 + k).round(9), axis=0).mean(0),
                                   atol=1e-8)


def test_a_group_turns_as_one(film) -> None:
    a, b = P.Sphere(key="a").move_to((2, 0, 0)), P.Cylinder(key="b", direction=P.RIGHT).move_to((-2, 0, 1))
    both = P.Group(a, b)
    f = film(both)(both.animate(rate_func=linear).rotate(P.PI, axis=P.UP, about_point=(0, 0, 1)))
    for key in "ab":
        M, c = f.world(key, 0)
        for k in (0, 5, LAST):
            R = turn(P.UP, P.PI * k / LAST)
            same(f.world(key, 3 + k), (R @ M, (0, 0, 1) + R @ (c - (0, 0, 1))))


@pytest.mark.parametrize("play", [lambda m, c: m.animate(rate_func=linear).rotate(1.5, axis=(1, 2, 0), about_point=c),
                                  lambda m, c: P.Rotate(m, 1.5, axis=(1, 2, 0), about_point=c, rate_func=linear)],
                         ids=["animate", "Rotate"])
@pytest.mark.parametrize("moved_before", [False, True])
def test_a_part_turns_in_the_scenes_directions_however_its_owner_stands(film, play, moved_before) -> None:
    arrow = P.Arrow3D((0, 0, 0), (2, 0, 0), key="arrow").rotate(.7, axis=(0, 1, 1)).scale(1.5).shift((1, 0, 2))
    first = [arrow.animate.rotate(1., axis=P.RIGHT).scale(.5)] if moved_before else []
    f = film(arrow)(*first, play(arrow.tip, (1, 1, 1)))
    start = 3 + LAST * len(first)
    M, c = f.world("tip", start)
    rod = f.world("rod", start)
    for k in (0, 4, LAST):
        R = turn((1, 2, 0), 1.5 * k / LAST)
        same(f.world("tip", start + k), (R @ M, (1, 1, 1) + R @ (c - (1, 1, 1))))
        same(f.world("rod", start + k), rod)


@pytest.mark.parametrize("by_clip", [False, True])
def test_a_part_of_a_mirrored_owner_turns_the_way_it_is_told(film, by_clip) -> None:
    arrow = P.Arrow3D((0, 0, 0), (2, 0, 0), key="arrow").rotate(.7, axis=(0, 1, 1))
    first = [arrow.animate.scale(-1, about_point=(0, 1, 0))] if by_clip else []
    if not by_clip:
        arrow.stretch(-1, 0)
    f = film(arrow)(*first, P.Rotate(arrow.tip, 1.5, axis=(1, 2, 0), about_point=(1, 1, 1), rate_func=linear))
    start = 3 + LAST * len(first)
    M, c = f.world("tip", start)
    assert np.linalg.det(M) < 0
    R = turn((1, 2, 0), 1.5)
    same(f.world("tip", start + LAST), (R @ M, (1, 1, 1) + R @ (c - (1, 1, 1))))


def test_a_solid_turned_about_out_may_be_drawn_out_in_depth_after_that(film) -> None:
    box = P.Box(1, 2, 3, key="it")
    f = film(box)(P.Rotate(box, 1.), box.animate.stretch(2., 2))
    M, c = f.world("it", 0)
    same(f.world("it", 3 + 2 * LAST), (np.diag((1, 1, 2)) @ turn(P.OUT, 1) @ M, c))
    tilted = P.Box(1, 2, 3)
    with pytest.raises(NotImplementedError, match="out of the plane"):
        film(tilted)(P.Rotate(tilted, 1., axis=P.UP), tilted.animate.stretch(2., 2))


def test_an_owner_and_its_part_in_one_chain(film) -> None:
    arrow = P.Arrow3D((0, 0, 0), (2, 0, 0), key="arrow")
    act = arrow.animate.rotate(1., axis=P.UP, about_point=P.ORIGIN)
    f = film(arrow)(act)
    (M, c), R = f.world("tip", 0), turn(P.UP, 1)
    same(f.world("tip", 3 + LAST), (R @ M, R @ c))


def test_a_solid_flipped_turns_over(film) -> None:
    cone = P.Cone(key="it").move_to((1, 0, 0))
    f = film(cone)(cone.animate(rate_func=linear).flip(P.RIGHT))
    M, c = f.world("it", 0)
    same(f.world("it", 3 + LAST // 2), (turn(P.RIGHT, P.PI / 2) @ M, c))


def test_a_part_of_an_owner_stretched_unevenly_does_not_turn() -> None:
    arrow = P.Arrow3D(key="arrow").stretch(2., 0)
    scene = P.Scene()
    scene.add(arrow)
    scene.timeline = P.Sequential(P.Rotate(arrow.tip, 1., axis=P.UP))
    with pytest.raises(NotImplementedError, match="drawn inside <Arrow3D.*stretched unevenly"):
        scene.to_wire()


@pytest.mark.parametrize("axis", [0, 2])
def test_nor_beside_a_stretch_of_its_owner(axis) -> None:
    arrow = P.Arrow3D(key="arrow")
    scene = P.Scene()
    scene.add(arrow)
    scene.timeline = P.Parallel(arrow.animate.stretch(2., axis), P.Rotate(arrow.tip, 1., axis=P.UP))
    with pytest.raises(NotImplementedError, match="Rotate turns .*drawn inside Arrow3D.*stretches"):
        scene.to_wire()


def test_a_flat_shape_on_a_card_stays_on_it() -> None:
    square = P.Square()
    card = P.InWorld(square)
    scene = P.Scene()
    scene.add(card)
    scene.timeline = P.Sequential(square.animate.rotate(1., axis=P.UP))
    with pytest.raises(NotImplementedError, match="turn the card"):
        scene.to_wire()
