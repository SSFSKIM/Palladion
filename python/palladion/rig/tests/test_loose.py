"""What hangs loose: still at rest, behind when carried, on its way when stopped, still again."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core import Scene, Tracker
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.loose import Loose, hanging
from palladion.rig.tests.test_drawings import evaluated, number
from palladion.rig.tests.test_figure import place, values, watched

BONES = [(0, -.2), (0, -.2), (.02, -.2)]


def test_it_hangs_streams_swings_on_and_comes_to_rest(pld_ir, tmp_path) -> None:  # noqa: F811
    s = Scene(fps=24)
    wait, go, stand = s.beat(1.0), s.beat(2.0), s.beat(8.0)
    s.timeline = s.seq(wait, go, stand)
    at = Tracker(key="at")
    at.value = (3, 2)
    at.tween("value", to=(6, 2), during=go)  # it sets off and stops at once
    s.add(at)
    joints, turns = hanging(BONES, (at.read("value", 0), at.read("value", 1)), 0.0, Loose(), during=s.timeline, dt=1 / 24, keep=s.add)
    for i, (x, y) in enumerate(joints):
        t = Tracker(key=f"joint {i}")
        t.value = (x, y)
        s.add(t)
    frames = evaluated(s, tmp_path, pld_ir, "0:260")
    p = np.array([[[number(f[f"joint {i}"], "value", k) for k in (0, 1)] for i in range(4)] for f in frames])
    rest = np.array([[0, 0], [0, -.2], [0, -.4], [.02, -.6]])
    off = p - p[:, :1]
    assert np.allclose(off[:25], rest, atol=1e-12)  # nothing drops into place, nothing moves before it is moved
    assert np.allclose(np.linalg.norm(np.diff(p, axis=1), axis=2), [math.hypot(*b) for b in BONES], atol=1e-9)
    assert np.all(off[30:72, 3, 0] < -.02) and off[30:72, 3, 0].mean() < -.15 and off[72:90, 3, 0].max() > .05  # behind, then past
    assert off[27, 1, 0] < off[27, 3, 0] - off[27, 2, 0] < 0  # the root's bone goes first
    assert np.array_equal(p[-1], p[-2]) and np.allclose(off[-1], rest, atol=1e-6)


def test_it_hangs_by_its_weight_from_what_turns(pld_ir, tmp_path) -> None:  # noqa: F811
    s = Scene(fps=24)
    s.timeline = s.seq(s.beat(1.0))
    _, turns = hanging(BONES[:2], (0, 0), 1.0, Loose(weight=.75), during=s.timeline, dt=1 / 24, keep=s.add, key="tail")
    f = evaluated(s, tmp_path, pld_ir, "0:23")
    assert math.isclose(number(f[0]["tail 0"], "value"), .25) and math.isclose(number(f[-1]["tail 1"], "value"), .0625)


def test_a_chain_that_hangs_goes_where_a_pose_throws_it_and_comes_late(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=24)
    g = P.Rig(joints={"head": (0, 2), **{f"d{i}": (0, 2 - .4 * i) for i in range(1, 5)}}, chains={"drape": "head d1 d2 d3 d4"}, loose={"drape": P.Spring(2.6, .3, weight=.3)})
    s.add(g)
    end, = watched(s, g["d4"])
    s.play(P.Act(g, {.5: {"head": 2.8}}, push=0, overlap=0))
    s.wait(2)
    y = np.array([place(f, end)[1] for f in values(s, tmp_path, pld_ir)])
    assert y[0] == pytest.approx(.4) and y[12] < y[-1] - .5 and y[-1] > 2.8  # thrown over the head, some time after the pose
    assert np.ptp(y[-3:]) < .1


def test_what_hangs_from_nothing_is_named() -> None:
    for given in ({"limit": 0}, {"bend": 0}, {"frequency": 0}):
        with pytest.raises(ValueError, match=next(iter(given))):
            Loose(**given)
    s = Scene(fps=24)
    s.timeline = s.seq(s.beat(1.0))
    with pytest.raises(ValueError, match="bone 1 .* no length"):
        hanging([(0, 1), (0, 0)], (0, 0), 0.0, during=s.timeline, dt=1 / 24, keep=s.add)
