"""What is attached to another thing (`rig.attached`) lies to that as it did at that line, turned with it or upright, until it is taken off or detached; put back, it goes along again."""

from __future__ import annotations

import math
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.holding import holding
from palladion.timeline.later import Ends

from ..reads import now
from .test_figure import girl, values
from .test_held_things import seen
from .test_holding import FPS, L, R

NEAR = 2e-3


def frame(s) -> int:
    """The film's last frame before this line."""
    ends, last = Ends(s, Fraction(1000)), Fraction(0)
    for item in s._plays:
        last = ends.end(item, last)
    return max(round(last * FPS) - 1, 0)


def lies(thing) -> np.ndarray:
    """The corners of a drawing where the script says that they are, its middle after them."""
    p = now(np.array(thing.get_vertices())[:, :2].ravel().tolist(), "a place").reshape(-1, 2)
    return np.vstack([p, now(tuple(thing.get_center())[:2], "a place")])


def film(s, tmp, pld_ir, **was) -> dict:  # noqa: F811
    """And where the film has them at every frame, for things that lay as they `was` when it begins."""
    rows, out = values(s, tmp, pld_ir), {}
    for key, p in was.items():
        W = np.array([[float.fromhex(v) for v in r[key]["world"]] for r in rows]).reshape(-1, 4, 4).transpose(0, 2, 1)
        own = np.linalg.solve(W[0], np.c_[p, np.zeros(len(p)), np.ones(len(p))].T)
        out[key] = (W @ own).transpose(0, 2, 1)[..., :2]
    return out


def to(tray, cup) -> np.ndarray:
    """How `cup` lies to a tray whose corners are `tray`: along its long side and across it, however large that is."""
    x = tray[1] - tray[0]
    x = x / np.linalg.norm(x)
    return (cup - tray[-1]) @ np.array([x, (-x[1], x[0])]).T


def angle(p) -> float:
    return math.atan2(*(p[1] - p[0])[::-1])


def turned(a, b) -> float:
    """How far one is turned from the other."""
    return math.remainder(angle(b) - angle(a), math.tau)


def told(says, x, at) -> None:
    """The script and the film agree, `at` frames of it."""
    for k, said in zip(at, says):
        assert np.allclose(x[min(k, len(x) - 1)], said, atol=NEAR), (k, x[min(k, len(x) - 1)].tolist(), said.tolist())


def scene(at=(-1.2, 2.3), known=True, **how):
    """A cup on a tray, two figures; `known`: hands have had to do with the cup before."""
    s, g, h = P.Scene(fps=FPS), girl(), girl().shift((-2.6, 0, 0))
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((*at, 0))
    cup = P.Rectangle(width=.1, height=.16, key="cup").move_to((at[0] + .2, at[1] + .11, 0))
    s.add(g, h, tray, cup)
    if known:
        holding(cup)
    assert cup.attach_to(tray, **how) is cup
    return s, g, h, tray, cup


#: What makes the tray go: each a list of what is done one after the other, with the time it takes.
GOES = {
    "a line": lambda s, g, t, c: [lambda: t.rotate(.4).shift((.1, .1, 0))],
    "a play": lambda s, g, t, c: [lambda: s.play(t.animate(run_time=.5).rotate(.4).shift((.1, .1, 0)))],
    "a turn about a point": lambda s, g, t, c: [lambda: s.play(P.Rotate(t, 1.2, about_point=(-1.5, 2, 0), run_time=.5)), lambda: t.shift((0, .2, 0))],
    "it grows": lambda s, g, t, c: [lambda: s.play(t.animate(run_time=.5).scale(1.5)), lambda: s.play(P.Rotate(t, .4, run_time=.5))],
    "a group that it is in": lambda s, g, t, c: [lambda: s.play(P.VGroup(t).animate(run_time=.5).rotate(.4))],
    "a hand that tips it": lambda s, g, t, c: [lambda: s.play(P.Act(g, {.5: {R: {"at": t, "holds": t}}, 1.0: {R: {"at": (-1.2, 2.6)}}, 1.6: {R: {"turn": .4}}})),
                                            lambda: s.play(P.Act(g, {.6: {R: {"at": (-1.1, 2.5), "turn": -.3}}}))],
    "a hand that has it as the film begins": lambda s, g, t, c: [lambda: g.set_pose({R: {"at": t, "holds": t}}), lambda: s.play(P.Act(g, {.8: {R: {"at": (-1.1, 2.6), "turn": .3}}}))],
}


