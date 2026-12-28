"""Hands of drawn figures that take things, carry them, hand them over and put them down: nothing jumps, and the script reads where all of it is,
however the figure stands in the picture and whoever has the thing."""

from __future__ import annotations

import math
import warnings
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import film, pld_ir  # noqa: F401  (fixtures)

from ..reads import now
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
    assert np.linalg.norm(np.diff(x[:, :2], axis=0), axis=1).max() < .27 and np.abs(np.diff(x[:, 2])).max() < .02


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
           P.Act(h, {3.2: {R: {"at": cup, "holds": cup}}, 4.0: {R: {"at": (-1.8, 2.4)}}}))
    assert [hand for _, hand in cup.__dict__["_lent"].hands] == [L, R, R]
    assert np.allclose(cup.get_center()[:2], (-1.8, 2.4), atol=1e-2)
    s.wait(.1)
    x = frames(s, tmp_path, pld_ir, "cup")[:, 0] + (1.3, 2.6, 0, 0, 0)
    for t, p in ((1.21, mid), (2.61, over), (4.05, (-1.8, 2.4))):
        assert np.allclose(x[round(t * FPS), :2], p, atol=1e-2), t
    assert np.linalg.norm(np.diff(x[:, :2], axis=0), axis=1).max() < .2 and np.allclose(x[:, 3:], 1, atol=1e-6)


@pytest.mark.parametrize("order", (1, -1))
def test_what_one_takes_from_another_and_puts_down_in_the_same_play_is_there(order, pld_ir, tmp_path) -> None:  # noqa: F811
    g, h, s = girl(), girl(), P.Scene(fps=FPS)
    h.stretch(-1, 0, about_point=P.ORIGIN).shift((-2.3, 0, 0))
    cup, down = P.Square(.2, key="cup").move_to((-1.2, 2.6, 0)), (-1.2, 2.5)
    s.add(g, h, cup)
    s.play(*[P.Act(g, {.8: {R: {"at": cup, "holds": cup}}, 1.6: {R: {"at": (-1, 2.8)}}, 3.4: {R: {"at": None}}}),
             P.Act(h, {2.6: {R: {"at": cup, "holds": cup}}, 3.2: {R: {"at": down, "holds": None}}, 3.8: {R: {"at": None}}})][::order])
    assert np.allclose(cup.get_center()[:2], down, atol=2e-3)
    s.play(cup.animate.shift((.1, 0, 0)), run_time=.5)
    s.wait(.1)
    x = frames(s, tmp_path, pld_ir, "cup")[:, 0, :2] + (-1.2, 2.6)
    assert np.allclose(x[round(3.5 * FPS)], down, atol=2e-3) and np.allclose(x[-1], np.add(down, (.1, 0)), atol=2e-3)
    assert np.linalg.norm(np.diff(x, axis=0), axis=1).max() < .15


