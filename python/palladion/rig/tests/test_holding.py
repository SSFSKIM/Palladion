"""Hands of drawn figures that take things, carry them, hand them over and put them down: nothing jumps, and the script reads where all of it is,
however the figure stands in the picture and whoever has the thing."""

from __future__ import annotations

import math
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)

from .test_figure import girl, keys, values, watched

FPS = 24
R, L = "right hand", "left hand"


#: How the figure stands: each a change of it as it was drawn.
STANDS = {
    "as drawn": lambda g: g,
    "aside": lambda g: g.shift((.4, -.3, 0)),
    "smaller": lambda g: g.scale(.6, about_point=(0, 2, 0)),
    "mirrored": lambda g: g.stretch(-1, 0, about_point=P.ORIGIN),
    "turned": lambda g: g.rotate(.4, about_point=(0, 2, 0)),
    "wide": lambda g: g.stretch(1.2, 0, about_point=P.ORIGIN),
    "mirrored, turned and small": lambda g: g.stretch(-1, 0, about_point=P.ORIGIN).rotate(-.3, about_point=(0, 2, 0)).scale(.7, about_point=(0, 2, 0)),
}
stands = pytest.mark.parametrize("how", STANDS)


def frames(scene, tmp, pld_ir, *names) -> np.ndarray:  # noqa: F811
    """The place and the turn of things at each frame, frames x things x (x, y, angle, size, mirrored)."""
    out = []
    for r in values(scene, tmp, pld_ir):
        row = []
        for n in names:
            m = np.array([float.fromhex(v) for v in r[n]["world"]])
            a, b, c, d = m[0], m[1], m[4], m[5]
            row.append((m[12], m[13], math.atan2(b, a), math.hypot(a, b), np.sign(a * d - b * c)))
        out.append(row)
    return np.array(out)


def reach(g, name=R):
    """A place that a hand comes to well, beside where it hangs."""
    x, y, _ = g[name].get_center()
    return np.array([x, y])