@pytest.mark.parametrize("upright", [False, True], ids=["turning", "upright"])
@pytest.mark.parametrize("goes", GOES)
def test_it_lies_to_what_it_is_attached_to_as_it_did(goes, upright, pld_ir, tmp_path) -> None:  # noqa: F811
    """At every frame of the film and at every line of the script. Upright, its foot stays where it stands."""
    s, g, _, tray, cup = scene(known="a hand" not in goes, **({"upright": True} if upright else {}))
    was, says, at = {"tray": lies(tray), "cup": lies(cup)}, [], []
    if "as the film begins" not in goes:
        s.wait(.1)
    for do in GOES[goes](s, g, tray, cup):
        do()
        s.wait(.7)
        says.append((lies(tray), lies(cup)))
        at.append(frame(s))
    x = film(s, tmp_path, pld_ir, **was)
    told([a for a, _ in says], x["tray"], at)
    told([b for _, b in says], x["cup"], at)
    assert np.linalg.norm(says[-1][1][-1] - was["cup"][-1]) > .05 and abs(turned(was["tray"], says[0][0])) > .01 or goes in ("it grows", "a hand that has it as the film begins")
    foot = lambda p: (p[2:3] + p[3:4]) / 2 if p[2, 1] < p[-1, 1] else (p[0:1] + p[1:2]) / 2  # noqa: E731
    size = np.linalg.norm(x["tray"][:, 1] - x["tray"][:, 0], axis=1) / .7
    for k, (t, c) in enumerate(zip(x["tray"], x["cup"])):
        if upright:
            assert np.allclose(c - c[-1], was["cup"] - was["cup"][-1], atol=1e-5)
            assert np.allclose(to(t, foot(c)), to(was["tray"], foot(was["cup"])) * size[k], atol=1e-5)
        else:
            low = to(was["tray"], np.vstack([was["cup"], foot(was["cup"])]))
            assert np.allclose(to(t, c), low[:-1] + (size[k] - 1) * low[-1], atol=1e-5)


@pytest.mark.parametrize("who", ["another's hand", "one's own other hand"])
def test_a_hand_takes_it_off_and_puts_it_back(who, pld_ir, tmp_path) -> None:  # noqa: F811
    """In the hand it goes with that, whatever the tray does, and put back on the tray it goes along and tips again."""
    own = who == "one's own other hand"
    s, g, h, tray, cup = scene((-.6, 2.3) if own else (-1.2, 2.3), known=False)
    taker = g if own else h
    was, says, at = {"tray": lies(tray), "cup": lies(cup)}, [], []

    def play(*acts):
        s.play(*acts)
        s.wait(.6)
        says.append((lies(tray), lies(cup)))
        at.append(frame(s))

    x0 = was["tray"][-1, 0]
    play(P.Act(g, {.5: {R: {"at": tray, "by": (-.2, 0), "holds": tray}}, 1.0: {R: {"at": (x0, 2.5)}}}))
    play(P.Act(taker, {.8: {L: {"at": cup, "holds": cup}}, 1.6: {L: {"at": (x0 + .3, 2.9)}}}))
    assert np.allclose(says[-1][1][-1], (x0 + .3, 2.9), atol=NEAR)
    play(P.Act(g, {.6: {R: {"at": (x0, 2.45), "turn": .2}}}))
    assert np.allclose(says[-1][1], says[-2][1], atol=NEAR if not own else .3)
    play(P.Act(taker, {.8: {L: {"at": says[-1][0][-1] + (0.0, .11), "holds": None}}, 1.4: {L: {"at": None}}}))
    play(P.Act(g, {.6: {R: {"at": (x0, 2.55), "turn": -.3}}}))
    assert np.allclose(to(*says[-1]), to(*says[-2]), atol=NEAR) and abs(turned(says[-2][1], says[-1][1])) > .2
    x = film(s, tmp_path, pld_ir, **was)
    told([a for a, _ in says], x["tray"], at)
    told([b for _, b in says], x["cup"], at)
    assert np.linalg.norm(np.diff(x["cup"], axis=0), axis=2).max() < .12