def test_a_second_hand_goes_with_it_round_the_first(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = girl(), P.Scene(fps=FPS)
    tray = P.Rectangle(width=1.2, height=.08, key="tray").move_to((0, 2.4, 0))
    s.add(g, tray)
    left, = watched(s, g[L])
    s.play(P.Act(g, {.6: {R: {"at": tray, "by": (-.5, 0), "holds": tray}, L: {"at": tray, "by": (.5, 0)}}, 1.4: {R: {"at": (.1, 2.7)}}, 2.2: {R: {"at": (0, 2.6), "turn": -.3}}}))
    s.wait(1)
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
    for says, match in (({R: {"holds": "cup"}}, "a thing of the scene"), ({R: {"holds": cup, "lies": "under"}}, "not 'under'"),
                        ({R: {"at": cup, "with": "pinch"}}, "nobody has said where"), ({R: {"at": cup, "with": "thumb"}}, "one of 'palm'"), ({R: {"fingers": "forward"}}, "no way in the picture")):
        with pytest.raises(ValueError, match=match):
            g.pose(says)
    with pytest.raises(NotImplementedError, match="in an act"):
        g.animate.set_pose({R: {"at": cup, "holds": cup}})
    with pytest.raises(ValueError, match="no hand"):
        g.hand("chest", palm=(0, 0))


def with_thumbs(key: str, *, thumbs=(R, L), drawings=False) -> P.Rig:
    """A figure whose hands are a palm and a thumb, drawn after its body, the right arm first."""
    g = girl()
    for side in ("right", "left"):
        x, y, _ = g[f"{side} hand"].get_center()
        palm, thumb = (P.Circle(r, key=f"{key} {side[0]} {what}", fill_opacity=1).move_to((x + (.05 if what == "thumb" else 0), y - .1, 0)) for what, r in (("palm", .15), ("thumb", .06)))
        if drawings:
            flat = P.Circle(.15, key=f"{key} {side[0]} flat", fill_opacity=1).move_to((x, y - .1, 0))
            g.add(P.Drawings({"flat": flat, "hold": P.VGroup(palm, thumb)}), on=f"{side} hand", name=f"{side} hand")
        else:
            g.add(P.VGroup(palm, thumb), on=f"{side} hand")
        if f"{side} hand" in thumbs:
            g.hand(f"{side} hand", palm=(x, y - .1), over=thumb)
    return g


def painted(draws, frame: int, *keys) -> str:
    return " ".join(dict.fromkeys(k for k, _ in draws(frame) if k in keys))


def test_it_lies_over_the_palm_and_under_the_thumb(film) -> None:
    s, g = P.Scene(fps=FPS), with_thumbs("g")
    under, cup, over = (P.Square(z, key=k, fill_opacity=1).move_to((-1.3, 2.6, 0)) for k, z in (("under", .5), ("cup", .2), ("over", .1)))
    s.add(under, cup, over, g)
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}, 1.5: {R: {"at": (-.4, 2.9)}}, 2.2: {R: {"at": (-1.3, 2.4), "holds": None}}, 3.0: {R: {"at": None}}}))
    draws = film(s)
    of = "under", "cup", "over", "coat", "g r palm", "g r thumb"
    before, held = "under cup over coat g r palm g r thumb", "under over coat g r palm cup g r thumb"
    assert painted(draws, 0, *of) == before
    seen = [painted(draws, k, *of) for k in range(0, 73, 2)]
    assert set(seen) == {before, held}
    k = [i for i, p in enumerate(seen) if p == held]
    assert k == list(range(k[0], k[-1] + 1)) and .4 * FPS < 2 * k[0] < .78 * FPS and 2.22 * FPS < 2 * k[-1] < 2.9 * FPS


def test_what_goes_from_one_to_another_lies_in_the_hand_that_has_it(film) -> None:
    s, a, b = P.Scene(fps=FPS), with_thumbs("a"), with_thumbs("b")
    b.stretch(-1, 0, about_point=P.ORIGIN).shift((-2.3, 0, 0))
    cup = P.Square(.2, key="cup", fill_opacity=1).move_to((-1.2, 2.6, 0))
    s.add(cup, a, b)
    s.play(P.Act(a, {.8: {R: {"at": cup, "holds": cup}}, 3.4: {R: {"at": None}}}), P.Act(b, {2.0: {R: {"at": cup, "holds": cup}}, 2.8: {R: {"at": (-1.3, 2.7)}}}))
    draws, of = film(s), ("cup", "a r palm", "a r thumb", "b r palm", "b r thumb")
    assert painted(draws, 2, *of) == "cup a r palm a r thumb b r palm b r thumb"
    assert painted(draws, 30, *of) == "a r palm cup a r thumb b r palm b r thumb"
    assert painted(draws, 84, *of) == "a r palm a r thumb b r palm cup b r thumb"  # once the other has let go and gone


@pytest.mark.parametrize("how", ("as drawn", "mirrored"))
def test_a_hand_points_where_it_is_told_whatever_its_forearm_does(how) -> None:
    g, s = STANDS[how](girl()), P.Scene(fps=FPS)
    s.add(g)
    x, y = reach(g)
    for at, way, angle in (((x, y + .8), "up", 90), ((x + .1, y + .5), "in", 0), ((x, y + .6), (1, 1), 45)):
        s.play(P.Act(g, {.6: {R: {"at": (x, y + .3)}}, 1.2: {R: {"at": at, "fingers": way}}}))
        t = float(now([g._places[R].node.read("angle")], "a hand")[0]) + g._way_drawn(R)  # as the figure has it, whose right hand is on our left
        assert math.degrees(math.remainder(t - math.radians(angle), 2 * math.pi)) == pytest.approx(0, abs=.5), way


