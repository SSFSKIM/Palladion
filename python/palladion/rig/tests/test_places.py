"""Hands at places, as poses say it."""

from __future__ import annotations

from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.places import through

from .test_figure import girl, place, values, watched


def test_a_hand_is_at_its_places_on_their_moments(pld_ir, tmp_path) -> None:  # noqa: F811
    g = girl()
    s = P.Scene(fps=20)
    cup = P.Dot((1.4, 2.6, 0), key="cup")
    s.add(g.shift((.3, .2, 0)), cup)
    hand, = watched(s, g["left hand"])
    a, b = (1.7, 3.1), (.4, 3.4)
    s.play(P.Act(g, {.5: {"left hand": {"at": a}}, 1.0: {"left hand": {"at": b, "turn": .3}}, 1.5: {"left hand": {"at": "right hip", "by": (.1, .1)}}, 2.0: {"left hand": {"at": None}}}))
    assert np.allclose(g.get_pose()["left hand", "reach"], 0)
    s.play(g.animate.set_pose({"left hand": {"at": cup.live.get_center()}}), run_time=.5)
    s.play(cup.animate.shift((.2, .3, 0)), run_time=.5)
    s.wait(.1)
    assert np.allclose(g["left hand"].get_center()[:2], (1.6, 2.9), atol=.02)
    rows = values(s, tmp_path, pld_ir)
    palm = [place(r, hand) for r in rows]
    assert np.allclose(palm[10], a, atol=.01) and np.allclose(palm[20], b, atol=.01)
    hip = np.array(girl()["right hip"].get_center()[:2]) + (.3, .2)
    assert np.allclose(palm[30], hip + (.1, .1), atol=.02)
    assert np.allclose(palm[-1], (1.6, 2.9), atol=.02)
    assert (np.linalg.norm(np.diff(palm, axis=0), axis=1) < .45).all()  # it jumps nowhere
    assert 3.45 < max(y for _, y in palm[10:21]) < 3.7  # it goes in an arc, and not over the head


def test_one_frame_of_it_is_the_films() -> None:
    g = girl()
    s = P.Scene(fps=10)
    s.add(g)
    s.play(P.Act(g, {.4: {"right hand": {"at": (-1.2, 3)}}, .9: {"right hand": {"at": "chest"}}}))
    assert s.to_wire(at=Fraction(5, 10))


def test_what_shows_nothing_is_where_it_is_needed_next() -> None:
    h = "hand"
    keys, start, jumps = through({1: {(h, "reach"): 1, (h, "at x"): 5, (h, "at y"): 6}, 2: {(h, "reach"): 0}, 3: {(h, "reach"): 1, (h, ("on", "hip")): 1, (h, ("by x", "hip")): .5},
                                  4: {(h, "reach"): 1, (h, "at x"): 7, (h, "at y"): 6}}, {})
    assert start[h, "at x"] == 5 and start[h, "reach"] == 0
    assert keys[2][h, "at x"] == 5 and jumps[h, "at x"] == {3: 7} and jumps[h, ("on", "hip")] == {2: 1}
    assert keys[4][h, ("on", "hip")] == 0 and keys[3][h, ("on", "hip")] == 1


def test_poses_with_places_join_and_mix() -> None:
    g = girl()
    on, cup = g.pose({"left hand": {"at": "right hip"}}), g.pose({"left hand": {"at": (2, 1)}, "left elbow": .2})
    assert (on | cup)["left hand", "at x"] == 2 and ("left hand", ("on", "right hip")) not in on | cup
    half = P.mix(g.rest, cup, .5)
    assert half["left hand", "reach"] == .5 and half["left hand", "at x"] == 2
    assert on.mirrored()["right hand", ("on", "left hip")] == 1


def test_what_can_be_at_no_place_is_said() -> None:
    g = girl()
    with pytest.raises(ValueError, match="goes where it goes"):
        g.set_pose({"left hand": {"at": "left elbow"}})
    with pytest.raises(ValueError, match="takes two bones"):
        g.set_pose({"chest": {"at": (0, 0)}})
    with pytest.raises(ValueError, match="`at` is where a hand"):
        g.pose({"left arm": {"at": (0, 0)}})
    with pytest.raises(KeyError):
        g.set_pose({"left hand": {"at": "nose"}})