@stands
def test_it_takes_carries_and_puts_down(how, pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = STANDS[how](girl()), P.Scene(fps=FPS)
    up = lambda x, y: tuple((g["chest"].get_center() + (g["head"].get_center() - g["chest"].get_center()) * y + (g[R].get_center() - g["chest"].get_center()) * x)[:2])  # noqa: E731
    home, raised, aside = up(.85, .5), up(.6, 1.0), up(.9, .1)
    cup = P.Square(.2, key="cup").move_to((*home, 0))
    s.add(g, cup)
    s.play(P.Act(g, {.6: {R: {"at": cup, "by": (.02, .03), "holds": cup}}, 1.3: {R: {"at": raised}}, 2.0: {R: {"at": aside, "holds": None}}, 2.8: {R: {"at": None}}}))
    assert np.allclose(cup.get_center()[:2], aside, atol=1e-3)
    s.play(cup.animate.shift((.1, .1, 0)), run_time=.4)
    s.wait(.1)
    assert np.allclose(cup.get_center()[:2], np.add(aside, .1), atol=1e-3)
    x = frames(s, tmp_path, pld_ir, "cup")[:, 0]
    assert np.allclose(x[:14, :2], 0, atol=1e-6) and np.allclose(x[:, 3:], 1, atol=1e-6)  # it keeps its size and isn't mirrored
    k = round(1.3 * FPS)
    assert np.allclose(x[k, :2], np.subtract(raised, home), atol=5e-3) and np.allclose(x[k, 2], 0, atol=1e-2)  # level as it was taken
    k = round(2.1 * FPS)
    assert np.allclose(x[k:k + 12, :2], np.subtract(aside, home), atol=5e-3)
    assert np.linalg.norm(np.diff(x[:, :2], axis=0), axis=1).max() < .22 and np.abs(np.diff(x[:, 2])).max() < .02


def test_a_turn_tips_it_and_fingers_point(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    cup = P.Square(.2, key="cup").move_to((-1.3, 2.6, 0))
    s.add(g, cup)
    s.play(P.Act(g, {.6: {R: {"at": cup, "holds": cup, "turn": .3}}, 1.2: {R: {"at": (-1, 3.2)}}, 1.8: {R: {"at": (-.9, 3.3), "turn": 1.1}}, 2.6: {R: {"at": (-1.2, 2.6), "turn": .3, "holds": None}}}))
    s.play(P.Act(g, {.6: {R: {"at": (-1, 2.8), "fingers": "up"}}, 1.2: {R: {"at": (-.8, 2.5), "fingers": {"down": 1, "in": 1}}}, 1.8: {R: {"at": (-1, 2.4)}}}))
    x = frames(s, tmp_path, pld_ir, "cup")[:, 0]
    assert np.allclose(x[round(1.2 * FPS), 2], 0, atol=1e-2) and np.allclose(x[round(1.9 * FPS), 2], -.8, atol=.1)
    assert np.allclose(x[round(2.65 * FPS):, 2], 0, atol=1e-3)


def test_it_goes_from_hand_to_hand_and_to_another(pld_ir, tmp_path) -> None:  # noqa: F811
    g, h, s = girl(), girl(), P.Scene(fps=FPS)
    h.stretch(-1, 0, about_point=P.ORIGIN).shift((-2.6, 0, 0))
    cup = P.Square(.2, key="cup").move_to((1.3, 2.6, 0))
    s.add(g, h, cup)
    mid, over = (0, 2.7), (-1.3, 2.9)
    s.play(P.Act(g, {.6: {L: {"at": cup, "holds": cup}}, 1.2: {L: {"at": mid}}, 1.8: {R: {"at": cup, "holds": cup}}, 2.6: {R: {"at": over}, L: {"at": None}}, 4.0: {R: {"at": None}}}),
           P.Act(h, {3.2: {L: {"at": cup, "holds": cup}}, 4.0: {L: {"at": (-1.8, 2.4)}}}))
    assert [hand for _, hand in cup.__dict__["_lent"].hands] == [L, R, L]
    assert np.allclose(cup.get_center()[:2], (-1.8, 2.4), atol=1e-2)
    s.wait(.1)
    x = frames(s, tmp_path, pld_ir, "cup")[:, 0] + (1.3, 2.6, 0, 0, 0)
    for t, p in ((1.21, mid), (2.61, over), (4.05, (-1.8, 2.4))):
        assert np.allclose(x[round(t * FPS), :2], p, atol=1e-2), t
    assert np.linalg.norm(np.diff(x[:, :2], axis=0), axis=1).max() < .2 and np.allclose(x[:, 3:], 1, atol=1e-6)


def test_a_second_hand_goes_with_it_round_the_first(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    tray = P.Rectangle(width=1.2, height=.08, key="tray").move_to((0, 2.4, 0))
    s.add(g, tray)
    left, = watched(s, g[L])
    s.play(P.Act(g, {.6: {R: {"at": tray, "by": (-.5, 0), "holds": tray}, L: {"at": tray, "by": (.5, 0)}}, 1.4: {R: {"at": (.1, 2.7)}}, 2.2: {R: {"at": (0, 2.6), "turn": -.3}}}))
    s.wait(.2)
    assert np.allclose(g[L].get_center()[:2], (.5 * math.cos(.3), 2.6 + .5 * math.sin(.3)), atol=1e-3)
    x = frames(s, tmp_path, pld_ir, "tray", left)
    assert np.allclose(x[-1, 0, 2], .3, atol=1e-3) and np.allclose(x[round(1.4 * FPS), 0, 2], 0, atol=1e-2)
    a = x[:, 0, 2]
    c, si = np.cos(a), np.sin(a)
    end = x[:, 0, :2] + np.stack([c * .5 - si * 2.4, si * .5 + c * 2.4], 1)  # its right end, as the scene has it
    assert np.allclose(x[16:, 1, :2], end[16:], atol=2e-3)


@pytest.mark.parametrize("at", [.5, .62, 1.0, 1.31, 2.2])
def test_a_frame_by_itself_is_the_films(at, pld_ir, tmp_path) -> None:  # noqa: F811
    def scene():
        g, s = girl(alive=1), P.Scene(fps=FPS)
        cup = P.Square(.2, key="cup").move_to((-1.3, 2.6, 0))
        s.add(g, cup)
        s.play(P.Act(g, {.6: {R: {"at": cup, "holds": cup}}, 1.3: {R: {"at": (-.6, 3.1)}}, 2.0: {R: {"at": (-1.2, 2.5), "holds": None}}}))
        s.wait(.5)
        return s

    whole = keys(scene(), tmp_path, pld_ir)
    k = round(at * FPS)
    assert keys(scene(), tmp_path, pld_ir, "--frames", f"{k}:{k + 1}", at=Fraction(k, FPS)) == [whole[k]]


def test_what_it_has_from_the_first_frame_on(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    cup = P.Square(.2, key="cup").move_to((-1.3, 2.6, 0))
    g.set_pose({R: {"at": cup, "holds": cup}})
    s.add(g, cup)
    s.wait(.2)
    s.play(P.Act(g, {.6: {R: {"at": (-.9, 3)}}}))
    x = frames(s, tmp_path, pld_ir, "cup")[:, 0]
    assert np.allclose(x[:4, :3], 0, atol=1e-6) and np.allclose(x[-1, :2], (.4, .4), atol=5e-3)


def test_what_cannot_be_is_said() -> None:
    g, cup = girl(), P.Square(.2)
    for says, match in (({R: {"holds": "cup"}}, "a thing of the scene"), ({R: {"lies": "behind"}}, "beside `holds`"), ({R: {"holds": cup, "lies": "under"}}, "not 'under'"),
                        ({R: {"at": cup, "with": "pinch"}}, "nobody has said where"), ({R: {"at": cup, "with": "thumb"}}, "one of 'palm'"), ({R: {"fingers": "forward"}}, "no way in the picture")):
        with pytest.raises(ValueError, match=match):
            g.pose(says)
    with pytest.raises(NotImplementedError, match="in an act"):
        g.animate.set_pose({R: {"at": cup, "holds": cup}})
    with pytest.raises(ValueError, match="no hand"):
        g.hand("chest", palm=(0, 0))