def test_it_is_taken_off_and_put_back_within_one_play(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g, h, tray, cup = scene(known=False)
    was = {"tray": lies(tray), "cup": lies(cup)}
    s.play(P.Act(g, {.5: {R: {"at": tray, "holds": tray}}, 1.0: {R: {"at": (-1.2, 2.6)}}, 3.6: {R: {"at": (-1.2, 2.6)}}, 4.2: {R: {"at": (-1.2, 2.4), "turn": .3}}}),
           P.Act(h, {1.8: {L: {"at": cup, "holds": cup}}, 2.4: {L: {"at": (-1.4, 2.95)}}, 3.2: {L: {"at": (-1.0, 2.71), "holds": None}}, 3.8: {L: {"at": None}}}))
    s.wait(.6)
    says, x = (lies(tray), lies(cup)), film(s, tmp_path, pld_ir, **was)
    at = lambda t: (x["tray"][round(t * FPS)], x["cup"][round(t * FPS)])  # noqa: E731
    assert np.allclose(to(*at(1.4)), to(was["tray"], was["cup"]), atol=NEAR) and np.allclose(at(2.6)[1][-1], (-1.4, 2.95), atol=.02)
    assert np.allclose(to(x["tray"][-1], x["cup"][-1]), to(*at(3.5)), atol=NEAR) and abs(turned(at(3.5)[1], x["cup"][-1])) > .2
    assert np.allclose(x["tray"][-1], says[0], atol=NEAR) and np.allclose(x["cup"][-1], says[1], atol=NEAR)


def test_a_hat_nods_with_the_head_and_comes_off_by_a_hand(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), girl()
    x0, y0, _ = g["head"].get_center()
    hat = P.Rectangle(width=.5, height=.16, key="hat").move_to((x0, y0 + .5, 0))
    s.add(g, hat, P.Dot(key="head").move_to(g["head"].live.get_center()))
    hat.attach_to(g["head"])
    was = lies(hat)
    s.play(P.Act(g, {.5: {"head": .4}}))
    s.wait(.6)
    nods = lies(hat)
    assert abs(abs(turned(was, nods)) - .4) < .03, turned(was, nods)
    s.play(P.Act(g, {.8: {R: {"at": hat, "holds": hat}}, 1.6: {R: {"at": (-1.2, 2.6)}}}))
    s.wait(.5)
    s.play(P.Act(g, {.5: {"head": 0}}))
    s.wait(.5)
    off = lies(hat)
    x = film(s, tmp_path, pld_ir, hat=was)["hat"]
    told([nods, off], x, [round(1.05 * FPS), 10**6])
    assert np.allclose(off[-1], (-1.2, 2.6), atol=.02) and np.linalg.norm(np.diff(x, axis=0), axis=2).max() < .2


def test_a_hat_is_taken_off_a_head_that_nods_meanwhile(pld_ir, tmp_path) -> None:  # noqa: F811
    """The head nods by an act of its own, the hand of somebody else comes for the hat in the same play."""
    s, g, h = P.Scene(fps=FPS), girl(), girl().shift((-.9, 0, 0))
    x0, y0, _ = g["head"].get_center()
    hat = P.Rectangle(width=.5, height=.16, key="hat").move_to((x0, y0 + .5, 0))
    s.add(g, h, hat)
    hat.attach_to(g["head"])
    was = lies(hat)
    s.play(P.Act(h, {1.0: {L: {"at": hat, "holds": hat}}}), P.Act(g, {.6: {"head": .4}}))
    s.play(P.Act(h, {.5: {L: {"at": (-1.2, 3.2)}}}))
    ends = lies(hat)
    s.wait(.3)
    assert abs(math.remainder(angle(ends) - angle(was), math.tau) - .4) < .03  # it nodded as he took it
    told([ends], film(s, tmp_path, pld_ir, hat=was)["hat"], [10**6])


@pytest.mark.parametrize("first", ["the tray", "the cup"])
@pytest.mark.parametrize("when", ["before the film", "a line of it"])
def test_a_group_that_goes_along_with_a_group_is_one_thing_to_hands(when, first, pld_ir, tmp_path) -> None:  # noqa: F811
    """No hand had to do with either as the line said that the one goes along with the other; later one takes the tray, and one the cup."""
    s, g, h = P.Scene(fps=FPS), girl(), girl().shift((-2.6, 0, 0))
    tray = P.VGroup(P.Rectangle(width=.7, height=.06, key="tray"), P.Rectangle(width=.06, height=.1).shift((.35, .02, 0))).shift((-1.2, 2.3, 0))
    cup = P.VGroup(P.Rectangle(width=.1, height=.16, key="cup"), P.Rectangle(width=.06, height=.06).shift((.07, 0, 0))).shift((-1.0, 2.41, 0))
    s.add(g, h, tray, cup)
    if when == "a line of it":
        s.wait(.2)
    cup.attach_to(tray)
    was = {"tray": lies(tray[0]), "cup": lies(cup[0])}
    lay = to(was["tray"], was["cup"])
    if first == "the tray":
        s.play(P.Act(g, {.5: {R: {"at": tray, "holds": tray}}, 1.0: {R: {"turn": .3}}}))
        assert np.allclose(to(lies(tray[0]), lies(cup[0])), lay, atol=1e-3)
    s.play(P.Act(h, {.6: {L: {"at": cup, "holds": cup}}, 1.0: {L: {"at": (-1.6, 2.7)}}}))
    ends = {"tray": lies(tray[0]), "cup": lies(cup[0])}
    s.wait(.4)
    assert abs(abs(turned(was["tray"], ends["tray"])) - (.3 if first == "the tray" else 0)) < 1e-3
    x = film(s, tmp_path, pld_ir, **was)
    for key, said in ends.items():
        told([said], x[key], [10**6])


@pytest.mark.parametrize("does", ["shift", "move_to", "rotate"])
@pytest.mark.parametrize("on", ["a tray", "a head"])
def test_moved_in_the_play_that_moves_what_it_is_on(does, on, pld_ir, tmp_path) -> None:  # noqa: F811
    """It goes from how it lay as the two began, and along, whichever of them is written first."""
    says = []
    for first in (True, False):
        s, g, _, tray, cup = scene(known=True)
        if on == "a head":
            cup.detach()
            x0, y0, _ = g["head"].get_center()
            cup.move_to((x0, y0 + .5, 0)).attach_to(g["head"])
        was, by = lies(cup), {"shift": ((0, .3, 0),), "move_to": ((0, 4.5, 0),), "rotate": (.3,)}[does]
        them = [P.Act(g, {.6: {"head": .5}}) if on == "a head" else P.Rotate(tray, .5, run_time=.6), getattr(cup.animate(run_time=.6), does)(*by)]
        s.play(*them if first else them[::-1])
        says.append(lies(cup))
        s.wait(.5)
        told([says[-1]], film(s, tmp_path, pld_ir, cup=was)["cup"], [10**6])
    assert np.allclose(*says, atol=1e-6) and abs(turned(was, says[0]) - (.8 if does == "rotate" else .5)) < 1e-3


def test_upright_it_stands_on_the_part_that_it_touches() -> None:
    """The plate of a tray, and not as high as its rim goes."""
    s = P.Scene(fps=FPS)
    tray = P.VGroup(P.Rectangle(width=1.3, height=.06), P.Rectangle(width=.05, height=.3).move_to((-.6, .15, 0)), P.Rectangle(width=.05, height=.3).move_to((.6, .15, 0)))
    candle = P.Rectangle(width=.1, height=.36).move_to((.3, .21, 0))
    s.add(tray, candle)
    candle.attach_to(tray, upright=True)
    s.play(P.Rotate(tray, .4, about_point=(0, 0, 0), run_time=.4))
    foot = now(tuple(candle.get_center())[:2], "a place") - (0, .18)
    assert np.allclose(foot, (.3 * math.cos(.4) - .03 * math.sin(.4), .3 * math.sin(.4) + .03 * math.cos(.4)), atol=1e-6)


def test_attached_to_a_hand_it_goes_with_that(pld_ir, tmp_path) -> None:  # noqa: F811
    """Which knows nothing of it: it says `at` of the hand, not of the thing."""
    s, g = P.Scene(fps=FPS), girl()
    x0, y0, _ = g[R].get_center()
    pen = P.Rectangle(width=.05, height=.3, key="pen").move_to((x0 - .1, y0, 0))
    s.add(g, pen, P.Dot(key="hand").move_to(g[R].live.get_center()), P.Dot(key="on").move_to(pen.live.get_center()))
    pen.attach_to(g[R])
    s.play(P.Act(g, {.8: {R: {"at": (-1.2, 2.6)}}}))
    s.wait(.5)
    ends = lies(pen)[-1]
    x = seen(s, tmp_path, pld_ir, "hand", "on")
    assert np.allclose(np.linalg.norm(x[:, 1] - x[:, 0], axis=1), .1, atol=1e-5) and np.allclose(x[-1, 0], (-1.2, 2.6), atol=NEAR) and np.allclose(x[-1, 1], ends, atol=NEAR)


def test_detached_it_stays_and_attached_later_it_goes_from_there(pld_ir, tmp_path) -> None:  # noqa: F811
    s, _, _, tray, cup = scene()
    was, says, at = lies(cup), [], []

    def play(*them):
        s.play(*them, run_time=.5)
        says.append(lies(cup))
        at.append(frame(s))

    play(P.Rotate(tray, .4))
    assert cup.detach() is cup
    play(tray.animate(rate_func=P.linear).shift((.3, -.5, 0)))
    assert np.allclose(says[1], says[0], atol=1e-6)
    cup.shift((0, .1, 0))
    cup.attach_to(tray)
    lay = to(lies(tray), lies(cup))
    play(tray.animate(rate_func=P.linear).shift((-.3, .5, 0)).rotate(.3))
    assert np.allclose(to(lies(tray), lies(cup)), lay, atol=1e-6) and np.linalg.norm(says[2] - says[1]) > .4
    cup.detach()
    play(tray.animate(rate_func=P.linear).shift((1, 0, 0)))
    assert np.allclose(says[3], says[2], atol=1e-6)
    s.wait(.1)
    x = film(s, tmp_path, pld_ir, cup=was)["cup"]
    told([says[0], says[3]], x, [at[1], 10**6])  # it stays where it is while the tray goes
    assert np.linalg.norm(x[at[2]] - says[2], axis=1).max() < .06


def test_the_script_moves_it_there_like_any_other(pld_ir, tmp_path) -> None:  # noqa: F811
    """By what a line says, once, and it goes along from where it is then."""
    s, _, _, tray, cup = scene()
    was = lies(cup)
    s.play(P.Rotate(tray, .4, run_time=.5))
    a = lies(cup)
    s.play(cup.animate(run_time=.5).shift((-.2, 0, 0)))
    assert np.allclose(lies(cup), a - (.2, 0), atol=1e-6)
    cup.shift((0, .05, 0)).rotate(.1)
    assert np.allclose(lies(cup)[-1], a[-1] + (-.2, .05), atol=1e-6)
    lay = to(lies(tray), lies(cup))
    s.play(P.Rotate(tray, -.4, run_time=.5))
    assert np.allclose(to(lies(tray), lies(cup)), lay, atol=1e-6)
    s.wait(.1)
    ends = lies(cup)
    told([ends], film(s, tmp_path, pld_ir, cup=was)["cup"], [10**6])


MOVES = {"shift": (lambda x: x.shift((.3, .1, 0)), lambda p, c: p + (.3, .1)), "rotate": (lambda x: x.rotate(.4), lambda p, c: (p - c) @ np.array([(math.cos(.4), math.sin(.4)), (-math.sin(.4), math.cos(.4))]) + c),
         "scale": (lambda x: x.scale(1.5), lambda p, c: (p - c) * 1.5 + c), "stretch": (lambda x: x.stretch(2, 0), lambda p, c: (p - c) * (2, 1) + c),
         "both": (lambda x: x.scale(1.5).shift((.3, .1, 0)), lambda p, c: (p - c) * 1.5 + c + (.3, .1)), "arrange": (lambda x: x.arrange(P.UP), None)}


@pytest.mark.parametrize("upright", [False, True], ids=["turning", "upright"])
@pytest.mark.parametrize("by", ["before the first play", "a line", "a play"])
@pytest.mark.parametrize("does", MOVES)
def test_in_one_group_with_what_it_is_on_it_is_moved_once(does, by, upright, pld_ir, tmp_path) -> None:  # noqa: F811
    """What a move says of a group is where all of it comes to be, also of what goes along with a member of it by itself."""
    s, _, _, tray, cup = scene(**({"upright": True} if upright else {}))
    top = P.Square(.08, key="top").move_to(cup.get_top() + .04 * P.UP).attach_to(cup)
    s.add(top)
    was = {"tray": lies(tray), "cup": lies(cup), "top": lies(top)}
    if by != "before the first play":
        s.wait(.1)
    them = P.VGroup(tray, cup, top)
    c, (do, meant) = them.get_center()[:2], MOVES[does]
    s.play(do(them.animate(run_time=.5))) if by == "a play" else do(them)
    then = {"tray": lies(tray), "cup": lies(cup), "top": lies(top)}
    for name, p in then.items():
        assert np.allclose(p, meant(was[name], c), atol=1e-6) if meant else abs(p[-1][0] - then["tray"][-1][0]) < 1e-6
    if not meant:
        assert then["tray"][-1][1] < then["cup"][-1][1] - .11 < then["top"][-1][1]
    s.play(tray.animate(run_time=.3).shift((0, .2, 0)))  # and it goes along again
    s.wait(.1)
    ends = {name: lies(x) for name, x in (("tray", tray), ("cup", cup), ("top", top))}
    assert all(np.allclose(ends[name], then[name] + (0, .2), atol=1e-6) for name in ends)
    if by != "before the first play":
        x = film(s, tmp_path, pld_ir, **was)
        for name, p in ends.items():
            told([p], x[name], [10**6])


@pytest.mark.parametrize("hand", ["on a place", "with the arm"])
def test_a_figure_and_what_it_carries_are_moved_once(hand, pld_ir, tmp_path) -> None:  # noqa: F811
    """Where the hand goes with the body it takes the thing along; one that is on a place of the scene stays there."""
    s, g, _, tray, cup = scene()
    cup.detach()
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}}))
    if hand == "with the arm":
        s.play(P.Act(g, {.8: {R: {"at": None}, "right arm": .3}}))
    s.wait(.3)
    was = lies(cup)
    s.play(P.Group(g, cup).animate(run_time=.5).shift((.3, .1, 0)))
    s.wait(.3)
    assert np.allclose(lies(cup), was + (.3, .1), atol=1e-4)
    if hand == "with the arm":
        was = lies(cup)
        s.play(P.Rotate(P.Group(g, cup), .3, about_point=(0, 0, 0), run_time=.5))
        s.wait(.3)
        c, z = math.cos(.3), math.sin(.3)
        assert np.allclose(lies(cup), was @ np.array([(c, z), (-z, c)]), atol=1e-4)
    ends = lies(cup)
    s.add(P.Dot(key="on").move_to(cup.live.get_center()))
    s.wait(.1)
    assert np.allclose(seen(s, tmp_path, pld_ir, "on")[-1, 0], ends[-1], atol=NEAR)


