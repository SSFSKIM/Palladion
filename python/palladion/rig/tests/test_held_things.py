"""What a thing that a hand has, or had, is to all else: it is where the hand has it or put it, whether it stood on something that goes on moving, is several
drawings, is copied, or is moved by the script like any other. And a figure that carries is copied as it stands."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.golden import Evaluated
from palladion.core.tests.test_order_and_skew import film, pld_ir  # noqa: F401  (fixtures)

from ..reads import now
from .test_figure import girl, values
from .test_holding import FPS, L, R, frames, painted, pulling

LIES, AT = (-1.2, 2.6), (-.9, 2.7)


def at(thing) -> np.ndarray:
    """Where the script says that it is, also where that goes by something else."""
    return now(tuple(thing.get_center())[:2], "a place")


def seen(s, tmp, pld_ir, *names) -> np.ndarray:  # noqa: F811
    """Where dots are, frames x dots x 2."""
    return np.array([[[float.fromhex(v) for v in r[n]["properties"]["translation"][:2]] for n in names] for r in values(s, tmp, pld_ir)])


def turn(p, a) -> tuple:
    return math.cos(a) * p[0] - math.sin(a) * p[1], math.sin(a) * p[0] + math.cos(a) * p[1]


@pytest.mark.parametrize("by", ["itself", "a hand"])
@pytest.mark.parametrize("put", ["back on it", "over it", "aside"])
def test_what_it_stood_on_goes_on_moving(put, by, pld_ir, tmp_path) -> None:  # noqa: F811
    """In a hand it goes with that and not with the tray too. Put back it goes with the tray again, from where it stands on it now, and put down elsewhere it stays."""
    s, g, h = P.Scene(fps=FPS), girl(), girl().shift((1, 0, 0))
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-1.2, 2.3, 0))
    cup = P.Square(.12, key="cup").move_to(tray.live.get_center() + (.2, .09, 0))
    s.add(g, h, tray, cup, P.Dot(key="on").move_to(cup.live.get_center()), P.Dot(key="tray at").move_to(tray.live.get_center()))
    ends, says, clock = [], [], [0.0]

    def play(*them):
        s.play(*them, run_time=.8)
        s.wait(.7)
        clock[0] += 1.5
        ends.append(round(clock[0] * FPS))
        says.append((at(cup), at(tray)))

    go = lambda *to: tray.animate.move_to((*to, 0)) if by == "itself" else P.Act(g, {.8: {R: {"at": to}}})  # noqa: E731
    if by == "a hand":
        play(P.Act(g, {.8: {R: {"at": tray, "by": (-.1, 0), "holds": tray}}}))
    else:
        play(P.Act(g, {.8: {"left arm": .3}}))
    play(P.Act(h, {.8: {R: {"at": cup, "holds": cup}}}))
    play(go(-.8, 2.5))
    assert np.allclose(says[-1], ((-1.0, 2.39), (-.8, 2.5)), atol=2e-3)  # it is in the hand, and that stands still
    down = {"back on it": (-.65, 2.59), "over it": (-.65, 2.9), "aside": (-.2, 2.59)}[put]
    play(P.Act(h, {.8: {R: {"at": down, "holds": None}}}))
    assert np.allclose(says[-1], (down, (-.8, 2.5)), atol=2e-3)
    play(go(-1.1, 2.4), P.Act(h, {.8: {R: {"at": None}}}))
    gone = says[-1][1] - says[-2][1] if put == "back on it" else 0.0
    assert np.linalg.norm(says[-1][1] - says[-2][1]) > .2 and np.allclose(says[-1][0], np.add(down, gone), atol=2e-3)
    two = cup.copy()  # stands where it does, on what it stands on
    assert np.allclose(at(two), at(cup), atol=1e-6)
    play(cup.animate.shift((0, .5, 0)))
    assert np.allclose(says[-1][0], np.add(says[-2][0], (0, .5)), atol=2e-3) and np.allclose(at(two), says[-2][0], atol=2e-3)
    x = seen(s, tmp_path, pld_ir, "on", "tray at")
    for k, said in zip(ends, says):
        assert np.allclose(x[min(k, len(x) - 1)], said, atol=2e-3), (k, x[min(k, len(x) - 1)].tolist(), np.array(said).tolist())
    assert np.linalg.norm(np.diff(x, axis=0), axis=2).max() < .12


@pytest.mark.parametrize("has", [True, False], ids=["keeps it", "puts it back"])
def test_it_is_taken_from_what_another_moves_in_the_same_play(has, pld_ir, tmp_path) -> None:  # noqa: F811
    """The one who takes it knows by then where the other has put the tray, and so does the script."""
    s, g, h = P.Scene(fps=FPS), girl(), girl().shift((-2.6, 0, 0))
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-1.2, 2.3, 0))
    cup = P.Square(.12, key="cup").move_to(tray.live.get_center() + (.2, .09, 0))
    s.add(g, h, tray, cup, P.Dot(key="on").move_to(cup.live.get_center()), P.Dot(key="hand").move_to(h[L].live.get_center()))
    to = (-1.4, 2.9) if has else (-1.1, 2.69)
    s.play(P.Act(h, {1.5: {L: {"at": cup, "holds": cup}}, 2.2: {L: {"at": to} | ({} if has else {"holds": None})}}),
           P.Act(g, {.5: {R: {"at": tray, "holds": tray}}, 1.0: {R: {"at": (-1.2, 2.6)}}, 2.8: {R: {"at": (-1.2, 2.6)}}, 3.5: {R: {"at": (-1.1, 2.4)}}}))
    s.wait(.7)
    there, says = to if has else (-1.0, 2.49), (at(cup), at(h[L]))
    x = seen(s, tmp_path, pld_ir, "on", "hand")
    assert np.allclose(x[round(1.4 * FPS), 0], (-1.0, 2.69), atol=2e-3) and np.allclose(x[round(2.6 * FPS), 0], to, atol=2e-3)
    assert np.allclose(x[-1, 0], there, atol=2e-3) and np.allclose(says, x[-1], atol=2e-3)


@pytest.mark.parametrize("does", ["it is over by then", "it goes on", "one after the other", "the thing itself"])
def test_it_is_taken_from_where_the_same_play_has_brought_it(does, pld_ir, tmp_path) -> None:  # noqa: F811
    """By the edits beside the act, as far as they have come when the hand is there."""
    s, g = P.Scene(fps=FPS), girl()
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-1.2, 2.3, 0))
    cup = P.Square(.12, key="cup").move_to(tray.live.get_center() + (.2, .09, 0) if does != "the thing itself" else (-1, 2.39, 0))
    s.add(g, tray, cup, P.Dot(key="on").move_to(cup.live.get_center()))
    of, lay = cup if does == "the thing itself" else tray, at(cup)
    moves = {"it goes on": lambda: of.animate(run_time=3).shift((.3, .1, 0)), "one after the other": lambda: P.Sequential(of.animate(run_time=.5).shift((.2, 0, 0)), of.animate(run_time=.5).shift((.1, .1, 0)))}
    s.play(moves.get(does, lambda: of.animate(run_time=1).shift((.3, .1, 0)))(), P.Act(g, {2.0: {R: {"at": cup, "holds": cup}}}))
    there = np.add(lay, np.multiply((.3, .1), P.smooth(2 / 3) if does == "it goes on" else 1))
    assert np.allclose(at(cup), there, atol=1e-6)
    s.wait(.7)
    s.play(P.Act(g, {.8: {R: {"at": (-1, 2.9)}}}))
    assert np.allclose(at(cup), (-1, 2.9), atol=1e-6)
    s.wait(1)
    x = seen(s, tmp_path, pld_ir, "on")[:, 0]
    assert np.allclose(x[round((3.6 if does == "it goes on" else 2.6) * FPS)], there, atol=2e-3) and np.allclose(x[-1], (-1, 2.9), atol=2e-3)
    assert np.linalg.norm(np.diff(x, axis=0), axis=1).max() < .12


#: How the tray's way goes on beside an act, and which share of it is behind it by the second of the act at which a hand takes the cup: 2 of 3.
PACES = {
    "a group's rate": (lambda way, act: P.AnimationGroup(P.AnimationGroup(way, rate_func=P.smooth), act), lambda: P.smooth(P.smooth(2 / 3))),
    "a group in a group": (lambda way, act: P.AnimationGroup(P.AnimationGroup(P.AnimationGroup(way, run_time=2), P.Wait(3), rate_func=P.rush_into), act), lambda: P.smooth(min(P.rush_into(2 / 3) * 1.5, 1))),
    "a succession's rate": (lambda way, act: P.AnimationGroup(P.Succession(P.Wait(1.5), way, rate_func=P.smooth, run_time=3), act), lambda: P.smooth(max(P.smooth(2 / 3) * 1.5 - .5, 0))),
    "a change of speed": (lambda way, act: P.AnimationGroup(P.ChangeSpeed(way, {.3: .5, 1: 2}, rate_func=P.linear), act), None),
    "there and back": (lambda way, act: P.AnimationGroup(way.set_rate_func(P.there_and_back), act), lambda: P.there_and_back(2 / 3)),
    "the act's own": (lambda way, act: P.AnimationGroup(way, act.set_rate_func(P.smooth)), None),
    "both in one group": (lambda way, act: P.AnimationGroup(way, act, rate_func=P.smooth), lambda: P.smooth(2 / 3)),
}


@pytest.mark.parametrize("does", PACES)
def test_it_is_taken_from_where_that_is_at_the_pace_of_what_it_is_in(does, pld_ir, tmp_path) -> None:  # noqa: F811
    """A group's rate or a `ChangeSpeed` brings the tray elsewhere than its time alone would, and the script knows."""
    s, g = P.Scene(fps=FPS), girl()
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-1.2, 2.3, 0))
    cup = P.Square(.12, key="cup").move_to(tray.live.get_center() + (.2, .09, 0))
    s.add(g, tray, cup, P.Dot(key="on").move_to(cup.live.get_center()))
    lay, (together, gone) = at(cup), PACES[does]
    s.play(together(tray.animate(run_time=3).shift((.3, .1, 0)), P.Act(g, {2.0: {R: {"at": cup, "holds": cup}}, 3.0: {R: {"at": cup}}})))
    says = at(cup)
    if gone is not None:
        assert np.allclose(says, np.add(lay, np.multiply((.3, .1), gone())), atol=4e-3)
    s.wait(.6)
    cup.shift((0, .2, 0))
    assert np.allclose(at(cup), says + (0, .2), atol=1e-6)
    s.wait(.5)
    x = seen(s, tmp_path, pld_ir, "on")[:, 0]
    assert np.allclose(x[round(3.4 * FPS)], says, atol=2e-3) and np.allclose(x[-1], says + (0, .2), atol=2e-3)
    assert np.sort(np.linalg.norm(np.diff(x, axis=0), axis=1))[-2] < .06  # nothing jumps but by the line


