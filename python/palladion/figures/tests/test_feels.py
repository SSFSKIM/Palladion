"""A change of feeling as one word: in what order it goes through a figure, and what a script may say beside it."""
import collections

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures.words import face_of
from palladion.rig import feels
from palladion.rig.expressions import EXPRESSIONS
from palladion.rig.tests.test_figure import values

from .test_figures import figure  # noqa: F401  (a fixture)
from .test_stage import FPS, file, spots  # noqa: F401  (a fixture)

BLINK, BREATH = ("face", ("number", "blink")), ("face", ("number", "breath"))


def controls(act, t):
    """What an act's face comes to, and its body, at these seconds."""
    told = act.inputs(t)
    face = collections.defaultdict(lambda: 0.0 * t, {k: np.broadcast_to(v, t.shape) for k, v in face_of(told, act.figure._controls).items()})
    return face, {c: np.broadcast_to(v, t.shape) for c, v in told.items() if c[0] in ("chest", "head", "left shoulder")} | {"blink": told[BLINK], "breath": told.get(BREATH, 0 * t)}


def test_a_loss_goes_through_the_lids_the_breath_the_brows_and_the_mouth_last(figure):  # noqa: F811
    act = figure.act({0: {"face": "happy"}, 1.0: {"feels": "sad"}}, alive=0, seconds=9)
    t = np.linspace(0, 8, 1601)
    face, body = controls(act, t)
    comes = lambda v, much=.3: t[np.argmax(np.abs(v - v[0]) > much * np.abs(v - v[0]).max())]  # noqa: E731
    smile, frown = (face[n + "Left"] + face[n + "Right"] for n in ("mouthSmile", "mouthFrown"))
    order = [comes(face["eyeWideLeft"]), comes(body["breath"]), comes(face["browInnerLiftLeft"]), comes(body["blink"], .9), comes(frown)]
    assert 1.0 < order[0] and order == sorted(order) and order[-1] < 3.0, order
    assert smile[np.argmax(frown > .1 * frown.max())] < .25 * smile[0]  # one goes out before the other comes
    lag = [t[np.argmax(face["mouthSmile" + s] < .5 * face["mouthSmile" + s][0])] for s in ("Left", "Right")]
    assert .02 < abs(lag[0] - lag[1]) < .5
    pressed = face["mouthPressLeft"]
    assert 3.0 < t[np.argmax(pressed)] < 3.8 and pressed.max() > .25  # and it swallows
    assert body["chest", "nod"][-1] < -.05 > body["head", "nod"][-1]  # which it goes on carrying


def test_a_joy_is_in_the_eyes_before_it_is_in_the_mouth(figure):  # noqa: F811
    act, t = figure.act({.5: {"feels": "happy"}}, alive=0, seconds=6), np.linspace(0, 5, 1001)
    face, _ = controls(act, t)
    half = lambda n: t[np.argmax(face[n] > .5 * face[n].max())]  # noqa: E731
    assert .5 < half("eyeSquintLeft") < half("mouthSmileLeft") < half("mouthUpperUpLeft") < 1.4


@pytest.mark.parametrize("name", [*EXPRESSIONS])
def test_every_feeling_comes_whole_and_nowhere_jumps(figure, name):  # noqa: F811
    """From a face that is as different as can be: it is there by its time, and between two frames nothing moves that is no blink."""
    before = "sad" if name in ("happy", "laughing", "excited", "content") else "happy"
    how = feels.HOW[name]
    act = figure.act({0: {"feels": before}, 1.0: {"feels": name}}, alive=0, seconds=10)
    there = act.inputs(np.array([1.0 + how.takes + .06]))
    for c, v in figure.pose({"face": name}).items():
        assert abs(float(np.ravel(there[c])[0]) - v) < .05 or how.ebbs > .3, c
    face, body = controls(act, np.arange(0, 9, 1 / 24))
    for k, v in (face | {str(c): x for c, x in body.items()}).items():
        assert np.isfinite(v).all()
        if k != "blink" and not k.startswith("eye"):
            assert np.abs(np.diff(v)).max() < .62, k


def test_it_is_as_long_as_it_is_told_to_be(figure):  # noqa: F811
    frown = lambda poses, at: float(controls(figure.act({0: {}, **poses}, alive=0, seconds=12), np.array([at]))[0]["mouthFrownLeft"][0])  # noqa: E731
    assert frown({(1.0, 7.0): {"feels": "sad"}}, 2.5) < .1 < .7 < frown({(1.0, 7.0): {"feels": "sad"}}, 7.05)
    assert frown({1.0: {"feels": "sad"}}, 4.0) > .7 > .4 > frown({1.0: {"feels": {"sad": .4}}}, 3.1) > .2