def test_a_copy_goes_along_too_and_with_the_copy_of_what_it_is_on(pld_ir, tmp_path) -> None:  # noqa: F811
    s, _, _, tray, cup = scene()
    lay = to(lies(tray), lies(cup))
    two = cup.copy().shift((-.3, 0, 0))
    both = P.VGroup(tray, cup).copy().shift((0, -.6, 0))
    s.add(two, both)
    s.play(P.Rotate(tray, .4, run_time=.5))
    assert np.allclose(to(lies(tray), lies(two)), lay + (.3, 0), atol=1e-6)  # from the tray's middle, along its side from right to left
    assert np.allclose(lies(both[1])[-1], (-1, 1.81), atol=1e-6)
    s.play(P.Rotate(both[0], .3, run_time=.5))
    assert np.allclose(to(lies(both[0]), lies(both[1])), lay, atol=1e-6) and np.allclose(to(lies(tray), lies(cup)), lay, atol=1e-6)
    s.to_wire()


def test_one_goes_along_with_another_that_goes_along_with_a_third(pld_ir, tmp_path) -> None:  # noqa: F811
    s, _, _, tray, cup = scene()
    top = P.Square(.08, key="top").move_to(cup.get_top() + .04 * P.UP)
    s.add(top)
    top.attach_to(cup)
    was, lay = lies(top), to(lies(cup), lies(top))
    s.play(P.Rotate(tray, .4, run_time=.5))
    s.wait(.1)
    assert np.allclose(to(lies(cup), lies(top)), lay, atol=1e-6) and abs(turned(was, lies(top)) - .4) < 1e-6
    ends = lies(top)
    told([ends], film(s, tmp_path, pld_ir, top=was)["top"], [10**6])