@pytest.mark.parametrize("cut", [1.0, 2.6], ids=["before he takes it", "after that"])
def test_it_is_taken_from_where_a_cut_of_the_same_play_leaves_it(cut) -> None:
    """What takes no time at all has gone by a second or it hasn't."""
    s, g = P.Scene(fps=FPS), girl()
    tray = P.Rectangle(width=.7, height=.06).move_to((-1.2, 2.3, 0))
    cup = P.Square(.12).move_to(tray.live.get_center() + (.2, .09, 0))
    s.add(g, tray, cup)
    lay = at(cup)
    s.play(tray.animate(run_time=0).shift((.3, .1, 0)).at(cut), P.Act(g, {2.0: {R: {"at": cup, "holds": cup}}, 3.0: {R: {"at": cup}}}))
    assert np.allclose(at(cup), np.add(lay, (.3, .1) if cut < 2 else 0), atol=1e-6)


def test_it_is_put_back_on_what_the_same_play_moves(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), girl()
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-1.2, 2.3, 0))
    cup = P.Square(.12, key="cup").move_to(tray.live.get_center() + (.2, .09, 0))
    s.add(g, tray, cup, P.Dot(key="on").move_to(cup.live.get_center()))
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}, 1.4: {R: {"at": (-1, 2.9)}}}))
    s.play(tray.animate(run_time=2).shift((.4, 0, 0)), P.Act(g, {1: {R: {"at": (-.9, 2.39), "holds": None}}}))
    assert np.allclose(at(cup), (-.7, 2.39), atol=1e-6)  # half the tray's way it goes along
    tray.shift((0, .1, 0))
    assert np.allclose(at(cup), (-.7, 2.49), atol=1e-6)
    s.wait(1)
    assert np.allclose(seen(s, tmp_path, pld_ir, "on")[-1, 0], (-.7, 2.49), atol=2e-3)


