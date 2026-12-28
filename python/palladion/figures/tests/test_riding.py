"""A solid figure on what moves: what is above its hips comes after them, a tilt is taken back, legs that reach no ground hang."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rate import linear, smooth
from palladion.rig.tests.test_figure import values

from .test_stage import FPS, file  # noqa: F401  (a fixture)

PARTS = ("hips", "chest", "head", "left foot")


def ridden(file, pld_ir, tmp_path, move, high=.45, by="a seat", seconds=1.0):  # noqa: F811
    """Where parts of a figure are in the scene, less where its seat is, and which way is up in its head, frame by frame, as `move` moves what it is on."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=.25, loose=False)
    seat = P.Box(.4, .4, .05, key="seat").move_to((0, 0, high))
    if by == "a seat":
        s.add(seat, girl)
        what = seat
    else:
        s.add(what := P.Group(seat, girl))
    for name in PARTS:
        girl[name]
    if by != "a deck":
        s.play(P.Act(girl, {0: {"hips": {"at": seat}}}, run_time=1 / FPS))
    s.wait(3 / FPS)
    s.play(move(what))
    s.wait(seconds)
    rows = values(s, tmp_path, pld_ir)
    world = lambda k: np.array([[float.fromhex(v) for v in r[k]["world"]] for r in rows]).reshape(-1, 4, 4)  # noqa: E731
    base = world("seat")[:, 3, :3]
    out = {n: world("at " + n) for n in PARTS}
    return {n: m[:, 3, :3] - base for n, m in out.items()} | {"up": out["head"][:, 2, :3], "seat": base}


@pytest.mark.parametrize("by", ["a seat", "a cart that it is of", "a deck"])
def test_what_sets_out_leaves_chest_and_head_behind_and_what_stops_throws_them(file, pld_ir, tmp_path, by):  # noqa: F811
    at = ridden(file, pld_ir, tmp_path, lambda m: m.animate(run_time=1.2, rate_func=smooth).shift((0, -.9, 0)), by=by, seconds=3)
    head = at["head"][:, 1] - at["head"][0, 1]  # forward is -y
    begins, ends = 4, 4 + int(1.2 * FPS)
    assert head[begins:begins + 16].max() > .02 and head[ends - 8:ends + 12].min() < -.02
    assert abs(head[-1]) < .004 and np.abs(np.diff(head)).max() < .08
    if by == "a seat":
        assert np.ptp(at["hips"][:, 1]) < .02
    else:
        assert np.ptp(at["left foot"], axis=0).max() < .015  # it stands where it stood


def test_what_goes_on_evenly_leaves_nothing_behind(file, pld_ir, tmp_path):  # noqa: F811
    at = ridden(file, pld_ir, tmp_path, lambda m: m.animate(run_time=5, rate_func=linear).shift((0, -3, 0)), by="a cart that it is of")
    head = at["head"][:, 1] - at["head"][0, 1]
    assert np.abs(head[int(3.5 * FPS):int(4.9 * FPS)]).max() < .006


def test_a_seat_that_comes_up_presses_it_and_one_that_falls_away_lets_it_rise(file, pld_ir, tmp_path):  # noqa: F811
    up = ridden(file, pld_ir, tmp_path, lambda m: m.animate(run_time=.8).shift((0, 0, .5)), by="a cart that it is of")
    down = ridden(file, pld_ir, tmp_path, lambda m: m.animate(run_time=.8).shift((0, 0, -.5)), by="a cart that it is of")
    first = slice(4, 4 + 12)
    assert np.diff(up["head"][first, 1]).min() < 0 and up["head"][first, 1].min() < up["head"][0, 1] - .008  # it bows
    assert down["head"][first, 1].max() > down["head"][0, 1] + .008


@pytest.mark.parametrize("by", ["a seat", "a cart that it is of"])
def test_a_tilt_goes_into_the_hips_and_the_head_stays_up(file, pld_ir, tmp_path, by):  # noqa: F811
    tilt = .3
    at = ridden(file, pld_ir, tmp_path, lambda m: m.animate(run_time=1.5).rotate(tilt, axis=(1, 0, 0), about_point=(0, 0, .45)), by=by, seconds=3)
    lean = lambda up: math.atan2(-up[1], up[2])  # noqa: E731
    assert abs(lean(at["up"][-1]) - lean(at["up"][0])) < .4 * tilt
    knee = at["left foot"][-1] - at["left foot"][0]
    assert np.linalg.norm(knee) < .3