EDITS = {"shift": lambda t: t.shift((.1, .2, 0)), "rotate": lambda t: t.rotate(.4), "scale": lambda t: t.scale(1.5), "move_to": lambda t: t.move_to((-1, 1, 0)),
         "flip": lambda t: t.flip(), "stretch": lambda t: t.stretch(2, 0)}


@pytest.mark.parametrize("what", ["a drawing", "a group", "a solid"])
@pytest.mark.parametrize("does", EDITS)
def test_what_it_is_attached_to_is_edited_before_the_film_begins(does, what, pld_ir, tmp_path) -> None:  # noqa: F811
    """Which moves a drawing's points and not its node: the film goes on from there."""
    s = P.Scene(fps=FPS)
    tray = {"a drawing": lambda: P.Rectangle(width=.7, height=.06), "a group": lambda: P.VGroup(P.Rectangle(width=.7, height=.06), P.Dot((.2, .1, 0))),
            "a solid": lambda: P.Box(.7, .3, .06)}[what]().move_to((-1.2, 2.3, 0))
    cup = P.Rectangle(width=.1, height=.16, key="cup").move_to((-1, 2.41, 0))
    s.add(tray, cup)
    holding(cup)
    cup.attach_to(tray)
    was = lies(cup)
    EDITS[does](tray)
    begins = lies(cup)
    assert np.linalg.norm(begins - was, axis=1).max() > .01
    s.play(tray.animate(run_time=.3).shift((0, .1, 0)).rotate(.3))
    s.wait(.1)
    way = np.linalg.solve(np.c_[begins, np.ones(len(begins))][:3], lies(cup)[:3])  # how it went, by the script
    rows = np.array([[float.fromhex(v) for v in r["cup"]["world"]] for r in values(s, tmp_path, pld_ir)]).reshape(-1, 4, 4)
    M = np.linalg.inv(rows[0][np.ix_((0, 1, 3), (0, 1, 3))]) @ rows[-1][np.ix_((0, 1, 3), (0, 1, 3))]  # and by the film
    assert np.allclose(M[:, :2], way, atol=1e-5)


