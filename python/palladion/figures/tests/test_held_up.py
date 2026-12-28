"""A hand that is held up takes the body with it: chest and hips tilt away from it and bend back, the feet stay."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import turns as T
from palladion.figures.figure import Figure

from .test_stage import file  # noqa: F401  (a fixture)


def pose(f, up, sides=("right",), **more):
    """How far chest and hips tilt to the figure's left, and bend back, for hands so many arms over their shoulders, and where the feet are."""
    c, B = f.card, f.rig.bones
    says = dict(more)
    for s in sides:
        arm, hand = (B[c.side(c.body[k], s)]["rest"][:3, 3] for k in ("arm", "hand"))
        long, x = np.linalg.norm(hand - arm), 1 if s == "left" else -1
        way = np.array([.25 * x, -.3, up]) / np.linalg.norm([.25, .3, up])
        says[f"{s} hand"] = {"at": tuple(float(v) for v in f._to_scene(arm + .93 * long * way))}
    S, plain = f.act({0: says}).state(0.0), f.act({0: more}).state(0.0)
    out = []
    for part in ("chest", "hips"):
        R = T.unit(S.matrix(c.body[part])[0, :3, :3].T).T @ np.linalg.inv(T.unit(plain.matrix(c.body[part])[0, :3, :3].T).T)
        out += [np.arctan2(R[0, 2], R[2, 2]), np.arctan2(R[1, 2], R[2, 2])]
    feet = [np.linalg.norm(S.matrix(c.side(c.body["foot"], s))[0, :3, 3] - plain.matrix(c.side(c.body["foot"], s))[0, :3, 3]) for s in ("left", "right")]
    return np.array(out), max(feet)


def test_the_higher_the_hand_the_more_the_body_tilts_away_from_it_and_bends_back(file):  # noqa: F811
    f = Figure(file)
    rows = [pose(f, up) for up in (.1, .5, 2.0)]
    tilts, backs, hips = (np.array([r[0][k] for r in rows]) for k in (0, 1, 2))
    assert (np.diff(tilts) > .02).all() and .15 < tilts[-1] < .36
    assert (np.diff(backs) > .02).all() and .08 < backs[-1] < .25
    assert hips[0] < .03 < hips[-1] < .13
    assert max(r[1] for r in rows) < .02


def test_the_other_hand_does_the_same_the_other_way_and_two_tilt_it_neither(file):  # noqa: F811
    f = Figure(file)
    right, left, both = (pose(f, 2.0, s)[0] for s in (("right",), ("left",), ("right", "left")))
    assert left[0] == pytest.approx(-right[0], abs=.03) and left[2] == pytest.approx(-right[2], abs=.01)
    assert abs(both[0]) < .03 and abs(both[2]) < .01 and both[1] > right[1] - .03


def test_what_a_pose_says_of_the_chest_is_added(file):  # noqa: F811
    f = Figure(file)
    assert pose(f, 2.0)[0][0] == pytest.approx(pose(f, 2.0, chest={"tilt": -.2})[0][0], abs=.06)