def test_two_hands_on_one_thing_have_their_thumbs_over_it(film) -> None:
    s, g = P.Scene(fps=FPS), with_thumbs("g")
    tray = P.Rectangle(width=1.2, height=.08, key="tray", fill_opacity=1).move_to((0, 2.4, 0))
    s.add(tray, g)
    s.play(P.Act(g, {.6: {R: {"at": tray, "by": (-.5, 0), "holds": tray}, L: {"at": tray, "by": (.5, 0)}}, 1.4: {R: {"at": (.1, 2.7)}}, 2.2: {L: {"at": None}}}))
    draws = film(s)
    of = "tray", "g r palm", "g r thumb", "g l palm", "g l thumb"
    assert painted(draws, 0, *of) == "tray g r palm g r thumb g l palm g l thumb"
    assert painted(draws, 34, *of) == "g r palm g l palm tray g r thumb g l thumb"
    assert painted(draws, 52, *of) == "g r palm tray g r thumb g l palm g l thumb"


def test_a_hand_that_shows_its_palm_and_then_closes(film) -> None:
    s, g = P.Scene(fps=FPS), with_thumbs("g", drawings=True)
    cup = P.Square(.2, key="cup", fill_opacity=1).move_to((-1.3, 2.6, 0))
    s.add(cup, g)
    s.play(P.Act(g, {.6: {R: {"at": cup, "holds": cup, "hold": 0}}, 1.2: {R: {"at": (-1, 2.9), "hold": 1}}, 1.9: {R: {"at": (-1, 2.8), "lies": "behind"}}, 2.5: {R: {"at": (-1, 2.7), "lies": "before"}}}))
    draws = film(s)
    of = "cup", "g r flat", "g r palm", "g r thumb"
    assert painted(draws, 15, *of) == "g r flat cup"
    assert painted(draws, 29, *of) == "g r palm cup g r thumb"
    assert painted(draws, 46, *of) == "cup g r palm g r thumb"
    assert painted(draws, 60, *of) == "g r palm g r thumb cup"


def with_fingers(**hand) -> P.Rig:
    """An arm whose hand has a thumb and two fingers, drawn straight and seen from its side, the palm below."""
    a = P.Rig(joints={"shoulder": (0, 0), "elbow": (1, -.3), "hand": (2, 0), "i1": (2.3, .02), "i2": (2.5, .02), "i3": (2.65, .02), "i4": (2.75, .02), "m1": (2.3, -.02), "m2": (2.55, -.02), "m3": (2.75, -.02),
                      "t1": (2.1, -.12), "t2": (2.25, -.22), "t3": (2.35, -.28)},
              chains={"arm": "shoulder elbow hand", "index": "hand i1 i2 i3 i4", "middle": "hand m1 m2 m3", "thumb": "hand t1 t2 t3"})
    return a.hand("hand", palm=(2.25, -.1), drawn="flat", **hand)


def test_fingers_curl_by_the_words_of_solid_hands() -> None:
    from palladion.rig.grips import HANDS

    a = with_fingers()
    turned = lambda j: float(a[j].get_angle())  # noqa: E731
    a.set_pose({"hand": "fist"})
    assert np.allclose([turned("i1"), turned("i2"), turned("i3")], -np.cumsum(HANDS["fist"]["index"]), atol=.02)  # to where the palm is
    assert np.isclose(turned("m2"), -sum(HANDS["fist"]["middle"]), atol=.02) and turned("t1") > 0  # a finger of fewer joints bends as much; the thumb comes up to them
    a.set_pose({"hand": {"flat": 1}})
    assert np.allclose([turned(j) for j in ("i1", "i2", "m1", "t2")], 0, atol=1e-9)
    a.set_pose({"hand": {"index": .5}})
    assert np.allclose([turned("i1"), turned("i3")], [-.5 * 1.35, -.5 * sum(HANDS["fist"]["index"])], atol=1e-9) and turned("m1") == pytest.approx(0)
    b = a.pose({"hand": {"hold": .5, "fist": .5, "at": (1.5, .2)}})
    assert b["hand", ("drawing", "hold")] == .5 and b["hand", "reach"] == 1
    with pytest.raises(ValueError, match="fingers of its own"):
        a.add(P.Drawings({"open": P.Dot(), "fist": P.Dot()}), on="hand")


