"""How a figure breathes as its poses say: ways that go on, single breaths at their moments, and nothing of it where nobody says a word."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)

from .test_figure import girl, keys, place, values, watched

FPS = 24


def shoulders(say, tmp, pld_ir, *, alive=0.0, more=1.0) -> np.ndarray:  # noqa: F811
    """How high the shoulder is at each frame of what `say(scene, figure)` plays, against the figure as it was drawn, in its trunk's length."""
    s, g = P.Scene(fps=FPS), girl(alive=alive)
    s.add(g)
    at, = watched(s, g["right shoulder"])
    rest, trunk = g["right shoulder"].get_center()[1], np.subtract(g["chest"].get_center(), g["hips"].get_center())[1]
    say(s, g)
    s.wait(more)
    return (np.array([place(r, at)[1] for r in values(s, tmp, pld_ir)]) - rest) / trunk


def test_a_sigh_and_a_gasp_are_at_their_moments(pld_ir, tmp_path) -> None:  # noqa: F811
    y = shoulders(lambda s, g: s.play(P.Act(g, {1.5: {"breath": "sigh"}, 5.0: {"breath": {"gasp": .8}}})), tmp_path, pld_ir)
    at = lambda t: y[round(t * FPS)]  # noqa: E731
    assert np.abs(y[:8]).max() < 1e-6 and abs(y[-1]) < 1e-4  # nothing before it breathes in, and all is as it was at the end
    assert y[:90].argmax() / FPS == pytest.approx(1.45, abs=.09) and at(1.45) > .08 and at(2.55) < -.06
    assert at(4.8) == pytest.approx(0, abs=1e-3) and at(5.05) > .08 and at(5.6) > .08  # at once, and held


def test_ways_to_breathe_go_on_until_another(pld_ir, tmp_path) -> None:  # noqa: F811
    def say(s, g):
        s.play(P.Act(g, {.5: {"breath": "heavy"}}))
        s.wait(6)
        s.play(P.Act(g, {.5: {"breath": "held"}}))
        s.wait(2)
        s.play(P.Act(g, {.5: {"breath": {"every": 6, "much": 1}}}))
        s.wait(7)

    y = shoulders(say, tmp_path, pld_ir)
    ups = [k / FPS for k in range(1, len(y) - 1) if y[k - 1] < y[k] >= y[k + 1] and y[k] > .01]
    heavy, held, slow = ([t for t in ups if a < t < b] for a, b in ((1, 6.4), (7.2, 8.9), (10.5, 18)))
    assert np.allclose(np.diff(heavy), 1.8, atol=.25) and len(heavy) == 3 and np.ptp(y[FPS * 2:FPS * 6]) > .12
    assert np.ptp(y[round(7.3 * FPS):round(8.7 * FPS)]) < 2e-3 and y[FPS * 8] > .03 and len(held) <= 1
    assert len(slow) in (1, 2) and np.ptp(y[-FPS * 6:]) < .08


def test_a_figure_that_lives_breathes_as_before_until_it_is_told(pld_ir, tmp_path) -> None:  # noqa: F811
    a, b = ((tmp_path / n) for n in "ab")
    a.mkdir(), b.mkdir()
    was = shoulders(lambda s, g: s.wait(6), a, pld_ir, alive=1)
    told = shoulders(lambda s, g: (s.wait(2), s.play(P.Act(g, {2: {"breath": "quick"}})), s.wait(2)), b, pld_ir, alive=1)
    assert np.abs(was[:FPS * 3] - told[:FPS * 3]).max() < 1e-6 and np.abs(was[-FPS:] - told[len(was) - FPS:len(was)]).max() > .01


def test_a_frame_of_it_by_itself_is_the_films(pld_ir, tmp_path) -> None:  # noqa: F811
    from fractions import Fraction

    def scene():
        s, g = P.Scene(fps=FPS), girl(alive=1)
        s.add(g)
        s.play(P.Act(g, {.5: {"breath": "heavy"}, 2.5: {"breath": "sigh"}}))
        return s

    whole = keys(scene(), tmp_path, pld_ir)
    for k in (30, 70):
        assert keys(scene(), tmp_path, pld_ir, "--frames", f"{k}:{k + 1}", at=Fraction(k, FPS)) == [whole[k]]


def test_what_is_no_breath_says_why() -> None:
    g = girl()
    with pytest.raises(KeyError, match="'yawn'"):
        g.pose({"breath": "yawn"})
    with pytest.raises(ValueError, match="say it in an act"):
        g.set_pose({"breath": "sigh"})
    with pytest.raises(ValueError, match="every"):
        g.pose({"breath": {"every": 0}})
    g.set_pose({"breath": "held"})
    assert g.get_pose()["breath", "full"] > 1