ANEW = {"Transform": lambda s, c: s.play(P.Transform(c, P.Circle(.1).move_to((-1, 2.8, 0)), run_time=.5)),
        "Transform to a copy": lambda s, c: s.play(P.Transform(c, c.copy().shift((0, .2, 0)), run_time=.5)),
        "become": lambda s, c: c.become(P.Circle(.1).move_to((-1, 2.8, 0))),
        "become a copy": lambda s, c: c.become(c.copy().shift((0, .2, 0)))}


@pytest.mark.parametrize("by", ["a hand", "a tray"])
@pytest.mark.parametrize("does", ANEW)
def test_drawn_anew_it_is_still_where_it_was(does, by, pld_ir, tmp_path) -> None:  # noqa: F811
    """In the hand, or on the tray, for the script too."""
    s, g, _, tray, cup = scene()
    s.add(P.Dot(key="on").move_to(cup.live.get_center()))
    if by == "a hand":
        s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}}))
    else:
        s.play(P.Rotate(tray, .4, run_time=.5))
    where = lambda: now(tuple(cup.get_center())[:2], "a place")  # noqa: E731
    lay = where()
    ANEW[does](s, cup)
    then = where()
    assert np.allclose(then, lay + (0, .2) if "copy" in does else (-1, 2.8), atol=1e-6)
    if by == "a hand":
        s.play(P.Act(g, {.8: {R: {"at": (-1.2, 2.6)}}}))
        assert np.linalg.norm(where() - then) > .05
    else:
        s.play(P.Rotate(tray, -.4, run_time=.5))
        c, z, (x, y) = math.cos(.4), -math.sin(.4), then - (-1.2, 2.3)
        assert np.allclose(where(), (-1.2 + c * x - z * y, 2.3 + z * x + c * y), atol=1e-6)
    s.wait(.6)
    ends = where()
    assert np.allclose(seen(s, tmp_path, pld_ir, "on")[-1, 0], ends, atol=NEAR)