def test_a_hand_closes_on_what_it_takes_and_opens_again(pld_ir, tmp_path) -> None:  # noqa: F811
    for wide, shape in ((.35, "hold"), (.02, "fist")):
        a, s = with_fingers(), P.Scene(fps=FPS)
        thing = P.Rectangle(width=wide, height=.7, key="thing").move_to((1.6, .3, 0))
        s.add(a, thing)
        s.play(P.Act(a, {.8: {"hand": {"at": thing, "holds": thing}}, 1.5: {"hand": {"at": (1.4, .6)}}, 2.2: {"hand": {"at": (1.7, .3), "holds": None}}, 3: {"hand": {"at": None}}}))
        p = a._itself._said["hand", ("drawing", shape)]
        act = s.timeline
        assert p is not None and act is not None
        assert a.get_pose()["hand", ("drawing", shape)] == pytest.approx(0)
        i1, = watched(s, a["i4"])
        rows = frames(s, tmp_path, pld_ir, i1, "thing")
        assert np.linalg.norm(np.diff(rows[:, 1, :2], axis=0), axis=1).max() < .1 and np.isfinite(rows).all()


def test_an_author_says_how_it_is_held(film) -> None:
    s, g = P.Scene(fps=FPS), with_thumbs("g", drawings=True)
    cup = P.Square(.3, key="cup", fill_opacity=1).move_to((-1.3, 2.6, 0))
    s.add(cup, g)
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}, 1.6: {R: {"at": (-1, 2.9)}}, 2.2: {R: {"at": (-1, 2.7), "holds": None}}, 3: {R: {"at": None}}}))
    s.play(P.Act(g, {.5: {R: {"at": cup, "holds": cup, "hold": 0}}}))
    draws = film(s)
    of = "cup", "g r flat", "g r palm", "g r thumb"
    assert painted(draws, 10, *of) == "cup g r flat" and painted(draws, 20, *of) == "g r flat cup" and painted(draws, 23, *of) == painted(draws, 50, *of) == "g r palm cup g r thumb"
    assert painted(draws, 60, *of) == "g r flat cup" and painted(draws, 86, *of) == "g r flat cup"


def test_a_second_hand_closes_on_the_tray_too(film) -> None:
    s, g = P.Scene(fps=FPS), with_thumbs("g", drawings=True)
    tray = P.Rectangle(width=1.2, height=.2, key="tray", fill_opacity=1).move_to((0, 2.4, 0))
    s.add(tray, g)
    s.play(P.Act(g, {.8: {R: {"at": tray, "by": (-.5, 0), "holds": tray}, L: {"at": tray, "by": (.5, 0)}}, 1.4: {R: {"at": (.1, 2.7)}}, 2.2: {L: {"at": None}}}))
    draws = film(s)
    of = "tray", "g r palm", "g r thumb", "g l palm", "g l thumb", "g r flat", "g l flat"
    assert painted(draws, 34, *of) == "g r palm g l palm tray g r thumb g l thumb"
    assert painted(draws, 52, *of) == "g r palm tray g r thumb g l flat"


# -- what a hand is round and doesn't carry -----------------------------------------------------------------
def pulling(**more):
    """A rope that hangs from a wheel to a hand's palm, and goes with it."""
    s, g = P.Scene(fps=FPS), with_thumbs("g", **more)
    wheel = P.Circle(.2, key="wheel").move_to((-1.6, 4, 0))
    rope = P.Line(wheel.get_right(), g["right palm"].live.get_center(), key="rope")
    s.add(rope, wheel, g)
    return s, g, rope


def test_a_rope_lies_in_the_hand_that_is_round_it(film) -> None:
    s, g, rope = pulling(drawings=True)
    s.play(P.Act(g, {.8: {R: {"at": (-1.3, 2.9), "round": rope}}, 1.4: {R: {"at": (-1.2, 2.3)}}}))
    s.play(P.Act(g, {.6: {R: {"at": (-1.2, 2.6), "round": None}}, 1.4: {R: {"at": None}}}))
    draws, of = film(s), ("rope", "coat", "g r flat", "g r palm", "g r thumb")
    assert painted(draws, 2, *of) == painted(draws, 65, *of) == "rope coat g r flat"
    seen = {k: painted(draws, k, *of) for k in range(22, 46)}  # it has closed by then
    assert {k for k, p in seen.items() if p != "coat g r palm rope g r thumb"} == set()  # and stays so through poses that don't speak of it