@pytest.mark.parametrize("when", ["before", "in the hand", "put back", "put aside"])
@pytest.mark.parametrize("by", ["a line", "a play"])
def test_what_it_stood_on_is_moved_right_after_an_act(by, when, pld_ir, tmp_path) -> None:  # noqa: F811
    """In the frame in which the film has the hand take it or let go: what comes after that in the script does so in the film."""
    s, g = P.Scene(fps=FPS), girl()
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-1.2, 2.4, 0))
    cup = P.Square(.12, key="cup").move_to(tray.live.get_center() + (.2, .09, 0))
    s.add(g, tray, cup, P.Dot(key="on").move_to(cup.live.get_center()))
    go = lambda this: (tray.shift((.2, .1, 0)) if by == "a line" else s.play(tray.animate(run_time=.4).shift((.2, .1, 0)))) if when.startswith(this) else None  # noqa: E731
    s.play(P.Act(g, {.3: {"left arm": .2}}))
    go("before")
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}}))
    go("in the hand")
    assert np.allclose(at(cup), (-1, 2.49) if when != "before" else (-.8, 2.59), atol=1e-6)
    s.play(P.Act(g, {.8: {R: {"at": (-1, 2.9)}}}))
    down = (-.5, 2.9) if when == "put aside" else (-1.1, 2.49)
    s.play(P.Act(g, {.8: {R: {"at": down, "holds": None}}}))
    go("put")
    ends = np.add(down, (.2, .1) if when == "put back" else 0)
    assert np.allclose(at(cup), ends, atol=1e-6)
    s.wait(1)
    x = seen(s, tmp_path, pld_ir, "on")[:, 0]
    assert np.allclose(x[-1], ends, atol=2e-3)
    steps = np.linalg.norm(np.diff(x, axis=0), axis=1)
    assert np.sum(steps > .15) == (by == "a line" and when in ("before", "put back")), steps.round(3)