def test_what_a_pose_says_of_a_feature_is_what_that_does(figure):  # noqa: F811
    said = lambda act, t: {c: round(float(np.ravel(v)[0]), 3) for c, v in act.values(np.array([float(t)])).items()}  # noqa: E731
    smile, frown, sad = ("mouth", ("drawing", "smile")), ("mouth", ("drawing", "frown")), ("left brow", ("drawing", "sad"))
    beside = said(figure.act({0: {}, 1.0: {"feels": "sad", "mouth": "smile"}}, alive=0, seconds=8), 3.1)
    assert beside[smile] == 1 and beside[frown] == 0 and beside[sad] == 1
    later = said(figure.act({0: {}, 1.0: {"feels": "sad"}, 2.0: {"mouth": "smile"}}, alive=0, seconds=8), 3.5)
    assert later[smile] == 1 and later[frown] == 0 and later[sad] == 1 and later[feels.FELT, ("chest", "nod")] < -.05
    over = said(figure.act({0: {}, 1.0: {"feels": "sad"}, 4.0: {"face": "calm"}}, alive=0, seconds=8), 5.0)
    assert over[frown] == 0 and over[feels.FELT, ("chest", "nod")] == 0  # a face put on is no feeling


def test_what_is_kept_to_oneself_is_in_the_brows_and_not_in_the_mouth(figure):  # noqa: F811
    t = np.array([3.4])
    open_, kept = (controls(figure.act({0: {"face": "happy"}, 1.0: {"feels": "sad", **more}}, alive=0, seconds=8), t)[0] for more in ({}, {"hides": .9}))
    assert kept["mouthFrownLeft"] < .4 * open_["mouthFrownLeft"] and kept["mouthPressLeft"] > .3 and abs(kept["browInnerLiftLeft"] - open_["browInnerLiftLeft"]) < .1
    with pytest.raises(ValueError, match="'hides'"):
        figure.pose({"hides": 1})
    with pytest.raises(KeyError, match="no 'glum'"):
        figure.pose({"feels": "glum"})


def test_a_swallow_and_a_lip_that_trembles_are_words_too(figure):  # noqa: F811
    t = np.arange(0, 5, 1 / 60)
    face, _ = controls(figure.act({0: {}, 1.0: {"swallows": 1}, 2.5: {"trembles": .8}, 4.0: {"trembles": 0}}, alive=0, seconds=6), t)
    chin, press = face["mouthShrugLower"], face["mouthPressLeft"]
    assert press[t < 1].max() == 0 < .4 < press.max() and 1.0 < t[np.argmax(press)] < 1.6 and press[t > 1.9].max() < 1e-9
    lip = chin[(t > 2.8) & (t < 3.9)]
    assert np.count_nonzero(np.diff(np.sign(np.diff(lip)))) > 8 and np.ptp(lip) > .15 and chin[t > 4.4].max() < 1e-6


def test_it_breathes_as_a_drawn_figure_is_told_to(figure):  # noqa: F811
    t = np.arange(0, 12, 1 / 30)
    of = lambda **says: controls(figure.act({0: says}, seconds=12), t)[1]["breath"]  # noqa: E731
    turns = lambda v: np.count_nonzero(np.diff(np.sign(np.diff(v))))  # noqa: E731
    usual, quick, slow, held = of(), of(breath="quick"), of(breath="slow"), of(breath="held")
    assert turns(quick) > 1.6 * turns(usual) and turns(slow) < turns(usual) and np.ptp(held[t > 1]) < 1e-9
    sigh = controls(figure.act({0: {}, 3.0: {"breath": "sigh"}}, alive=0, seconds=12), t)[1]["breath"]
    assert 2.6 < t[np.argmax(sigh)] < 3.1 < t[np.argmin(sigh)] < 4.3 and abs(sigh[-1]) < 1e-9
    assert controls(figure.act({0: {"breath": 1}}, alive=0), t[:1])[1]["breath"][0] == 1


def test_who_feels_something_in_a_scene_does_so_as_plainly(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, loose=False)
    s.add(girl)
    girl["head"], girl["chest"]
    poses = {0: {"feels": "content"}, .5: {"feels": "laughing", "breath": "quick"}, 2.5: {"feels": {"sad": .8}, "gaze": (-.5, -1, 1.2)}}
    play = P.Act(girl, poses)
    s.play(play)
    s.wait(4)
    s.play(P.Act(girl, {.8: {"feels": "calm"}}))
    s.wait(3)
    rows, act = values(s, tmp_path, pld_ir), girl.act(poses, alive=0, seconds=7)
    n = round((play.seconds + 4) * FPS)
    S = act.state(np.arange(n) / FPS)
    for name in ("head", "chest"):
        bone, M = girl._goes_with(name)
        off = np.abs(spots(rows, girl, name)[:n] - (S.matrix(bone) @ M)[:, :3, 3])
        assert off.max() < 1e-3, (name, off.max(), int(off.max(1).argmax()))
    rest = girl.act({0: {"feels": "calm", "gaze": {"at": (-.5, -1, 1.2), "head": .45 * 1.5}}}, alive=0).state(np.array([0.0]))
    bone, M = girl._goes_with("chest")
    assert np.abs(spots(rows, girl, "chest")[-1] - (rest.matrix(bone) @ M)[0, :3, 3]).max() < 1e-3  # and nothing of it is left


