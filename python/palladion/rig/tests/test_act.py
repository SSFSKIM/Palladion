"""An act: what its first pose means, and a value that goes through numbers."""

from __future__ import annotations

import warnings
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


def test_a_value_goes_through_numbers(pld_ir, tmp_path) -> None:  # noqa: F811
    """One smooth way, at each number on its moment, at rest where two are equal, and never past them unless `push` says so."""
    s, a, b, c = P.Scene(fps=20), P.ValueTracker(0), P.ValueTracker(4), P.ValueTracker(0)
    for n, v in zip("abc", (a, b, c)):
        s.add(P.Dot((v.value, 0, 0), key=n))
    s.play(P.Act(a, {.3: 1, .8: .2, 1.4: 0}), P.Act(b, {0: 2, .5: 2, 1: 3}), P.Act(c, {.25: 1, .5: 0}, times=2))
    first = P.Act(a, {.5: 1}, push=1)
    s.play(first, b.animate.set_value(0), P.Act(c, {first.start + .5: 1}))  # each goes on from where it was left
    rows = {n: np.array([place(r, n)[0] for r in values(s, tmp_path, pld_ir)]) for n in "abc"}
    assert np.allclose(rows["a"][[0, 6, 16, 28]], (0, 1, .2, 0), atol=1e-6) and np.all(np.diff(rows["a"][6:29]) <= 1e-9)
    assert np.allclose(rows["b"][:11], 2) and np.allclose(rows["b"][[20, 28]], 3) and rows["b"][20:28].max() < 3 + 1e-9
    assert np.allclose(rows["c"][[5, 10, 15, 20, 28]], (1, 0, 1, 0, 0), atol=1e-6) and np.isclose(rows["c"][38], 1)
    assert rows["a"][28:].max() > 1.05 and rows["a"][28:].min() < -.05
    whole = keys(s, tmp_path, pld_ir)
    assert keys(s, tmp_path, pld_ir, "--frames", "12:13", at=Fraction(12, 20)) == [whole[12]]


def test_what_does_not_move_yet_stands_still(pld_ir, tmp_path) -> None:  # noqa: F811
    """`within`, for a value and by part for a figure, and a moment that is a pair, said in seconds and from an item's edge."""
    s, a, b, c, g = P.Scene(fps=20), P.ValueTracker(0), P.ValueTracker(0), P.ValueTracker(0), girl()
    for n, v in zip("abc", (a, b, c)):
        s.add(P.Dot((v.value, 0, 0), key=n))
    s.add(g)
    hand, = watched(s, g["left hand"])
    first = P.Act(a, {1: 1, 2: 0}, within=.25)
    s.play(first, P.Act(b, {(.5, 1): 1, 2: 0}), P.Act(c, {(first.start + .5, first.start + 1): 1}), P.Act(g, {1: elbow(60 * D)}, within={"left elbow": .2}, overlap=0, push=0))
    at = values(s, tmp_path, pld_ir)
    rows = {n: np.array([place(r, n)[0] for r in at]) for n in "abc"}
    assert np.allclose(rows["a"][[0, 14, 20, 34]], (0, 0, 1, 1), atol=1e-6) and 0 < rows["a"][17] < 1 and 0 < rows["a"][37] < 1
    assert np.allclose(rows["b"][[0, 9, 20]], (0, 0, 1), atol=1e-6) and 0 < rows["b"][15] < 1 and rows["b"][30] < 1
    assert np.allclose(rows["c"][:21], rows["b"][:21], atol=1e-6)
    hands = np.array([place(r, hand) for r in at])
    assert np.allclose(hands[:16], hands[0], atol=1e-6) and np.linalg.norm(hands[20] - hands[0]) > .1
    for bad in ((1, .5), (-1, 1), (1, 2, 3), (first.start, 1)):
        with pytest.raises(ValueError, match="moment"):
            P.Act(a, {bad: 1})


def test_what_an_act_does_not_take_is_said() -> None:
    v = P.ValueTracker(0)
    for bad in ("up", P.ValueTracker(1).value, True, {"turn": 1}):
        with pytest.raises(TypeError, match="through plain numbers, `P.Act"):
            P.Act(v, {.3: bad})
    with pytest.raises(TypeError, match="not through a figure's poses"):
        P.Act(v, {.3: girl().rest})
    for odd in (P.Dot(), P.ComplexValueTracker(1j)):
        with pytest.raises(TypeError, match="an act is of a P.Rig, .* or of a P.ValueTracker, not of a"):
            P.Act(odd, {.3: 1})


def test_a_way_that_begins_later_than_said_is_told() -> None:
    from palladion.rig.acting import HurriedWarning

    g = girl()
    with pytest.warns(HurriedWarning, match=r"the pose at 3 s is to begin at 1 s, while 'head' is still on the way to the pose at 2 s. So it begins there and takes 1 s, not 2") as told:
        P.Act(g, {2.0: {"head": .3}, (1.0, 3.0): {"head": -.2, "right shoulder": .4}})
    assert len(told) == 1 and told[0].filename == __file__
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        P.Act(g, {2.0: {"head": .3}, (2.0, 3.0): {"head": -.2}})
        P.Act(g, {2.0: {"head": .3}, (1.0, 3.0): {"right shoulder": .4}})  # another part has time