def test_several_drawings_in_one_group_are_one_thing(pld_ir, tmp_path) -> None:  # noqa: F811
    s, g = P.Scene(fps=FPS), girl()
    a, b, c = P.Square(.2, key="a").move_to((-1.2, 2.6, 0)), P.Square(.1, key="b").move_to((-1.1, 2.7, 0)), P.Square(.1, key="c").move_to((-1.2, 2.45, 0))
    prop = P.VGroup(P.VGroup(a, b), c)
    s.add(g, prop, *(P.Dot(key=f"on {h.node.key}").move_to(h.live.get_center()) for h in (a, b, c)))
    lay = np.array([h.get_center()[:2] for h in (a, b, c)]) - prop.get_center()[:2]
    s.play(P.Act(g, {.8: {R: {"at": prop, "holds": prop}}, 1.4: {R: {"at": (-1, 2.9), "turn": .4}}}))
    s.wait(.5)
    turned = np.add((-1, 2.9), [turn(p, -.4) for p in lay])
    assert np.allclose([at(h) for h in (a, b, c)], turned, atol=2e-3) and np.allclose(seen(s, tmp_path, pld_ir, "on a", "on b", "on c")[-1], turned, atol=2e-3)


#: What a script does with a thing, and where that has its middle.
DOES = {
    "move_to": (lambda s, c: c.move_to((0, 1, 0)), (0, 1)),
    "shift": (lambda s, c: c.shift((.5, 0, 0)), (-.4, 2.7)),
    "several at one moment": (lambda s, c: c.scale(1.5).set_x(.3).rotate(.3).set_y(.2), (.3, .2)),
    "rotate about a point": (lambda s, c: c.rotate(1, about_point=P.ORIGIN), turn(AT, 1)),
    "animate.move_to": (lambda s, c: s.play(c.animate.move_to((0, 1, 0))), (0, 1)),
    "animate.shift and rotate": (lambda s, c: s.play(c.animate.shift((.5, 0, 0)).rotate(.5)), (-.4, 2.7)),
    "animate.scale": (lambda s, c: s.play(c.animate.scale(2)), AT),
    "Rotate about a point": (lambda s, c: s.play(P.Rotate(c, 1, about_point=P.ORIGIN)), turn(AT, 1)),
    "Transform": (lambda s, c: s.play(P.Transform(c, P.Circle(.2).move_to((1, 1, 0)))), (1, 1)),
    "Transform to a copy": (lambda s, c: s.play(P.Transform(c, c.copy().shift((0, 1, 0)))), (-.9, 3.7)),
    "become": (lambda s, c: c.become(c.copy().shift((0, 1, 0))), (-.9, 3.7)),
    "MoveAlongPath": (lambda s, c: s.play(P.MoveAlongPath(c, P.Line((0, 0, 0), (0, 1, 0)))), (0, 1)),
}


@pytest.mark.parametrize("tilt", [0, .3])
@pytest.mark.parametrize("has", [True, False], ids=["in the hand", "put down"])
@pytest.mark.parametrize("does", DOES)
def test_the_script_moves_it_like_any_other(does, has, tilt, pld_ir, tmp_path) -> None:  # noqa: F811
    s, g, cup = P.Scene(fps=FPS), girl(), P.Square(.2, key="cup").move_to((*LIES, 0))
    s.add(g, cup)
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}, 1.4: {R: {"at": (-1, 2.9), "turn": tilt}}, 2: {R: {"at": AT} | ({} if has else {"holds": None})}}))
    do, there = DOES[does]
    do(s, cup)
    s.add(P.Dot(key="on").move_to(cup.live.get_center()))
    s.wait(1)
    assert np.allclose(at(cup), there, atol=1e-3) and np.allclose(seen(s, tmp_path, pld_ir, "on")[-1, 0], there, atol=1e-3)