def test_one_who_sits_on_what_turns_about_goes_round_with_it(file, pld_ir, tmp_path):  # noqa: F811
    at = ridden(file, pld_ir, tmp_path, lambda m: m.animate(run_time=1).rotate(math.pi / 2, axis=(0, 0, 1)), seconds=2)
    before, after = (at["left foot"][i, :2] - at["hips"][i, :2] for i in (0, -1))
    assert np.allclose(after, (-before[1], before[0]), atol=.03)


def test_legs_that_reach_no_ground_hang(file):  # noqa: F811
    girl = P.Figure(file)
    foot, hips = ({h: np.array(girl.act({0: {"hips": {"at": (0, 0, h)}}}, alive=0).where(part, 1.0)) for h in (.42, 1.0)} for part in ("left foot", "hips"))
    rest = girl["left foot"].get_center()
    assert foot[.42][2] == pytest.approx(rest[2], abs=1e-6)
    long, shin, _ = girl.plain._thigh("left")
    assert 1.0 - foot[1.0][2] == pytest.approx(shin, abs=.2 * shin) and .7 * long < hips[1.0][1] - foot[1.0][1] < 1.2 * long


def test_who_sits_beside_the_middle_goes_round_with_that_place(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, loose=False).shift((.3, 0, 0))
    seat = P.Box(1.2, .4, .05, key="seat").move_to((0, 0, .45))
    s.add(seat, girl)
    girl["hips"]
    s.play(P.Act(girl, {0: {"hips": {"at": seat, "by": (.3, 0, 0)}}}, run_time=1 / FPS))
    s.play(seat.animate(run_time=1).rotate(math.pi / 2, axis=(0, 0, 1)))
    s.wait(2 / FPS)
    rows = values(s, tmp_path, pld_ir)
    at = np.array([[float.fromhex(v) for v in r["at hips"]["world"][12:15]] for r in rows])
    x, y = at[2, :2]
    assert .25 < x < .35 and np.allclose(at[-1, :2], (-y, x), atol=.02) and np.ptp(at[2:, 2]) < .01


def test_what_is_turned_by_the_time_carries_too(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=.25, loose=False)
    a = .2 * P.expr.sin(3 * P.expr.time())
    girl.node.rotation = (P.expr.sin(a / 2), 0.0, 0.0, P.expr.cos(a / 2))
    s.add(girl)
    girl["head"], girl["hips"]
    s.wait(1)
    up = np.array([[float.fromhex(v) for v in r["at head"]["world"][8:11]] for r in values(s, tmp_path, pld_ir)])
    lean = np.arctan2(-up[:, 1], up[:, 2])
    assert .02 < np.ptp(lean) < .17


@pytest.mark.parametrize("lies", ["turned", "small"])
def test_its_own_steps_carry_nobody_wherever_it_walks(file, pld_ir, tmp_path, lies):  # noqa: F811
    def walked(deck):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=.25, loose=False)
        for n in ("head", "hips"):
            girl[n]
        if deck:
            floor = P.Box(3, 3, .02, key="deck").move_to((0, 0, -.01))
            floor.add(girl)
            s.add(floor)
            s.play(floor.animate(run_time=1 / FPS).shift((0, 0, 1e-6)))
            if lies == "turned":
                floor.rotate(math.pi / 2, axis=(0, 0, 1), about_point=(0, 0, 0))
            else:
                floor.scale(.5, about_point=(0, 0, 0))
        else:
            s.add(girl)
            s.wait(1 / FPS)
        s.wait(2 / FPS)
        s.play(P.Walk(girl, by=1.5 * (.5 if deck and lies == "small" else 1.0)))
        rows = values(s, tmp_path, pld_ir)
        h, o = (np.array([[float.fromhex(v) for v in r["at " + n]["world"][12:15]] for r in rows]) for n in ("head", "hips"))
        d = (h - o) / (.5 if deck and lies == "small" else 1.0)
        return np.hypot(d[:, 0], d[:, 1])
    a, b = walked(True), walked(False)
    n = min(len(a), len(b))
    assert np.abs(a[:n] - b[:n]).max() < .012