@pytest.mark.parametrize("both", (True, False))
def test_both_hands_are_round_a_rope(film, both) -> None:
    s, g, rope = pulling(thumbs=(R, L) if both else (R,))
    s.play(P.Act(g, {.8: {R: {"at": (-1.3, 2.9), "round": rope}, L: {"at": (-.95, 3.2), "round": rope}}, 1.4: {R: {"at": (-1.2, 2.3)}}}))
    draws, of = film(s), ("rope", "coat", "g r palm", "g r thumb", "g l palm", "g l thumb")
    assert painted(draws, 0, *of) == "rope coat g r palm g r thumb g l palm g l thumb"
    # A hand of which nobody says what lies over the rope is over it whole.
    assert painted(draws, 30, *of) == ("coat g r palm g l palm rope g r thumb g l thumb" if both else "coat g r palm rope g r thumb g l palm g l thumb")


def test_a_hand_that_is_closed_on_a_thing_has_hold_of_it(film) -> None:
    """`hold` on what it is at, as solid hands have it: round it for as long as it is there."""
    s, g = P.Scene(fps=FPS), with_thumbs("g", drawings=True)
    rail = P.Rectangle(width=3, height=.08, key="rail", fill_opacity=1).move_to((-.5, 2.6, 0))
    s.add(rail, g)
    s.play(P.Act(g, {.8: {R: {"at": rail, "by": (-.7, 0), "hold": 1}}, 1.6: {R: {"at": (-1.2, 2.3)}}, 2.2: {R: {"at": None, "hold": 0}}}))
    draws, of = film(s), ("rail", "coat", "g r flat", "g r palm", "g r thumb")
    assert painted(draws, 24, *of) == "coat g r palm rail g r thumb"
    assert painted(draws, 0, *of) == "rail coat g r flat" and painted(draws, 45, *of).startswith("rail coat")


def test_the_fingers_come_to_a_thing_that_the_script_puts_somewhere(film) -> None:
    s, g = P.Scene(fps=FPS), with_thumbs("g")
    rail, front = (P.Rectangle(width=3, height=.1, key=k, fill_opacity=1).move_to((0, y, 0)) for k, y in (("rail", 2.4), ("front", 1)))
    s.add(rail, g, front)
    rail.set_order(in_front_of=front)
    s.play(P.Act(g, {.8: {R: {"at": rail, "by": (-.6, 0), "round": rail}}, 1.6: {R: {"at": None, "round": None}}}))
    draws, of = film(s), ("rail", "front", "coat", "g r palm", "g r thumb")
    assert painted(draws, 0, *of) == painted(draws, 50, *of) == "coat g r palm g r thumb front rail"
    assert painted(draws, 22, *of) == "coat g r palm front rail g r thumb"


def test_a_thing_lies_between_two_parts_of_a_figure(film) -> None:
    s, g = P.Scene(fps=FPS), with_thumbs("g")
    sword = P.Rectangle(width=1.6, height=.1, key="sword", fill_opacity=1).move_to((0, 2.2, 0))
    s.add(sword, g)
    s.wait(.5)
    sword.set_order(in_front_of=g["body"])
    s.play(P.Act(g, {.5: {"chest": .1}}), run_time=.5)
    sword.set_order()
    s.wait(.5)
    draws, of = film(s), ("sword", "coat", "g r palm")
    assert [painted(draws, k, *of) for k in (3, 20, 30)] == ["sword coat g r palm", "coat sword g r palm", "sword coat g r palm"]


def test_what_stands_on_a_tray_is_taken_from_it_and_put_back(pld_ir, tmp_path) -> None:  # noqa: F811
    """By another, and by the one who carries the tray: what the tray does the cup does, until a hand has it."""
    s, g, other = P.Scene(fps=FPS), girl(), girl().shift((-2.6, 0, 0))
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-1.2, 2.3, 0))
    cup = P.Square(.12, key="cup").move_to(tray.live.get_center() + (.2, .09, 0))
    s.add(g, other, tray, cup, P.Dot(key="on the cup").move_to(cup.live.get_center()))
    at, back = (-1.2, 2.6), (-1.0, 2.69)
    s.play(P.Act(g, {.5: {R: {"at": tray, "holds": tray}}, 1.0: {R: {"at": at, "holds": None}}, 2.3: {R: {"at": cup, "holds": cup}}, 3.0: {R: {"at": back, "holds": None}}, 3.6: {R: {"at": None}}}),
           P.Act(other, {1.5: {L: {"at": cup, "holds": cup}}, 1.9: {L: {"at": (-1.4, 2.9)}}, 2.9: {L: {"at": None}}}))
    seen = np.array([[float.fromhex(v) for v in r["on the cup"]["properties"]["translation"][:2]] for r in values(s, tmp_path, pld_ir)])
    for t, p in ((.4, (-1.0, 2.39)), (1.1, back), (1.45, back), (1.95, (-1.4, 2.9)), (2.25, (-1.4, 2.9)), (3.1, back), (3.6, back)):
        assert np.allclose(seen[round(t * FPS)], p, atol=2e-3), t
    assert np.linalg.norm(np.diff(seen, axis=0), axis=1).max() < .16