@pytest.mark.parametrize("parts", [1, 2])
@pytest.mark.parametrize("since", [0, .6], ids=["at once", "later"])
@pytest.mark.parametrize("by", ["a line", "a play"])
def test_moved_in_the_hand_it_goes_as_far_as_it_is_told(by, since, parts, pld_ir, tmp_path) -> None:  # noqa: F811
    """The hand that is on it doesn't go after it, which would take it along once more; and it stays so in the hand."""
    s, g = P.Scene(fps=FPS), girl()
    pen = P.VGroup(P.Rectangle(width=.5, height=.05).move_to((*LIES, 0)), P.Dot(radius=.02).move_to((LIES[0] + .1, LIES[1], 0)))
    pen = pen if parts == 2 else pen[0]
    s.add(g, pen, P.Dot(key="on").move_to((pen if parts == 1 else pen[0]).live.get_center()))
    s.play(P.Act(g, {.8: {R: {"at": pen, "holds": pen}}}))
    if since:
        s.wait(since)
    pen.shift((.1, .2, 0)) if by == "a line" else s.play(pen.animate(run_time=.5).shift((.1, .2, 0)))
    assert np.allclose(at(pen), np.add(LIES, (.1, .2)), atol=1e-6)
    s.wait(.5)
    s.play(P.Act(g, {.8: {R: {"at": (-1, 2.9), "turn": .5}}}))
    assert np.allclose(at(pen), np.add((-1, 2.9), turn((.1, .2), -.5)), atol=1e-6)
    s.wait(1)
    x = seen(s, tmp_path, pld_ir, "on")[:, 0]
    k = round((.8 + since + (.5 if by == "a play" else 0) + .4) * FPS)
    assert np.allclose(x[k], np.add(LIES, (.1, .2)), atol=2e-3) and np.allclose(x[-1], np.add((-1, 2.9), turn((.1, .2), -.5)), atol=2e-3)


@pytest.mark.parametrize("since", [0, .6], ids=["at once", "later"])
@pytest.mark.parametrize("by", ["a line", "a play"])
@pytest.mark.parametrize("stood", ["on a tray that a hand holds", "on one that goes by the time", "by the time itself"])
def test_taken_off_what_moves_it_goes_as_far_as_it_is_told(stood, by, since, pld_ir, tmp_path) -> None:  # noqa: F811
    """The film alone knows where it lay by itself as the hand took it, and the hand goes on being there whatever the script does with the thing."""
    s, g, h = P.Scene(fps=FPS), girl(), girl().shift((-2.6, 0, 0))
    sways = lambda t: 2.6 + .05 * (X.sin(3 * t) if isinstance(t, X.Expr) else math.sin(3 * t))  # noqa: E731
    held, itself = stood == "on a tray that a hand holds", stood == "by the time itself"
    tray = P.Rectangle(width=.7, height=.06, key="tray").move_to((-1.2, 2.3 if held else sways(P.time()), 0))
    cup = P.Square(.12, key="cup").move_to((-1, sways(P.time()), 0) if itself else tray.live.get_center() + (.2, .09, 0))
    s.add(g, h, tray, cup, *(P.Dot(key=k).move_to(x.live.get_center()) for k, x in (("on", cup), ("hand", h[L]))))
    s.play(P.Act(g, {.5: {R: {"at": tray, "holds": tray}}, 1.0: {R: {"at": (-1.2, 2.6)}}})) if held else s.wait(1)
    s.play(P.Act(h, {.8: {L: {"at": cup, "holds": cup}}}))
    if since:
        s.wait(since)
    cup.shift((.1, .2, 0)) if by == "a line" else s.play(cup.animate(run_time=.5).shift((.1, .2, 0)))
    if held:
        assert np.allclose(at(cup), (-.9, 2.89), atol=1e-3)
    s.wait(.5)
    if not itself:  # of which nobody but the film knows where it then is
        s.play(P.Act(h, {.8: {L: {"at": (-1.4, 2.9)}}}))
        s.wait(1)
    x = seen(s, tmp_path, pld_ir, "on", "hand")
    k, had = round((1.8 + since + (.5 if by == "a play" else 0) + .45) * FPS), round(1.8 * FPS)
    told = np.array((.1, .2) if by == "a line" and not since else (0, 0))  # is in it by then
    assert np.allclose(x[k, 1], x[had, 1], atol=5e-3) and np.allclose(x[had, 0] - told, x[had, 1], atol=5e-3)  # the hand is where the thing was, and stays there
    if itself:
        assert np.allclose(x[k, 0], (-.9, sways(k / FPS) + .2), atol=2e-3)
    else:
        assert np.allclose(x[k, 0] - x[k, 1], (.1, .2), atol=5e-3) and np.allclose(x[-1, 0], (-1.3, 3.1), atol=2e-3) and np.allclose(x[-1, 1], (-1.4, 2.9), atol=5e-3)
    assert np.sum(np.linalg.norm(np.diff(x[:, 0], axis=0), axis=1) > .12) == (by == "a line")