def test_a_figure_may_be_set_in_a_feeling(file):  # noqa: F811
    girl = P.Figure(file, alive=0)
    girl.set_pose({"feels": "sad"})
    said = {c: v for c, v in girl.get_pose().items()}
    assert said["mouth", ("drawing", "frown")] == 1 and said[feels.FELT, ("chest", "nod")] < -.05 and not any(c[0] == feels.FEELS for c in said)


def test_another_face_in_a_later_act_ends_what_was_felt(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    s.add(girl)
    girl.set_pose({"feels": "sad"})
    felt = {c: v for c, v in girl._starts([]).items() if c[0] == feels.FELT}
    assert felt["felt", ("chest", "nod")] < -.05 and felt["felt", ("trembles",)] > .05
    s.play(P.Act(girl, {1: {"face": "calm"}}, run_time=2))
    now = girl._starts([])
    assert max(abs(v) for c, v in now.items() if c[0] == feels.FELT) < 1e-9 and now["breath", "rate"] == pytest.approx(1)
    girl.set_pose({"feels": "sad"})
    girl.set_pose({"face": "calm"})
    now = girl._starts([])
    assert max(abs(v) for c, v in now.items() if c[0] == feels.FELT) < 1e-9 and now["breath", "rate"] == pytest.approx(1)


def test_a_trembling_that_is_told_goes_on_under_another_face(figure):  # noqa: F811
    told = lambda poses, t: float(figure.act(poses, alive=0, seconds=6).ways["felt", ("trembles",)](np.array([t]))[0])  # noqa: E731
    assert told({0: {"trembles": .6}, 2: {"face": "happy"}}, 4.0) == pytest.approx(.6)
    assert told({0: {"feels": "crying"}, 2: {"face": "happy"}}, 4.0) == pytest.approx(0)


def test_how_it_breathes_by_a_feeling_and_by_a_word_is_one_way(figure):  # noqa: F811
    rate = ("breath", "rate")
    act = figure.act({0: {"breath": "quick"}, 2: {"feels": "sad"}, 6: {"breath": "usual"}}, alive=0, seconds=9)
    v = act.ways[rate](np.array([.5, 4.5, 8.5]))
    assert v[0] > 1.3 and 1.02 < v[1] < v[0] and v[2] == pytest.approx(1)


def test_who_is_dazed_looks_through_what_is_near(figure, monkeypatch):  # noqa: F811
    seen = []
    monkeypatch.setattr(type(figure), "_aim", lambda self, out, s, eye, to, H, n: seen.append(float(np.linalg.norm(to - eye, axis=1)[0])))
    def far(poses):
        seen.clear()
        figure.act({0: {"gaze": (0, -.35, 1.5)}, **poses}, alive=0, seconds=5).state([4.5])
        return seen[-1]
    assert far({}) < 1 and far({1: {"feels": "dazed"}}) > 5


def test_what_is_said_of_its_breath_goes_over_a_feeling_and_stays(figure, file):  # noqa: F811
    at = lambda poses, t: float(figure.act(poses, alive=0, seconds=8).ways["breath", "rate"](np.array([t]))[0])  # noqa: E731
    quick = at({0: {"breath": "quick"}, 1: {"feels": "sad", "breath": "quick"}}, 4.0)
    assert at({1: {"feels": "sad"}, 1.1: {"breath": "quick"}}, 4.0) == pytest.approx(quick)
    assert at({1: {"feels": "sad"}, 1.1: {"face": "calm"}}, 4.0) == pytest.approx(1)
    for later in ({"face": "calm"}, None):
        s, girl = P.Scene(fps=FPS), P.Figure(file)
        s.add(girl)
        girl.set_pose({"feels": "sad", "breath": "quick"})
        if later is None:
            girl.set_pose({"feels": "sad"})
            girl.set_pose({"breath": "quick"})
        girl.set_pose({"face": "calm"}) if later is None else s.play(P.Act(girl, {1: later}, run_time=2))
        assert girl._starts([])["breath", "rate"] == pytest.approx(quick)


def test_a_sigh_that_is_said_as_an_act_begins_has_its_time_to_breathe_in(figure):  # noqa: F811
    t = np.arange(0, 4, 1 / 24)
    for at in (0, .1, 2):
        full = figure.act({at: {"breath": "sigh"}, 5: {"head": {"nod": .1}}}, alive=0, seconds=6).ways["felt", ("face", "breath")](t)
        assert full.max() > 1.2 and np.abs(np.diff(full)).max() < .2, at


def test_a_later_act_ends_what_the_one_before_it_left_on_its_way(file):  # noqa: F811
    """The swallow of a loss doesn't come under a joy, nor over a word for the mouth."""
    swallow = "felt", ("face", "mouthPressLeft")
    for then, over in (({"feels": "happy"}, True), ({"face": "happy"}, True), ({"mouth": "oh"}, True), ({"head": {"nod": .1}}, False)):
        s, girl = P.Scene(fps=FPS), P.Figure(file)
        s.add(girl)
        s.play(P.Act(girl, {.5: {"feels": "sad"}}))
        s.play(act := P.Act(girl, {.3: then}))
        assert (swallow in act._ways) == over, then
        s.to_wire()