PUT = {"move_to": lambda c, t, d: c.move_to(t.live.get_center() + (.2, .4, 0)), "always": lambda c, t, d: c.always.next_to(t, P.UP), "set_x": lambda c, t, d: c.set_x(t.live.get_x()),
       "rotate": lambda c, t, d: c.rotate(d.get_value()), "scale": lambda c, t, d: c.scale(1 + d.get_value()), "stretch": lambda c, t, d: c.stretch(1 + d.get_value(), 0)}


@pytest.mark.parametrize("moved", ["by a hand", "with the tray", "by a play there", "both"])
@pytest.mark.parametrize("goes", PUT)
def test_let_go_it_goes_by_a_value_from_where_it_lies(goes, moved, pld_ir, tmp_path) -> None:  # noqa: F811
    """What a line gives it to go by is of the scene, however a hand or the tray had turned it."""
    s, g, _, tray, cup = scene(known=moved != "by a hand")
    was, d = lies(cup), P.ValueTracker(.5)
    if moved == "by a hand":
        s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}, 1.6: {R: {"at": (-1, 2.6), "turn": .3, "holds": None}}}))
        s.wait(.5)
    if moved in ("with the tray", "both"):
        s.play(P.Rotate(tray, .2, run_time=.3))
    if moved in ("by a play there", "both"):
        s.play(cup.animate(run_time=.3).shift((.05, .1, 0)).rotate(.1))
    if moved != "by a hand":
        cup.detach()
    before = lies(cup)
    PUT[goes](cup, tray, d)
    then = lies(cup)
    m = before[-1]
    c, z = math.cos(.5), math.sin(.5)
    meant = {"move_to": before - m + (-1, 2.7), "set_x": before - (m[0] + 1.2, 0), "rotate": (before - m) @ np.array([(c, z), (-z, c)]) + m, "scale": (before - m) * 1.5 + m,
             "stretch": (before - m) * (1.5, 1) + m}.get(goes, before - m + then[-1])
    assert np.allclose(then, meant, atol=1e-6) and (goes != "always" or abs(then[-1][0] + 1.2) < 1e-6)
    s.play(tray.animate(run_time=.3).shift((.1, 0, 0)), d.animate(run_time=.3).set_value(.8))
    s.wait(.1)
    ends = lies(cup)
    assert np.abs(ends - then).max() > .01
    told([ends], film(s, tmp_path, pld_ir, cup=was)["cup"], [10**6])