@pytest.mark.parametrize("how", ["a line", "a play"])
@pytest.mark.parametrize("has", [True, False], ids=["in the hand", "put down"])
@pytest.mark.parametrize("tilt", [0, .5])
def test_a_stretch_of_what_a_hand_has_turned_goes_along_the_scenes_axes(tilt, has, how, pld_ir, tmp_path) -> None:  # noqa: F811
    """As that of anything else that is turned, though it is a shear in the thing's own place."""
    s, g, cup = P.Scene(fps=FPS), girl(), P.Polygon(*((LIES[0] + x, LIES[1] + y, 0) for x, y in ((-.1, -.1), (.1, -.1), (.1, .1), (-.1, .1))), key="cup")
    s.add(g, cup)
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}, 1.4: {R: {"at": AT, "turn": tilt} | ({} if has else {"holds": None})}}))
    was = [cup.width, cup.height]
    cup.stretch(2, 0) if how == "a line" else s.play(cup.animate.stretch(2, 0))
    assert np.allclose(at(cup), AT, atol=1e-3) and np.allclose([cup.width, cup.height], np.multiply(was, (2, 1)), atol=1e-5)
    s.wait(1)
    W = np.array([float.fromhex(v) for v in values(s, tmp_path, pld_ir)[-1]["cup"]["world"]]).reshape(4, 4)
    x = np.array([(LIES[0] + x, LIES[1] + y) for x in (-.1, .1) for y in (-.1, .1)]) @ W[:2, :2] + W[3, :2]
    assert np.allclose(np.ptp(x, axis=0), np.multiply(was, (2, 1)), atol=2e-3) and np.allclose((x.max(0) + x.min(0)) / 2, AT, atol=2e-3)


def test_a_copy_of_it_is_nobodys(pld_ir, tmp_path) -> None:  # noqa: F811
    """It stays where the thing was, for another hand to take."""
    s, g, cup = P.Scene(fps=FPS), girl(), P.Square(.2, key="cup").move_to((*LIES, 0))
    s.add(g, cup)
    s.play(P.Act(g, {.8: {R: {"at": cup, "holds": cup}}, 1.4: {R: {"at": (-1, 2.9), "turn": .3}}}))
    two = cup.copy()
    s.add(two, *(P.Dot(key=k).move_to(h.live.get_center()) for k, h in (("on", cup), ("on two", two))))
    assert np.allclose(two.get_corner(P.UR), cup.get_corner(P.UR), atol=1e-6)  # and as that was turned
    s.play(P.Act(g, {.8: {R: {"at": (-.9, 2.6), "holds": None}}}))
    three = cup.copy()
    assert np.allclose([at(cup), at(two), at(three)], [(-.9, 2.6), (-1, 2.9), (-.9, 2.6)], atol=1e-3)
    s.play(P.Act(g, {.8: {L: {"at": two, "holds": two}}, 1.6: {L: {"at": (-.6, 2.8)}}}))
    s.wait(.5)
    assert np.allclose(at(two), (-.6, 2.8), atol=1e-3)
    assert np.allclose(seen(s, tmp_path, pld_ir, "on", "on two")[-1], ((-.9, 2.6), (-.6, 2.8)), atol=2e-3)


