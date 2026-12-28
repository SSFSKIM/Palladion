"""Solid figures that walk: the plain form's feet stay where they were put, and in a scene a walk is a change of place with a body that goes along."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import walking as W
from palladion.figures.figure import Figure
from palladion.rig import walk as G
from palladion.rig.tests.test_figure import values

from .test_stage import file  # noqa: F401  (a fixture)

FPS = 24


def on_the_ground(way, leg):
    """Where a foot is over the ground at each of its rows, in the figure's space as it stood at first, and whether it stands."""
    zero = 0 * way.times
    turn, at = way.rows.get(("place", "turn"), zero), np.stack([way.rows.get(("place", k), zero) for k in "xyz"], 1)
    off = np.stack([way.rows.get((leg.name, k), zero) for k in "xyz"], 1) + leg.end
    c, s = np.cos(turn), np.sin(turn)
    p = np.stack([c * off[:, 0] - s * off[:, 1], s * off[:, 0] + c * off[:, 1], off[:, 2]], 1) + at
    stands = np.ones(len(turn), bool)
    for off_, on, *_ in way.feet[leg.name]:
        stands &= (way.q < off_ - .35) | (way.q > on + .22)
    return p, stands


@pytest.mark.parametrize("path, ends", [([(0, 0), (0, -2.5)], None), ([(0, 0), (-1.2, 1.4)], .4), ([(0, 0), (.7, -1), (0, -2.4)], None), (None, 2.5)], ids=["ahead", "behind it", "round", "on the spot"])
def test_a_foot_on_the_ground_stays_there(path, ends, file):  # noqa: F811
    F = Figure(file)
    path = None if path is None else W.Path(path)
    way = W.Way(F, path, 0.0 if path is None else path.long, [G.NATURAL], ends=ends)
    for leg in F.legs:
        p, stands = on_the_ground(way, leg)
        parts = np.split(np.flatnonzero(stands), np.flatnonzero(np.diff(np.flatnonzero(stands)) > 1) + 1)
        assert len(parts) >= 2 and max(np.ptp(p[i], axis=0).max() for i in parts if len(i)) < .004, (leg.name, [(way.q[i[0]].round(2), way.q[i[-1]].round(2), np.ptp(p[i], axis=0).round(4)) for i in parts])
        assert all(abs(v[0]) < 1e-9 and abs(v[-1]) < 1e-9 for n, v in way.rows.items() if n[0] != "place")
    if ends is not None:
        assert math.remainder(way.far[1] - ends, 2 * math.pi) == pytest.approx(0, abs=1e-9)
    if path is not None:
        assert np.allclose(way.far[0][:2], path.place(path.long))


