"""Parts of a body that rest on things: what touches lies on the face, the feet stay, and nothing else is said of the body."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import leaning
from palladion.rig.misses import ReachWarning
from palladion.rig.tests.test_figure import values

from .test_stage import FPS, file  # noqa: F401  (a fixture)


def wall(y=.40):
    return P.Box(3, .1, 3, key="wall").shift((0, y + .05, 1.2))


def beside(x=.40):
    return P.Box(.1, 3, 3, key="wall").shift((x + .05, 0, 1.2))


def touch(f, part):
    """Where what of a part touches is in the scene, at this line of the script: one array for each stretch of it."""
    F, S, (A, b) = f.plain, f._state_now(), f._stands_at()
    return [np.stack([np.asarray(F._goes(S, bone, p))[0] for bone, p in P_]) @ A.T + b for _, P_, _ in leaning.skins_of(F, part)]


def at(f, part):
    return np.asarray(f._part_now(part, False), float)


def lean(file, says, thing, **how):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, **how)
    s.add(girl, thing)
    s.play(P.Act(girl, {1: says(thing)}))
    return s, girl


@pytest.mark.parametrize("part, thing, axis, face", [("back", wall, 1, .40), ("left shoulder", beside, 0, .40), ("hips", wall, 1, .40), ("head", lambda: wall(.25), 1, .25)])
def test_what_rests_lies_on_the_face_and_the_feet_stay(file, part, thing, axis, face):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, what := thing())
    feet = [at(girl, f"{side} foot") for side in ("left", "right")]
    s.play(P.Act(girl, {1: {part: {"against": what, "press": 0}}}))
    for p in touch(girl, part):
        assert abs(p[:, axis].max() - face) < .006
    for side, was in zip(("left", "right"), feet):
        assert np.linalg.norm(at(girl, f"{side} foot") - was) < .01


def test_it_gives_by_how_softly_it_is_pressed(file):  # noqa: F811
    deep = []
    for much in (0, 1):
        s, girl = lean(file, lambda w: {"back": {"against": w, "press": much}}, wall())  # noqa: B023
        deep.append(touch(girl, "back")[0][:, 1].max() - .40)
    leg = P.Figure(file).plain._leg
    assert abs(deep[1] - deep[0] - leaning.GIVES * leg) < .15 * leaning.GIVES * leg


def test_a_shoulder_leans_the_whole_body_and_a_back_that_slides_bends_the_knees(file):  # noqa: F811
    s, girl = lean(file, lambda w: {"left shoulder": {"against": w}}, beside(.45))
    up = at(girl, "head") - at(girl, "hips")
    assert .08 < up[0] / up[2] < .6 and at(girl, "hips")[0] > .04
    s, girl = lean(file, lambda w: {"back": {"against": w}, "hips": {"shift": (0, 0, -.25)}}, wall())
    assert all(abs(p[:, 1].max() - .40) < .02 for p in touch(girl, "back"))


def test_it_goes_along_with_what_moves_and_lets_go_of_what_leaves(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, loose=False)
    s.add(girl, what := wall())
    girl["chest"], girl["left foot"]
    s.play(P.Act(girl, {.5: {"back": {"against": what}}}))
    s.play(what.animate(run_time=1).shift((0, .10, 0)))
    s.play(what.animate(run_time=2).shift((0, 1.0, 0)))
    rows = values(s, tmp_path, pld_ir)
    y = {n: np.array([float.fromhex(r[n]["world"][13]) for r in rows]) for n in ("at chest", "wall", "at left foot")}
    n = int(.5 * FPS)
    leant, along = y["at chest"][n], y["at chest"][n + FPS]
    assert leant > .10 and .05 < along - leant < .13  # with it, by as much but for the lean
    assert abs(y["at chest"][-1] - y["at chest"][0]) < .01  # by itself again
    assert np.abs(np.diff(y["at chest"])).max() < .16 and np.abs(np.diff(y["at chest"][n:n + FPS], 2)).max() < .004 and np.ptp(y["at left foot"]) < .01


def test_it_stands_by_itself_again_when_it_leaves(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, what := wall())
    was = at(girl, "chest")
    s.play(P.Act(girl, {1: {"back": {"against": what}}}))
    assert np.linalg.norm(at(girl, "chest") - was) > .1
    s.play(P.Act(girl, {1: {"back": {"against": None}}}))
    assert np.linalg.norm(at(girl, "chest") - was) < 1e-3


def test_a_shoulder_of_somebody_carries_a_head(file):  # noqa: F811
    s = P.Scene(fps=FPS)
    girl, boy = P.Figure(file, alive=0), P.Figure(file, alive=0).shift((-.42, 0, .0))
    boy.scale(.9, about_point=(-.42, 0, 0))
    s.add(girl, boy)
    before = at(girl, "head")
    s.play(P.Act(girl, {1: {"head": {"against": boy["left shoulder"]}}}))
    assert before[0] - at(girl, "head")[0] > .03
    skin = boy._skin_round(boy["left shoulder"], .5).reshape(-1, 3)
    head = touch(girl, "head")[0]
    near = np.linalg.norm(head[:, None] - skin[None], axis=-1).min()
    assert near < .03


def test_who_sits_leans_with_hips_and_trunk_alone(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, seat := P.Box(.5, .5, .05).move_to((0, 0, .45)), what := wall(.15))
    s.play(P.Act(girl, {0: {"hips": {"at": seat}}}, run_time=1 / FPS))
    hips = at(girl, "hips")
    s.play(P.Act(girl, {1: {"chest": {"against": what}}}))
    assert np.linalg.norm(at(girl, "hips") - hips) < .02 and abs(touch(girl, "chest")[0][:, 1].max() - .15) < .02


def test_an_elbow_comes_down_on_a_table(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, seat := P.Box(.5, .5, .05).move_to((0, .1, .45)), table := P.Box(1.4, .7, .05).move_to((0, -.33, .74)))
    s.play(P.Act(girl, {0: {"hips": {"at": seat}}}, run_time=1 / FPS))
    before = touch(girl, "left elbow")[0][:, 2].min()
    s.play(P.Act(girl, {1: {"left hand": {"at": "chin"}, "left elbow": {"against": table, "press": 0}}}))
    low = touch(girl, "left elbow")[0]
    assert abs(low[:, 2].min() - .765) < .03 and abs(low[:, 2].min() - before) > 1e-3


def test_who_works_at_it_sets_a_foot_back_for_it(file):  # noqa: F811
    feet = []
    for much in (0, 1):
        s, girl = lean(file, lambda w: {"chest": {"against": w, "pushes": much}}, wall(-.35 - .1))  # noqa: B023
        feet.append(max(at(girl, f"{side} foot")[1] for side in ("left", "right")))
    assert abs(touch(girl, "chest")[0][:, 1].min() + .35) < .02
    assert feet[1] - feet[0] > .1  # forward is -y


def test_what_it_cannot_reach_is_said(file):  # noqa: F811
    with pytest.warns(ReachWarning, match="short of"):
        lean(file, lambda w: {"back": {"against": w}}, wall(1.4))
    with warnings.catch_warnings():
        warnings.simplefilter("error", ReachWarning)
        lean(file, lambda w: {"back": {"against": w}}, wall(.35))


@pytest.mark.parametrize("says, about", [
    (lambda w: {"back": {"against": (0, 1, 1)}}, "a thing of the scene"), (lambda w: {"left foot": {"against": w}}, "left foot"), (lambda w: {"back": {"press": .5}}, "against"),
    (lambda w: {"back": {"against": w, "turn": 1}}, "back")])
def test_what_cannot_rest_is_refused_in_words(file, says, about):  # noqa: F811
    with pytest.raises((ValueError, KeyError), match=about):
        lean(file, says, wall())


def test_hips_do_not_come_down_on_a_seat_by_it(file):  # noqa: F811
    with pytest.raises(ValueError, match="'at': it"):
        lean(file, lambda w: {"hips": {"against": w}}, P.Box(.6, .6, .1).move_to((0, 0, .3)))


def test_a_hand_against_a_thing_is_at_it(file):  # noqa: F811
    girl, what = P.Figure(file, alive=0), wall(-.5)
    assert girl.pose({"left hand": {"against": what}}) == girl.pose({"left hand": {"at": what}})