@pytest.mark.parametrize("has", [True, False], ids=["with it", "who put it down"])
def test_a_copy_of_who_carries_stands_as_they_do(has, pld_ir, tmp_path) -> None:  # noqa: F811
    s, g, cup = P.Scene(fps=FPS), girl(), P.Square(.2, key="cup").move_to((*LIES, 0))
    s.add(g, cup)
    s.play(P.Act(g, {.8: {R: {"at": cup, "by": (.1, .03), "holds": cup}}, 1.4: {R: {"at": (-1, 2.9), "turn": .3} | ({} if has else {"holds": None})}}))
    s.wait(.6)
    two = g.copy()
    s.add(two)
    assert np.allclose(at(two[R]), at(g[R]), atol=1e-6)
    s.add(*(P.Dot(key=k).move_to(f[R].live.get_center()) for k, f in (("one", g), ("other", two))))
    s.play(P.Act(two, {.8: {R: {"at": (-.7, 2.4)}}}))  # it has nothing: its palm goes there
    s.play(P.Act(g, {.8: {R: {"at": (-.8, 2.5)}}}))
    s.wait(.6)
    assert np.allclose(at(two[R]), (-.7, 2.4), atol=1e-3) and (not has or np.allclose(at(cup), (-.8, 2.5), atol=1e-3))
    x = seen(s, tmp_path, pld_ir, "one", "other")
    k = round(1.95 * FPS)
    assert np.allclose(x[k, 0], x[k, 1], atol=1e-6) and np.allclose(x[-1, 1], (-.7, 2.4), atol=2e-3)


def test_let_go_and_nothing_else_opens_it(film) -> None:  # noqa: F811
    s, g, rope = pulling(drawings=True)
    s.play(P.Act(g, {.8: {R: {"at": (-1.3, 2.9), "round": rope}}}))
    s.play(P.Act(g, {.6: {R: {"round": None}}}))
    s.wait(.5)
    draws, of = film(s), ("rope", "coat", "g r flat", "g r palm", "g r thumb")
    assert painted(draws, 22, *of) == "coat g r palm rope g r thumb" and painted(draws, 44, *of) == "rope coat g r flat"


def test_it_is_aimed_in_a_later_act_than_took_it(pld_ir, tmp_path) -> None:  # noqa: F811
    """It turns to its way as it does in the act that takes it, and never the longer way round."""
    s, g, pen = P.Scene(fps=FPS), girl(), P.Rectangle(width=.5, height=.05, key="pen").move_to((*LIES, 0))
    s.add(g, pen, P.Dot(key="on").move_to(pen.live.get_center()))
    s.play(P.Act(g, {.8: {R: {"at": pen, "holds": pen}}}))
    s.play(P.Act(g, {.8: {R: {"at": (-1.0, 2.4), "with": (LIES[0] + .25, LIES[1]), "aims": "down"}}}))
    assert np.allclose(at(pen), (-1.0, 2.65), atol=2e-3)
    s.wait(.6)
    x = seen(s, tmp_path, pld_ir, "on")[:, 0]
    assert np.allclose(x[-1], (-1.0, 2.65), atol=2e-3) and np.abs(np.diff(np.unwrap(frames(s, tmp_path, pld_ir, "pen")[:, 0, 2]))).sum() < 2


#: What becomes of a pen between the line that says a point on it in numbers and the act that uses it by that.
MOVES = {
    "shift": lambda s, pen, tray: pen.shift((.3, 0, 0)),
    "rotate and scale": lambda s, pen, tray: pen.rotate(.7).scale(1.4),
    "stretch": lambda s, pen, tray: pen.stretch(2, 0),
    "flip": lambda s, pen, tray: pen.flip(),
    "part by part": lambda s, pen, tray: [part.shift((.1, .2, 0)) for part in pen],
    "a part more": lambda s, pen, tray: pen.add(P.Dot(radius=.02).move_to(pen)).shift((.1, .1, 0)),
    "what it stands on": lambda s, pen, tray: tray.shift((.2, .1, 0)),
    "a play": lambda s, pen, tray: s.play(pen.animate(run_time=.4).shift((.2, .1, 0)).rotate(.5)),
}