def test_one_hand_carries_the_tray_and_the_other_is_on_the_cup(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), girl()
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-.6, 2.3, 0))
    cup = P.Square(.12, key="cup").move_to(tray.live.get_center() + (.2, .09, 0))
    s.add(g, tray, cup, P.Dot(key="on the cup").move_to(cup.live.get_center()))
    hand, = watched(s, g[L])
    g.set_pose({R: {"at": tray, "holds": tray}, L: {"at": cup}})
    s.play(P.Act(g, {.8: {R: {"at": (-.7, 2.7)}}}))
    seen = np.array([[[float.fromhex(v) for v in r[k]["properties"]["translation"][:2]] for k in ("on the cup", hand)] for r in values(s, tmp_path, pld_ir)])
    off = np.linalg.norm(seen[:, 0] - seen[:, 1], axis=1)
    assert off[0] < 1e-3 and off[-1] < 1e-3 and off.max() < .06 and np.allclose(seen[-1, 0], (-.5, 2.79), atol=1e-3)


# -- using a thing, and having one by both hands ---------------------------------------------------------
def on_it(x, k, p):
    """Where a point of a thing is at a frame, `x` of `frames`, that was at `p` as the thing lay."""
    a = x[k, 2]
    return x[k, :2] + (math.cos(a) * p[0] - math.sin(a) * p[1], math.sin(a) * p[0] + math.cos(a) * p[1])


