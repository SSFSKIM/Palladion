"""A hand put on a place of its own body lies on the skin there and goes with it."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import grasp, laid
from palladion.figures.figure import Figure

from .test_stage import file  # noqa: F401  (a fixture)

HAND = {"right hand": {"at": "chin"}}


def hand_in(f, S, bone, side="right"):
    """A hand's place and turn as the bone has it."""
    M, H = (S.matrix(b)[0] for b in (bone, f.card.side(f.card.body["hand"], side)))
    return np.linalg.inv(M) @ H


def test_it_goes_with_the_head_wherever_that_turns(file):  # noqa: F811
    f = Figure(file)
    bone = f.card.places["chin"][0]
    still, turned = (hand_in(f, f.act({0: {**HAND, "head": head}}).state(0.0), bone) for head in ({}, {"turn": .3, "nod": -.25}))
    assert np.allclose(still[:3, 3], turned[:3, 3], atol=.012)


@pytest.mark.parametrize("place", ["chin", "mouth", "right cheek", "forehead"])
def test_skin_meets_skin_and_no_finger_goes_in(file, place):  # noqa: F811
    f = Figure(file)
    if place not in f.card.places or (its := laid.lies(f, "right", place)) is None:
        pytest.skip("no such place, or no skin there")
    F, at, joints = its
    hand, p = f.hand("right"), np.array(f.card.places[place][1:], float)
    tris = (laid.skin_there(f, f.card.places[place][0], p, laid.NEAR * grasp._long(hand)) - p) @ F + at
    points = tris.reshape(-1, 3)
    near = min(float(np.linalg.norm(points - s, axis=1).min()) for f_, a in joints.items() for part in grasp._spots(grasp.places(hand, f_, np.asarray(a)[None, :len(hand.bones[f_])])) for s in part[0])
    inside = min(float(np.linalg.norm(points - s, axis=1).min()) for s in hand.inside)
    assert min(near, inside) < .35 * grasp._long(hand)


def test_a_face_is_left_free():
    """Of all ways round, the hand takes one that is over neither eye, though it comes by itself across one."""
    palm, way, p = np.array([0.0, 1, 0]), np.array([.7, 0, .714]), np.array([0.0, -.1, 1.6])
    eyes = [(np.array([x, -.1, 1.52]), laid.OVER_EYE) for x in (.03, -.03)]
    f = laid._leaves_free(eyes, p, palm, way, np.array([.1, 0, 0]), .18, .09, .5)
    assert abs(f[2]) < .5 and f[0] > .8  # level over the brow
    assert np.allclose(laid._leaves_free([], p, palm, way, np.array([.1, 0, 0]), .18, .09, -1.0), way, atol=.06)


def test_a_hand_comes_on_until_its_first_spot_meets_what_is_seen_from_there():
    flat = np.array([[(-1, -1, .5), (1, -1, .5), (0, 1, .5)], [(-1, -1, .9), (0, 1, .9), (1, -1, .9)]], float)  # a sheet, and what lies behind it the other way round
    assert laid._comes_on(flat, np.array([[0.0, 0, 0], [.1, 0, .2]]), np.array([.05, .05]), .02) == pytest.approx(-.25, abs=.005)


def test_what_a_pose_says_of_the_hand_is_done(file):  # noqa: F811
    f = Figure(file)
    values = lambda **how: {c: np.array([v]) for c, v in f.pose({"right hand": {"at": "chin", **how}}).items()}  # noqa: E731
    lies = lambda **how: sum(float(np.sum(much)) for _, much, _ in f._lies_on(values(**how), "right hand", [(c[1][1], v) for c, v in values(**how).items() if c[0] == "right hand" and isinstance(c[1], tuple) and c[1][0] == "on"], 1.0, 1))  # noqa: E731
    assert lies(**{"with": "palm"}) == lies(palm="back") == 0.0
    assert laid.lies(f, "right", "chin") is None or lies() == pytest.approx(1.0)


def test_a_hand_that_goes_to_another_place_is_held_as_is_usual_there(file):  # noqa: F811
    """A finger that was on the lips doesn't point on at the chin; and one that stays goes on as it was told."""
    f = Figure(file)
    act = f.act({0: {"right hand": {"at": "mouth", "point": 1}}, 1: {"right hand": {"at": "mouth", "tilt": .1}}, 2: {"right hand": {"at": "chin"}}})
    drawn = [{c[1][1]: round(float(v[0]), 6) for c, v in act.inputs(np.array([t])).items() if c[0] == "right hand" and isinstance(c[1], tuple) and c[1][0] == "drawing"} for t in (1.0, 2.0)]
    assert drawn[0]["point"] == 1.0 and drawn[1].get("point", 0.0) < .05 and drawn[1]["relaxed"] > .95