def test_it_walks_to_a_thing_and_goes_on_from_there(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.shift((1, .5, 0)).rotate(.7, axis=(0, 0, 1), about_point=(1, .5, 0))
    table = P.Box(.8, .4, .7).move_to((-1.5, -1.5, .35))
    s.add(girl, table)
    girl["left foot"], girl["head"]
    first, then = P.Walk(girl, to=table), P.Walk(girl, to=(.5, .5), facing=(.5, -3, 0), mood="hurried")  # both made before one is played
    s.play(first)
    here = girl.get_center()
    assert np.hypot(*(np.asarray(here)[:2] - (-1.5, -1.5))) < .95
    s.play(then, P.Act(girl, {.5: {"right hand": {"at": "chin"}, "gaze": table}}))
    s.play(P.Walk(girl, by=-.5))
    s.wait(.2)
    A, b = girl._stands_at()
    rows = values(s, tmp_path, pld_ir)
    assert np.allclose(b, (.5, 1.0, 0), atol=1e-6) and np.allclose(A, np.eye(3), atol=1e-6)
    world = np.array([[float.fromhex(v) for v in r["at left foot"]["world"][12:15]] for r in rows])
    assert np.allclose(world[-1], A @ np.asarray(girl.plain.rig.bones[girl.plain.card.side(girl.plain.card.body["foot"], "left")]["rest"])[:3, 3] + b, atol=1e-4)
    low = world[:, 2].min()
    still = np.hypot(*np.diff(world[:, :2], axis=0).T)[(world[1:, 2] < low + .003) & (world[:-1, 2] < low + .003)]
    assert len(still) > 20 and np.median(still) < 2e-4


def test_what_a_walk_refuses(file):  # noqa: F811
    girl = P.Figure(file)
    with pytest.raises(ValueError, match="say one of them"):
        P.Walk(girl)
    with pytest.raises(ValueError, match="nowhere to go"):
        P.Walk(girl, to=(0, 0, 0))
    with pytest.raises(TypeError, match="bouncy"):
        P.Walk(girl, by=1, bouncy=2)


def test_it_sits_down_before_what_it_turned_its_back_to_and_stands_up(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    stool = P.Cylinder(radius=.18, height=.05).move_to((0, -2, .42))
    s.add(girl, stool)
    s.play(P.Walk(girl, to=stool, facing="away"))
    A, b = girl._stands_at()
    assert np.allclose(A @ (0, -1, 0), (0, 1, 0), atol=1e-6) and np.allclose(b[:2], (0, -2 + W.BEFORE * girl.plain.legs[0].long), atol=1e-6)
    leg = girl["left foot"].get_center()
    s.play(P.Act(girl, {(0, 1): {"hips": {"at": stool}}}))
    assert np.allclose(girl["left foot"].get_center(), leg, atol=.03)
    low = girl["hips"].get_center()[2]
    s.play(P.Act(girl, {(0, 1): {"hips": {"at": None}}}))
    assert girl["hips"].get_center()[2] > low + .15
    s.play(P.Walk(girl, by=.6))
    assert np.allclose(girl._stands_at()[1][:2], (0, b[1] + .6), atol=1e-6)
    s.play(P.Act(girl, {(0, 1): {"hips": {"at": (0, -1.6, .45)}}}))
    with pytest.raises(ValueError, match="have it stand up first"):
        s.play(P.Walk(girl, by=1))


def ends(s, girl, tmp_path, pld_ir):  # noqa: F811
    """Where it stands on the last frame, and how far to its left it is turned."""
    r = values(s, tmp_path, pld_ir)[-1]
    w = [float.fromhex(v) for v in r[girl.node.key]["world"]]
    return np.array(w[12:14]), math.atan2(w[1], w[0])


@pytest.mark.parametrize("way", ["one play", "moved since", "a copy"])
def test_a_walk_begins_where_the_figure_is_then(way, file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, key="girl")
    s.add(girl)
    if way == "one play":
        s.play(P.Sequential(girl.animate.shift((3, 0, 0)), P.Walk(girl, to=(0, -2))))
    elif way == "moved since":
        w = P.Walk(girl, to=(0, -1))
        short = w.seconds
        girl.shift((0, 6, 0))
        s.play(w)
        assert w.seconds > 2 * short and w.length[1] == w.seconds
        s.play(P.Walk(girl, to=(0, -2)))
    else:
        a, girl = P.Walk(girl, to=(1, 1)), girl.copy()
        girl.node.key = "girl2"
        girl.shift((-1, 0, 0))
        s.add(girl)
        s.play(a, P.Walk(girl, to=(0, -2)))
    at, _ = ends(s, girl, tmp_path, pld_ir)
    assert np.allclose(at, (0, -2), atol=1e-5)


def test_what_comes_after_a_walk_waits_for_the_steps_it_turns_out_to_take(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    jaw = "face", ("number", "jawOpen")
    s.add(girl, P.Dot(key="jaw").shift(girl._value(jaw).value * P.RIGHT))
    walk = P.Walk(girl, to=(0, -1))
    short = walk.seconds
    girl.shift((9, 0, 0))
    s.play(walk, P.Act(girl, {.2: {"jawOpen": .3}}).at(walk.end), P.Sequential(P.Wait(short + 1), P.Act(girl, {.2: {"jawOpen": 1}})))
    assert walk.seconds > short + 1.5
    s.wait(1)
    assert girl.get_pose()[jaw] == pytest.approx(.3)
    assert float.fromhex(values(s, tmp_path, pld_ir)[-1]["jaw"]["properties"]["translation"][0]) == pytest.approx(.3, abs=1e-6)


def test_a_timeline_written_as_one(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, key="girl")
    s.add(girl)
    second, first = P.Walk(girl, to=(-1, -2), facing=(-1, -9)), P.Walk(girl, to=(1, 1))  # made in another order than they are played
    s.timeline = P.Sequential(first, second)
    at, turn = ends(s, girl, tmp_path, pld_ir)
    assert np.allclose(at, (-1, -2), atol=1e-5) and turn == pytest.approx(0, abs=1e-5)
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, key="girl")
    s.add(girl)
    s.timeline = P.Sequential(girl.animate.shift((3, 0, 0)), P.Walk(girl, to=(0, -2)))
    (after := tmp_path / "after").mkdir()
    assert np.allclose(ends(s, girl, after, pld_ir)[0], (0, -2), atol=1e-5)  # from where the change before it left the girl
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    s.timeline = P.Sequential(P.Act(girl, {1: {"hips": {"at": (0, .05, .45)}}}), P.Walk(girl, by=1))
    with pytest.raises(ValueError, match="have it stand up first"):
        s.to_wire()


def test_it_may_not_sit_while_it_walks_but_as_it_has_come(file):  # noqa: F811
    for at, fine in ((1.0, False), (9.0, True)):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        s.add(girl)
        walk = P.Walk(girl, to=(0, -2))
        at = min(at, walk.seconds + .6)
        s.play(walk, P.Act(girl, {at: {"hips": {"at": (0, -1.7, .45)}}}, within={"hips": .5}))
        if fine:
            s.to_wire()
        else:
            with pytest.raises(ValueError, match="have it stand up first"):
                s.to_wire()


def test_it_sits_down_out_of_its_turn_and_rises_into_a_step(file, pld_ir, tmp_path):  # noqa: F811
    """`walk.there` is when its last foot is down; a walk may begin in the last part of a rise. It turns clear of the seat, looks back at it, and no foot slides."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    stool = P.Cylinder(radius=.18, height=.05).move_to((0, -2, .42))
    s.add(girl, stool)
    walk = P.Walk(girl, to=stool, facing="away")
    rows, leg = walk._way.rows, girl.plain.legs[0].long
    assert walk.seconds - 1 < walk.there < walk.seconds and np.abs(rows["head", "turn"]).max() > .8 and rows["head", "nod"].min() < -.2
    half = np.argmin(np.abs(np.abs(rows["place", "turn"]) - math.pi / 2))
    assert np.hypot(rows.get(("place", "x"), 0 * walk._way.times)[half], rows["place", "y"][half] + 2) > (W.BEFORE + .06) * leg
    s.play(walk, P.Act(girl, {(walk.there, walk.there + .9): {"hips": {"at": stool}}}))
    rise = P.Act(girl, {(.1, 1.0): {"hips": {"at": None}}})
    s.play(rise, P.Walk(girl, by=1.2).at(rise.start + .75))
    girl["left foot"], girl["right foot"]
    r = values(s, tmp_path, pld_ir)
    for side in ("left", "right"):
        at = np.array([[float.fromhex(v) for v in x[f"at {side} foot"]["world"][12:15]] for x in r])
        slides = np.linalg.norm(np.diff(at[:, :2], axis=0), axis=1)[(np.abs(np.diff(at[:, 2])) < 1e-4) & (at[1:, 2] < np.median(at[:, 2]) + .004)]
        assert slides.max() < .02


def test_the_steps_to_a_thing_are_even_and_the_last_is_shorter(file):  # noqa: F811
    for far in (1.3, 1.7, 2.2, 2.9):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        s.add(girl)
        steps = np.diff(P.Walk(girl, to=(0, -far))._way.walk.parts[-1].falls)
        assert np.ptp(steps[:-1]) < 1e-9 and steps[-1] < .85 * steps[0] and steps.max() < 1.1 * W.G.USUAL.stride * girl.plain.legs[0].long


def test_a_walk_later_in_the_film_changes_no_pose_before_it(file, pld_ir, tmp_path):  # noqa: F811
    got = []
    for walks in (False, True):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, loose=False)
        s.add(girl)
        girl["right hand"]
        s.play(P.Act(girl, {.5: {"right hand": {"at": "right side", "by": (-.15, -.1, .1)}}}))
        if walks:
            s.play(P.Walk(girl, by=1))
        s.wait(1)  # in which it comes to rest
        (to := tmp_path / str(walks)).mkdir()
        rows = [[float.fromhex(v) for v in r["at right hand"]["properties"]["translation"]] for r in values(s, to, pld_ir)]
        got += [rows[FPS // 2], rows[-1]]
    assert np.allclose(got[2:], got[:2], atol=1e-6)


@pytest.mark.parametrize("to", [(0, 2), (.5, 2), (1.5, 1.5), (0, -2), (.3, .1)])
@pytest.mark.parametrize("ends", [None, 1.0])
def test_a_body_that_cannot_turn_where_it_stands_goes_round_a_bend(to, ends):
    path = W.driven([np.zeros(2), to], .4, ends)
    s = np.linspace(0, path.long, 2000)
    turn = path.turn(s)
    assert turn[0] == pytest.approx(0, abs=.08) and np.allclose(path.place(path.long), to)
    least = .4 if np.hypot(*to) > 1 else .05
    assert np.abs(np.gradient(turn, s)).max() < 1.3 / least and path.long < np.hypot(*to) + 4 * math.pi * .4
    if ends is not None:
        assert math.remainder(turn[-1] - ends, 2 * math.pi) == pytest.approx(0, abs=.08)


def test_weight_shows_in_a_walk(file):  # noqa: F811
    """The hips go over the foot that stays before the other leaves; a leg lands nearly straight, gives after that, and carries the hips highest over itself."""
    F = Figure(file)
    way = W.Way(F, W.Path([(0, 0), (0, -2.5)]), 2.5, [G.USUAL])
    at = lambda n, q: float(np.interp(q, way.q, way.rows[n]))  # noqa: E731
    first = min(way.feet, key=lambda n: way.feet[n][0][0])
    stays = next(leg for leg in F.legs if leg.name != first)
    assert at(("hips", "x"), way.feet[first][0][0]) * (1 if stays.side == 0 else -1) > .3 * abs(way.rows["hips", "x"]).max()
    for k in (2, 3):
        lands, low, high = (at(("hips", "z"), k + u) for u in (0.0, W.LOWEST, W.HIGHEST))
        assert low < lands - .004 * way.leg and high > low + .02 * way.leg


def test_who_sits_down_has_weight(file):  # noqa: F811
    """It comes onto its seat without slowing, bows on the way there and before it rises, and its hands lie on its legs while nothing is said of them."""
    F = Figure(file)
    A = F.act({(0, 1): {"hips": {"at": (0, .3, .45)}}, (3, 4): {"hips": {"at": None}}}, alive=0, seconds=5)
    on = next(w for c, w in A.ways.items() if c[0] == "hips" and c[1][0] == "on")
    assert on(1.0) - on(.95) > .04 and on(1.0) == 1 and on(3.15) == 1 and on(4.0) == 0
    bows = A.ways["hips", ("bows",)]
    assert bows(.6) > .9 and bows(1.0) == 1 and bows(1.6) == 0 and bows(3.2) > .4 and bows(4.0) == 0
    S = A.state(np.array([0.0, 2.5, 5.0]))
    hand, hip = (S.matrix(F.card.side(F.card.body[k], "left"))[:, :3, 3] for k in ("hand", "leg"))
    assert hand[1, 1] < hip[1, 1] - .1 and hand[1, 2] > hip[1, 2] and np.allclose(hand[0], hand[2], atol=1e-6)


def test_where_one_who_rose_is_can_be_asked(file):  # noqa: F811
    s, girl = P.Scene(), P.Figure(file, alive=0)
    s.add(girl)
    was = girl["head"].get_center()
    s.play(P.Act(girl, {0: {"hips": {"at": (0, .3, .45)}}, (.8, 1.8): {"hips": {"at": None}}}))
    assert np.allclose(girl["head"].get_center(), was, atol=5e-3)


def test_who_rises_draws_a_foot_back_before_it_leans(file):  # noqa: F811
    F = Figure(file)
    A = F.act({0: {"hips": {"at": (0, .3956, .5)}}, (2, 3): {"hips": {"at": None}}}, alive=0, seconds=5)
    t = np.linspace(0, 5, 251)
    S = A.state(t)
    feet = [S.matrix(F.card.side(F.card.body["foot"], s))[:, :3, 3] for s in ("left", "right")]
    goes, stays = sorted(feet, key=lambda p: -np.ptp(p[:, 1]))
    at = lambda s: int(round(s * 50))  # noqa: E731
    assert goes[at(1.95), 1] - goes[at(1.3), 1] > .08 > .04 > np.ptp(stays[:, 1])
    assert goes[:, 2].max() > goes[0, 2] + .015 and np.allclose(goes[-1], goes[0], atol=1e-3)
    bows = A.ways["hips", ("bows",)]
    assert bows(1.99) < .01


def test_who_has_its_back_to_a_seat_steps_back_to_it(file):  # noqa: F811
    s, girl, stool = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Box(.3, .3, .45).move_to((.02, .75, .225))
    s.add(girl, stool)
    walk = P.Walk(girl, to=stool, facing="away")
    turn = walk._way.rows.get(("place", "turn"), np.zeros(1))
    s.play(walk)
    A, b = girl._stands_at()
    assert abs(turn).max() < .3 and .2 < b[1] < .6 and walk.steps <= 3
    assert np.abs(walk._way.rows["head", "turn"]).max() > .8  # it looks back at it over its shoulder


def test_feet_that_went_round_with_a_look_stay_there_until_a_walk_lifts_them(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, thing = P.Scene(fps=60), P.Figure(file, alive=0), P.Sphere(radius=.1).move_to((1.2, 3, 1.5))
    s.add(girl, thing)
    act = P.Act(girl, {.5: {"gaze": {"at": thing, "head": 1}}, 2.5: {"brows": {"up": .1}}})
    s.play(act)
    assert max(np.hypot(*v[:2]) for v in girl._feet_now().values()) > .05
    s.play(P.Walk(girl, to=thing))
    girl["left foot"], girl["right foot"]
    r = values(s, tmp_path, pld_ir)[int(2.5 * 60):]
    for side in ("left", "right"):
        at = np.array([[float.fromhex(v) for v in x[f"at {side} foot"]["world"][12:15]] for x in r])
        low = at[:, 2] < at[-1, 2] + .004
        lifts = int(np.argmin(low))  # its first frame in the air
        assert np.ptp(at[:lifts, :2], axis=0).max() < .012, side


def test_a_walk_with_a_clock_of_its_own_says_when_it_is_there_by_that(file):  # noqa: F811
    girl = P.Figure(file, alive=0)
    even, slow = P.Walk(girl, by=1.0), P.Walk(girl, by=1.0, rate_func=lambda p: p * p)
    whole = even._way.seconds  # with what of it goes on after its end, which one with a clock of its own has in it
    assert even.there == pytest.approx(even.seconds, abs=.1) and slow.seconds == whole
    assert slow.there / whole == pytest.approx((even.there / whole) ** .5, abs=2e-3) and slow.there > even.there


@pytest.mark.parametrize("far", [.7, 1.1, 1.5, 1.9, 2.4])
def test_no_step_after_a_short_first_one_is_longer_than_steps_are(file, far):  # noqa: F811
    F = Figure(file)
    for aside in (math.pi / 2, -1.0, .4):
        way = W.Way(F, W.Path([(0, 0), (far * math.sin(aside), -far * math.cos(aside))]), far, [G.NATURAL])
        steps = np.diff(np.r_[0.0, np.unique(np.round(way.walk.parts[-1].falls, 9))])
        assert steps[steps > 1e-6].max() <= G.LONGEST * G.NATURAL.stride * G.Limbs(way.side).leg * 1.001, (aside, steps)
