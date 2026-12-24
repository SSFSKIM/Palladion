"""One drawing of a whole leg: bent at the knee along its chain, turned at the ankle with its foot."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.ir import schema_fb as fb
from palladion.rig.bend import Marks, bendable
from palladion.rig.chain import Chain
from palladion.rig.skeleton import Placed
from palladion.rig.skin import Between, OnJoint

HIP, KNEE, ANKLE = (0, 1), (0, .55), (0, .1)
V = fb.PathVerb


def leg() -> Between:
    return Between(Chain([HIP, KNEE, ANKLE], round=.12, across=.08), OnJoint(ANKLE), (0, .16), (0, .06))


def test_the_slopes_are_the_weights_own() -> None:
    way, p, e = leg(), np.random.default_rng(1).uniform((-.07, -.02), (.07, .9), (60, 2)), 1e-6
    for k in (0, 1):
        d = np.eye(2)[k] * e
        assert np.allclose(way.slopes(p)[:, k], (way.weights(p + d) - way.weights(p - d)) / (2 * e), atol=2e-3 * np.abs(way.weights(p)).max())


def test_a_foot_turns_with_its_joint_and_the_shin_keeps_to_its_chain() -> None:
    way = leg()
    knee, ankle, turn = (.2, .6), (.05, .2), .5
    moves = way.moved([HIP, knee, ankle], Placed(*ankle, turn))
    foot = np.array([(-.06, 0), (.15, .02), (.1, .05)])
    c, s = math.cos(turn), math.sin(turn)
    assert np.allclose(foot + way.weights(foot) @ moves, np.array(ankle) + (foot - ANKLE) @ np.array([[c, s], [-s, c]]))
    high = np.array([(-.05, .8), (.04, .5), (.03, .2)])
    chain = way.first
    assert np.allclose(high + way.weights(high) @ moves, high + chain.weights(high) @ chain.moved([HIP, knee, ankle]))
    o = bendable([V.MoveTo, V.LineTo, V.LineTo, V.LineTo, V.Close], [(-.05, .9), (.05, .9), (.05, 0), (-.05, 0)], way, moves=[moves])
    assert np.allclose(o.points + o.weights @ np.zeros_like(moves), o.points) and np.isfinite(o.bent(moves)).all()


def test_marks_beside_a_joint_and_an_outline_without_its_poses() -> None:
    marks = Marks({"a": (0, .5), "b": (.1, .9), "c": (-.1, .9)})
    way, went = Between(marks, OnJoint(ANKLE), (0, .3), (0, .1)), [(.1, 0), (0, .1), (0, 0)]
    moves = way.moved(went, Placed(0.0, .1, 0.0))
    assert np.allclose(np.array(way.moves(went, Placed(0.0, .1, 0.0), np), float), moves) and np.allclose(way.weights([(0, .5)]) @ moves, (.1, 0))
    with pytest.raises(ValueError, match="a Between is cut for the poses"):
        bendable([V.MoveTo, V.LineTo], [(0, 0), (0, 1)], way)