@pytest.mark.parametrize("how", ("as drawn", "mirrored, turned and small"))
def test_a_pen_goes_by_its_tip_and_slants_until_it_is_put_down(how, pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = STANDS[how](girl()), P.Scene(fps=FPS)
    near = lambda x, y: tuple(float(v) for v in np.add(g[R].get_center()[:2], (x, y)))  # noqa: E731
    lay, a, b, c = near(-.1, .7), near(-.1, .8), near(.1, .9), near(0, .8)
    pen = P.Rectangle(width=.5, height=.04, key="pen").move_to((*lay, 0))
    nib = lay[0] + .25, lay[1]
    s.add(g, pen)
    s.play(one := P.Act(g, {.6: {R: {"at": pen, "holds": pen}}, 1.2: {R: {"at": a, "with": nib, "aims": "down"}}, 1.8: {R: {"at": b}}}))
    now_ = pen.get_center()[:2]
    s.play(P.Act(g, {.6: {R: {"at": c}}, 1.2: {R: {"at": c, "with": "palm"}}, 1.8: {R: {"at": lay, "holds": None}}}))
    s.wait(.1)
    x = frames(s, tmp_path, pld_ir, "pen")[:, 0]
    then = one.run_time
    at = {t: (on_it(x, round(t * FPS), nib), on_it(x, round(t * FPS), lay)) for t in (1.2, 1.79, then + .61, then + 1.21)}
    assert np.allclose(at[1.79][1], now_, atol=.01)
    for t, p in ((1.2, a), (1.79, b), (then + .61, c)):
        assert np.allclose(at[t][0], p, atol=.012), t
        assert np.allclose((at[t][0] - at[t][1]) / .25, {"as drawn": (0, -1)}.get(how, (-math.sin(.3), -math.cos(.3))), atol=.03), t
    assert np.allclose(at[then + 1.21][1], c, atol=.012)  # by its middle again
    assert np.allclose(x[-1], (0, 0, 0, 1, 1), atol=5e-3)
    middle = np.array([on_it(x, k, lay) for k in range(len(x))])
    assert np.linalg.norm(np.diff(middle, axis=0), axis=1).max() < .2


def test_both_hands_hold_a_box_and_each_stays_where_it_has_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """One of them has it, and the script is the same as for solid figures: both say that they hold it, wherever it goes."""
    g, s = girl(), P.Scene(fps=FPS)
    box = P.Rectangle(width=1.2, height=.5, key="box").move_to((0, 2.4, 0))
    s.add(g, box)
    left, right = watched(s, g[L], g[R])
    both = lambda what: {R: {"at": what, "by": (-.6, 0), "holds": box}, L: {"at": what, "by": (.6, 0), "holds": box}}  # noqa: E731
    s.play(P.Act(g, {.6: both(box), 1.2: {h: {"at": (.1, 2.8), "holds": box} for h in (R, L)}}))
    s.play(P.Act(g, {.7: {h: {"at": (0, 2.5), "holds": box} for h in (R, L)}, 1.4: {h: {"at": (0, 2.4), "holds": None} for h in (R, L)}, 2.2: g.rest}))
    assert [h for _, h in box.__dict__["_lent"].hands] == [R]
    x = frames(s, tmp_path, pld_ir, "box", left, right)
    for t, p in ((1.21, (.1, .4)), (1.91, (0, .1)), (2.65, (0, 0)), (3.3, (0, 0))):
        assert np.allclose(x[round(t * FPS), 0, :2], p, atol=4e-3), t
    has = slice(round(.65 * FPS), round(2.6 * FPS))
    for k, by in ((1, .6), (2, -.6)):
        assert np.allclose(x[has, k, :2] - x[has, 0, :2], (by, 2.4), atol=.02)
    assert np.linalg.norm(x[-1, 1, :2] - (.6, 2.4)) > .3


def test_what_cannot_be_used_so_says_why() -> None:
    g, s, pen = girl(), P.Scene(fps=FPS), P.Square(.2).move_to((-1.2, 2.5, 0))
    s.add(g, pen)
    for poses in ({.5: {R: {"at": pen, "holds": pen, "with": (-1.2, 2.6)}}}, {.5: {R: {"at": pen, "with": (-1.2, 2.6)}}}):
        with pytest.raises(ValueError, match="holds nothing yet: say them in a pose after"):
            s.play(P.Act(g, poses))
    g, s, pen = girl(), P.Scene(fps=FPS), P.Square(.2).move_to((-1.2, 2.5, 0))
    s.add(g, pen)
    with pytest.raises(ValueError, match="so say which"):
        s.play(P.Act(g, {.5: {R: {"at": pen, "holds": pen}}, 1.0: {R: {"at": (-1, 2.6), "aims": "down"}}}))


# -- where a hand does not reach ----------------------------------------------------------------------------
def test_a_hand_that_stops_short_is_said() -> None:
    from palladion.rig.misses import ReachWarning

    s, g, far = P.Scene(fps=FPS), girl(), (-2.5, 2.6)
    cup = P.Square(.2, key="cup").move_to((-3, 2.6, 0))
    s.add(g, cup)
    with pytest.warns(ReachWarning, match=r"'right hand' at 0.8 s stops 0\.\d+ short") as told:
        s.play(P.Act(g, {.8: {R: {"at": far}}, 1.6: {R: {"at": (-1.3, 2.6)}}}))
    assert len(told) == 1 and told[0].filename == __file__
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        s.play(P.Act(g, {.8: {R: {"at": cup}}}), cup.animate.shift((1.7, 0, 0)))  # it comes to the hand
        s.play(g.animate.shift((-1.2, 0, 0)), P.Act(g, {.8: {R: {"at": far}}}))  # and she goes there


# -- and what light has of it -----------------------------------------------------------------------------
def test_shadows_have_a_held_thing_where_the_hand_has_it() -> None:
    from palladion.light import _painted
    from palladion.mobject.tests.test_effects import compiled

    s, g, seen = P.Scene(fps=FPS), with_thumbs("g"), []
    cup = P.Square(.2, key="cup", fill_opacity=1).move_to((-1.3, 2.6, 0))
    s.add(cup, g)
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}}))

    def look(core) -> None:
        nodes, order = [core.root], _painted(core.root)
        for n in nodes:
            nodes += n.children
        assert len(order) == len(nodes)
        seen.extend(n.key for n in sorted(nodes, key=lambda n: order[id(n)]) if n.key in ("cup", "g r palm", "g r thumb", "coat"))

    compiled(s, look)
    assert seen == ["coat", "g r palm", "cup", "g r thumb"]
