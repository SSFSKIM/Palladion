"""An act: what its first pose means."""

from __future__ import annotations

from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)

from .test_figure import girl, keys, place, values, watched

D = P.DEGREES


def elbow(pose, at: float = 1.0) -> dict:
    return {"left elbow": pose * at}


def test_a_pose_at_0_holds_from_the_first_frame(pld_ir, tmp_path) -> None:  # noqa: F811
    """One that stays, one alone, and one after something else has moved the arm between the act's making and its play."""
    s, (a, b, c, d) = P.Scene(fps=10), (girl() for _ in range(4))
    there = girl().set_pose(elbow(60 * D))["left hand"].get_center()[:2]
    s.add(a, b, c, d)
    hands = watched(s, *(g["left hand"] for g in (a, b, c, d)))
    late = P.Act(d, {0: elbow(60 * D), 1: elbow(60 * D)})
    d.set_pose(elbow(20 * D))
    only = P.Act(b, {0: elbow(60 * D)})
    assert only.seconds == 1
    s.play(P.Act(a, {0: elbow(60 * D), 1: elbow(60 * D)}), only, P.Act(c, {0: elbow(60 * D), .5: elbow(60 * D), 1: elbow(0)}), late)
    assert all(g.get_pose()["left elbow", "turn"] == pytest.approx(60 * D) for g in (a, b, d))
    rows = values(s, tmp_path, pld_ir)
    for h, until in zip(hands, (10, 10, 4, 10)):
        assert all(np.allclose(place(r, h), there, atol=1e-6) for r in rows[:until]), h
    assert keys(s, tmp_path, pld_ir, "--frames", "4:5", at=Fraction(4, 10)) == [keys(s, tmp_path, pld_ir)[4]]


def test_a_mark_and_a_drawing_at_0(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=10)
    man = P.Rig(joints={"man": (0, 0)})
    man.mark({"head": (0, 0)}, on="man").add(P.Dot(), on="head")
    face = P.Drawings({"calm": P.Square(), "glad": P.Square(2)})
    s.add(man, face)
    head, = watched(s, man["head"])
    s.play(P.Act(man, {0: {"head": {"at": (1, 1)}}, 1: {"head": {"at": (1, 1)}}}), P.Act(face, {0: "glad", 1: "glad"}))
    assert face.get_width() == pytest.approx(2)
    assert all(np.allclose(place(r, head), (1, 1)) for r in values(s, tmp_path, pld_ir))