@pytest.mark.parametrize("when", ["both made before it", "the use made before it", "after a play", "in the hand"])
@pytest.mark.parametrize("does", MOVES)
def test_a_point_said_of_a_thing_in_numbers_goes_along_with_that(does, when, pld_ir, tmp_path) -> None:  # noqa: F811
    """It is on the thing as that lies at the line that says it, whatever is done to the thing before it is played and whichever act is made first."""
    s, g = P.Scene(fps=FPS), girl()
    tray = P.Rectangle(width=.7, height=.06).move_to((-1.2, 2.4, 0))
    x, y, z = tray.live.get_center() if does == "what it stands on" else (*LIES, 0)
    pen = P.VGroup(P.Rectangle(width=.5, height=.05).move_to((x, y, z)), P.Dot(radius=.02).move_to((x + .25, y, z)))
    s.add(g, tray, pen, P.Dot(key="nib").move_to(pen[1].live.get_center()))
    take = lambda: P.Act(g, {.8: {R: {"at": pen, "holds": pen}}})  # noqa: E731
    use = lambda: P.Act(g, {.8: {R: {"at": (-1.1, 2.4), "with": tuple(at(pen[1])), "aims": "down"}}})  # noqa: E731
    if when in ("after a play", "in the hand"):
        s.play(P.Act(g, {.3: {"left arm": .2}}) if when == "after a play" else take())
    first = take() if when == "both made before it" else None
    then = use()
    MOVES[does](s, pen, tray)
    if when != "in the hand":
        s.play(first or take())
    s.play(then)
    s.wait(1)
    assert np.allclose(at(pen[1]), (-1.1, 2.4), atol=1e-3) and abs(at(pen[0])[0] + 1.1) < 5e-3 and at(pen[0])[1] > 2.6
    assert np.allclose(seen(s, tmp_path, pld_ir, "nib")[-1, 0], (-1.1, 2.4), atol=2e-3)


def test_a_place_on_a_thing_is_told_beside_another_scene() -> None:
    """A script that has made one film with things in hands makes another, in which nothing is known of those."""
    kept = []
    for _ in range(2):
        s, g, pen = P.Scene(fps=FPS), girl().shift((.1, 0, 0)), P.Rectangle(width=.5, height=.05).move_to((*LIES, 0))
        s.add(g, pen)
        s.play(P.Act(g, {.8: {R: {"at": pen, "holds": pen}}}))
        s.play(g.animate.shift((.1, 0, 0)))
        end = (pen.get_center() + (.25, 0, 0))[:2]
        s.play(P.Act(g, {.8: {R: {"at": (-1.0, 2.4), "with": tuple(end), "aims": "down"}}}))
        assert np.allclose(at(pen), (-1.0, 2.65), atol=2e-3)
        kept.append((s, g, pen))


@pytest.mark.parametrize("to", ["a joint", "a part"])
def test_a_hat_attached_to_a_figure_goes_by_its_acts(to, pld_ir, tmp_path) -> None:  # noqa: F811
    """Its joints and parts follow values, and an act changes nothing but those."""
    s, g = P.Scene(fps=FPS), girl()
    face, hat = P.Circle(.4).move_to((0, 3.9, 0)), P.Square(.3, key="hat").move_to((.1, 4.5, 0))
    g.add(face, on="head")
    s.add(g, hat)
    s.wait(.1)
    hat.attach_to(g["head"] if to == "a joint" else face)
    s.play(P.Act(g, {.4: {"head": .5, "body": -.2}}))
    s.play(P.Act(g, {.4: {"head": -.3}}), g.animate.shift((.7, 0, 0)))
    says = hat.get_center()[:2]
    assert np.linalg.norm(says - (.8, 4.5)) > .1  # not where the shift alone would have it
    hat.detach()
    s.play(P.Act(g, {.4: {"head": .4}}))
    s.wait(.1)
    assert np.allclose(hat.get_center()[:2], says, atol=1e-6)
    x, y, angle, *_ = frames(s, tmp_path, pld_ir, "hat")[-1, 0]
    assert np.allclose((x, y) + np.array(turn((.1, 4.5), angle)), says, atol=2e-3)


def test_what_took_the_place_of_a_part_goes_on_with_the_figure(pld_ir, tmp_path) -> None:  # noqa: F811
    """An act says values, whoever follows them: the star that stands for the face goes where that would have gone, as the patch does that lay with it."""
    s, g = P.Scene(fps=FPS), girl()
    face, patch, star = (P.Square(.4, key=key).move_to((0, 3.9, 0)) for key in ("face", "patch", "star"))
    g.add(face, on="head")
    g.add(patch, on="head")
    s.add(g)
    s.play(P.Act(g, {.4: {"head": .4}}))
    s.wait(.4)
    star.move_to(face)
    s.play(P.ReplacementTransform(face, star), run_time=.2)
    s.play(P.Act(g, {.4: {"head": -.3, "body": .2}}))
    s.play(g.animate.shift((.7, 0, 0)), run_time=.2)
    s.wait(.1)
    ev, last = Evaluated(pld_ir, s, tmp_path), []
    for k in range(round(1 * FPS) + 1, len(ev.frames)):
        at = [(q.min(0) + q.max(0)) / 2 for name in ("star", "patch") for q in (np.asarray(ev.points(name, k))[:, :2],)]
        assert np.allclose(*at, atol=2e-3), k
        last.append(at[0])
    assert np.linalg.norm(last[-1] - last[0]) > .5  # and it did go
