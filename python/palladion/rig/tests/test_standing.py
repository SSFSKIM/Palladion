"""Feet that stay where they stand while a pose moves the body."""

from __future__ import annotations

from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.acting import Act, Walk
from palladion.rig.figure import Rig
from palladion.rig.tests.test_figure import FPS, D, girl, keys, place, values, watched
from palladion.rig.tests.test_paces import CHAINS, DOG

at = lambda g, *names: [np.round(g[n].get_center()[:2], 6) for n in names]  # noqa: E731


def dog() -> Rig:
    return Rig(joints=DOG, chains=CHAINS, sides=("hindleg", "foreleg"), profile="right")


@pytest.mark.parametrize("profile", [None, "right"])
def test_she_crouches_and_her_feet_stay(profile) -> None:
    g = girl(profile=profile)
    feet, hand = at(g, "left foot", "right foot"), at(g, "left hand")[0]
    g.set_pose({"hips": {"shift": (.2, -.6)}})
    assert np.allclose(at(g, "left foot", "right foot"), feet, atol=1e-3) and np.allclose(at(g, "left hand")[0], hand + (.2, -.6), atol=1e-6)
    assert abs(g["left foot"].get_angle()) < 1e-9
    knees = np.array(at(g, "left knee", "right knee")) - feet
    if profile is None:  # they come towards us, a little out
        assert .02 < knees[0][0] < .45 and -.45 < knees[1][0] < -.02
    # What a leg's own angles make of its foot stays too: she kneels no less on the one, with the other one lifted.
    g.set_pose({"left knee": -40 * D, "hips": {"shift": (0, 0)}})
    lifted = at(g, "left foot", "right foot")
    g.set_pose({"hips": {"shift": (0, -.4)}})
    assert np.allclose(at(g, "left foot", "right foot"), lifted, atol=1e-3)


def test_nothing_moves_as_the_word_is_said() -> None:
    """From no crouch at all into one there is no jump, whatever a leg's own angles are."""
    g = girl()
    g.set_pose({"left hip": 25 * D, "right knee": 15 * D})
    before = at(g, "left knee", "right knee", "left foot", "right foot")
    g.set_pose({"hips": {"shift": (0, -1e-6)}})
    after = at(g, "left knee", "right knee", "left foot", "right foot")
    assert np.abs(np.array(after) - before).max() < 2e-3, (before, after)


def test_four_legs_bow_and_lie_down() -> None:
    g = dog()
    paws = [f"{side} {paw} paw" for side in ("left", "right") for paw in ("hind", "fore")]
    stood = at(g, *paws)
    g.set_pose({"back": -20 * D})  # the chest goes down over the forelegs, the hips stay up
    assert np.allclose(at(g, *paws), stood, atol=1e-3) and at(g, "chest")[0][1] < 1.42 - .15 and at(g, "hips")[0][1] == 1.42
    g.set_pose({"back": 0, "hips": {"shift": (0, -.6)}})
    assert np.allclose(at(g, *paws), stood, atol=1e-3) and at(g, "chest")[0][1] == pytest.approx(.82)


def test_a_pose_with_it_is_a_value(pld_ir, tmp_path) -> None:  # noqa: F811
    g = girl()
    low = g.pose({"hips": {"shift": (.2, -.5)}, "left shoulder": {"shift": (.05, .1), "turn": 5 * D}})
    assert low["hips", "y"] == -.5 and P.mix(g.rest, low, .5)["hips", "y"] == -.25
    m = low.mirrored()
    assert (m["hips", "x"], m["hips", "y"]) == (-.2, -.5) and (m["right shoulder", "x"], m["right shoulder", "y"]) == (.05, .1)
    g.set_pose(low)
    here = g.get_pose()
    g.set_pose(g.rest)
    assert np.allclose(at(g, "hips")[0], (0, 1.9))
    g.set_pose(here)
    assert np.allclose(at(g, "hips")[0], (.2, 1.4))
    for bad, words in (({"body": {"shift": (0, 1)}}, "a chain is not"), ({"hips": {"shift": 2}}, r"shifted by \(x, y\)"), ({"hips": {"shifted": 2}}, "how far it is shifted")):
        with pytest.raises((TypeError, ValueError), match=words):
            g.pose(bad)


def test_she_goes_down_walks_low_and_comes_up(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    s.add(g)
    foot, other, hips = watched(s, g["left foot"], g["right foot"], g["hips"])
    s.play(Act(g, {.4: {"hips": {"shift": (0, -.5)}}}))
    s.play(Walk(g, by=1.5))
    s.play(Act(g, {.4: g.rest}))
    s.wait(.6)
    f = values(s, tmp_path, pld_ir)
    low, high = np.array([[place(x, k)[1] for k in (foot, other)] for x in f]), np.array([place(x, hips)[1] for x in f])
    assert low.min() > .12 - .02 and low[:4].max() < .13 and low[-4:].max() < .13
    assert high.min() < 1.45 and np.allclose((high[0], high[-1]), 1.9, atol=1e-6) and np.abs(np.diff(high)).max() < .4
    assert np.allclose(place(f[-1], foot), (.22 + 1.5, .12), atol=1e-3)
    whole, one = keys(s, tmp_path, pld_ir), keys(s, tmp_path, pld_ir, at=Fraction(2, FPS))
    assert whole[2] in one