def test_what_cannot_be_attached_so_says_why() -> None:
    s, g, _, tray, cup = scene()
    with pytest.raises(ValueError, match="goes along with .* already"):
        tray.attach_to(cup)
    with pytest.raises(NotImplementedError, match="one of the two is a part of the other"):
        both = P.VGroup(P.Square(.1), P.Square(.2))
        both.attach_to(both[0])
    with pytest.raises(TypeError, match="takes no time"):
        cup.animate.attach_to(tray)
    with pytest.raises(NotImplementedError, match="on a line of its own"):
        P.Do(cup.attach_to, tray)
    with pytest.raises(TypeError, match="a thing of the scene"):
        cup.attach_to((1, 2, 0))
    cup.detach()
    with pytest.raises(ValueError, match="attached to nothing"):
        cup.detach()
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}}))
    with pytest.raises(ValueError, match="lets go of it"):
        cup.detach()


def test_a_plain_move_is_written_the_same_once_something_is_held(monkeypatch) -> None:
    """In the scenes of whoever has a hand hold something, all else goes as it did."""
    from palladion.mobject import lowering

    out = []
    for held in (False, True):
        monkeypatch.setattr(lowering, "HELD", [held])
        for of in (lambda x: x.shift((1, 0, 0)), lambda x: x.scale(2)):
            P.Scene().add(dot := P.Dot())
            out.append([(c.prop, c.form is None, c.silent) for c in of(dot.animate).changes()])
    assert out[:2] == out[2:] and out[2] == [("translation", True, False)]


@pytest.mark.parametrize("goes", ["before the film", "since a line"])
def test_what_goes_along_is_taken_by_a_hand_that_comes_later(goes, pld_ir, tmp_path) -> None:  # noqa: F811
    """Until then the film's own nodes carry it, and nothing jumps as hands have to do with it."""
    s, g, h, tray, cup = scene(known=False)
    top = P.Square(.08, key="top").move_to(cup.get_top() + .04 * P.UP).attach_to(cup)
    s.add(top)
    if goes == "since a line":
        cup.detach()
        s.wait(.1)
        cup.attach_to(tray)
    was, says, at = {"tray": lies(tray), "cup": lies(cup), "top": lies(top)}, [], []
    for do in (lambda: P.Rotate(tray, .3, run_time=.4), lambda: P.Act(g, {.6: {R: {"at": tray, "holds": tray}}, 1.2: {R: {"at": (-1.2, 2.5), "turn": -.1}}}),
               lambda: P.Act(h, {.6: {L: {"at": cup, "holds": cup}}, 1.2: {L: {"at": (-1.4, 2.8)}}})):
        s.play(do())
        s.wait(.6)
        says.append({n: lies(x) for n, x in (("tray", tray), ("cup", cup), ("top", top))})
        at.append(frame(s))
    x = film(s, tmp_path, pld_ir, **was)
    for name in was:
        told([w[name] for w in says], x[name], at)
        assert np.linalg.norm(np.diff(x[name], axis=0), axis=2).max() < .12, name
    assert all(np.allclose(to(w["cup"], w["top"]), to(was["cup"], was["top"]), atol=NEAR) for w in says) and np.allclose(says[-1]["cup"][-1], (-1.4, 2.8), atol=NEAR)
