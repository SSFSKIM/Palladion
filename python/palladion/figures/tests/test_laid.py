"""A hand put on a place of its own body lies on the skin there and goes with it."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import grasp, laid, skin
from palladion.figures.figure import Figure

from .test_stage import file  # noqa: F401  (a fixture)

HAND = {"right hand": {"at": "chin"}}


def hand_in(f, S, bone, side="right"):
    """A hand's place and turn as the bone has it."""
    M, H = (S.matrix(b)[0] for b in (bone, f.card.side(f.card.body["hand"], side)))
    return np.linalg.inv(M) @ H


def test_it_goes_with_the_head_wherever_that_turns(file):  # noqa: F811
    f = Figure(file)
    bone = f.card.places["chin"][0]
    still, turned = (hand_in(f, f.act({0: {**HAND, "head": head}}).state(0.0), bone) for head in ({}, {"turn": .3, "nod": -.25}))
    assert np.allclose(still[:3, 3], turned[:3, 3], atol=.012)


@pytest.mark.parametrize("place", ["chin", "mouth", "right cheek", "forehead"])
def test_skin_meets_skin_and_no_finger_goes_in(file, place):  # noqa: F811
    """No finger goes through a skin from joint to joint, and something of the hand is on it."""
    f = Figure(file)
    if place not in f.card.places or (its := laid.lies(f, "right", place)) is None:
        pytest.skip("no such place, or no skin there")
    F, at, joints = its
    hand, p = f.hand("right"), np.array(f.card.places[place][1:], float)
    long = grasp._long(hand)
    tris = laid.skin_there(f, f.card.places[place][0], p, laid.NEAR * long)
    tris = (tris - p) @ F + at
    ways = {f_: grasp.places(hand, f_, np.asarray(a)[None, :len(hand.bones[f_])])[0] for f_, a in joints.items()}
    field = skin.Field(tris, at, 3 * long)
    assert not {f_ for f_, q in ways.items() if field.through(q[:-1], q[1:]).any()}
    on = np.linalg.norm(tris[None].mean(2) - np.concatenate([hand.inside, *ways.values()])[:, None], axis=2).min()
    assert on < .25 * long  # to the middles of triangles as large as a finger


def test_a_program_is_made_of_one_that_nobody_has_looked_at(file, pld_ir, tmp_path, monkeypatch):  # noqa: F811
    """With nothing kept from before, how a hand lies is found as the program is made."""
    from palladion import results

    monkeypatch.setenv("PALLADION_CACHE_DIR", str(tmp_path))
    monkeypatch.setattr(results, "_stores", {})
    laid.lies.cache_clear()
    s, girl = P.Scene(fps=24), P.Figure(file, alive=0)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"right hand": {"at": "chin"}}}))
    s.to_wire()


@pytest.mark.parametrize("which", ["the near one", "the far one"])
def test_a_hand_lies_on_somebodys_shoulder(file, which):  # noqa: F811
    """On top of a near shoulder, and round a far one from outside: the palm to the skin, the joint in the body behind it, and no finger in it."""
    hand = Figure(file).hand("right")
    long = grasp._long(hand)
    body = skin.of_box((1.1 * long, 1.1 * long, 1.4 * long))  # rounded off, about the joint
    shoulder, out = np.array((1.0 if which == "the near one" else 3.4, .4, 1.2)) * long, np.array((1.0, 0, 0) if which == "the near one" else (-1.0, 0, 0))
    prefers = (.9 * np.array((0, 0, 1.0)) + .4 * out) if which == "the near one" else out + (0, 0, .25)
    elbow = shoulder + long * np.array((.6, 1.4, -1.0))
    F, at, joints = laid.on_somebody(hand, body, np.zeros(3), True, prefers / np.linalg.norm(prefers), shoulder, elbow, 5.0 * long)
    assert np.allclose(F.T @ F, np.eye(3), atol=1e-6) and -F[:, 2] @ prefers > .6 * np.linalg.norm(prefers)  # its palm looks in
    assert .7 * long < at[2] < 1.9 * long  # the joint is behind the skin that the palm is on
    ways = {f_: grasp.places(hand, f_, np.asarray(a)[None, :len(hand.bones[f_])])[0] for f_, a in joints.items()}
    field = skin.Field(body @ F + at, at, 3 * long)
    assert not {f_ for f_, q in ways.items() if field.through(q[:-1], q[1:]).any()}
    assert laid.on_somebody(hand, body, np.array((0, 0, 5.0)) * long, False, prefers, shoulder, elbow, 5.0 * long) is None  # told to be beside them, in the air


def test_a_hand_that_carries_or_lets_go_is_not_laid_on_somebody(file, monkeypatch):  # noqa: F811
    s, girl, boy, cup = P.Scene(), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((-.1, -.5, 0)), P.Cylinder(radius=.03, height=.1).move_to((-.2, -.35, 1.1))
    s.add(girl, boy, cup)
    laid_ = []
    monkeypatch.setattr(type(girl), "_lies_on_somebody", lambda *a: laid_.append(a[1]))
    act = P.Act(girl, {.6: {"right hand": {"at": cup, "holds": cup}}, 1.4: {"right hand": {"at": boy["left shoulder"]}}, 2.0: {"right hand": {"at": boy["left shoulder"], "holds": None}}})
    laid_.clear()  # who has what is known once it is played
    s.play(act)
    assert not laid_
    s.play(P.Act(girl, {1.0: {"left hand": {"at": boy["left shoulder"]}}}))
    assert set(laid_) == {"left hand"}


def test_skin_is_where_the_rig_has_it_whatever_space_its_mesh_is_kept_in(file):  # noqa: F811
    f, g = Figure(file), Figure(file)
    bone, *p = f.card.places["chin"]
    reach = laid.NEAR * grasp._long(f.hand("right"))
    X = np.array([[0.0, -1, 0, .3], [1, 0, 0, -.2], [0, 0, 1, .1], [0, 0, 0, 1]])
    for m in g.file.skins.meshes.values():
        A = X if m.own is None else m.own[0] @ X
        m.points, m.own = m.points @ np.linalg.inv(X)[:3, :3].T + np.linalg.inv(X)[:3, 3], (A, np.linalg.inv(A))
        m.keys = [(*k[:-1], k[-1] @ np.linalg.inv(X)[:3, :3].T) for k in m.keys]
    a, b = (laid.skin_there(h, bone, np.array(p, float), reach) for h in (f, g))
    assert np.allclose(a, b, atol=1e-6)


def _best(face, tris, way=(.7, 0, .714), high=.5):
    """As a hand 18 cm long lies best on a place 1.6 m up, on a skin that looks ahead."""
    spots = np.stack([a.ravel() for a in np.meshgrid(np.linspace(.03, .18, 6), np.linspace(-.04, .04, 5))] + [np.zeros(30)], 1)
    return laid._lies_best(face, np.asarray(tris, float), np.array([0.0, 1, 0]), np.array(way), np.array([.1, 0, 0]), spots, .18, .09, high, np.array([0.0, 0, -.6]), .5, np.array([0.0, -.1, 1.6]))


WALL = [[(-1, 0, -1), (1, 0, -1), (0, 0, 2)]]


def test_a_face_is_left_free():
    """Of all ways round, the hand takes one that is over neither eye, though it comes by itself across one."""
    eyes = [(np.array([x, -.1, 1.52]), laid.OVER_EYE) for x in (.03, -.03)]
    f, at = _best(eyes, WALL)
    beside = lambda e: (np.array([e[0] - 0.0, e[2] - 1.6]) @ np.array([-f[2], f[0]]))  # noqa: E731  from the hand's middle line
    assert min(abs(beside(e) - at[1]) for e, _ in eyes) > .04
    f, at = _best([], WALL, high=-1.0)
    assert np.allclose(f, (.7, 0, .714), atol=.06) and np.allclose(at, (.1, 0, 0), atol=.01)  # with nothing to leave free, as it comes


def test_a_hand_lies_beside_what_stands_out():
    """A nose next to the place, three centimetres out, isn't under the fingers."""
    nose = [[(.05 + x, -.03, z - .05), (.07 + x, -.03, z - .05), (.06 + x, -.03, z + .05)] for x in (0, .02) for z in (.05, .0)]
    held = lambda f, at: max(laid._heights(np.array(WALL + nose, float), np.array([0.0, 1, 0]), f, .0036)(np.array([[x, y]]) - at[:2])[0] < -.02 for x in np.linspace(.03, .18, 16) for y in (-.03, 0, .03))  # noqa: E731
    assert held(np.array([.7, 0, .714]), np.array([.1, 0, 0]))
    assert not held(*_best([], WALL + nose, high=-1.0))


def test_a_hand_comes_on_until_its_first_spot_meets_what_is_seen_from_there():
    flat = np.array([[(-1, -1, .5), (1, -1, .5), (0, 1, .5)], [(-1, -1, .9), (0, 1, .9), (1, -1, .9)]], float)  # a sheet, and what lies behind it the other way round
    assert laid._comes_on(flat, np.array([[0.0, 0, 0], [.1, 0, .2]]), np.array([.05, .05]), .02) == pytest.approx(-.25, abs=.005)


def test_what_a_pose_says_of_the_hand_is_done(file):  # noqa: F811
    f = Figure(file)
    values = lambda **how: {c: np.array([v]) for c, v in f.pose({"right hand": {"at": "chin", **how}}).items()}  # noqa: E731
    lies = lambda **how: sum(float(np.sum(much)) for _, much, _ in f._lies_on(values(**how), "right hand", [(c[1][1], v) for c, v in values(**how).items() if c[0] == "right hand" and isinstance(c[1], tuple) and c[1][0] == "on"], 1.0, 1))  # noqa: E731
    assert lies(**{"with": "palm"}) == lies(palm="back") == 0.0
    assert laid.lies(f, "right", "chin") is None or lies() == pytest.approx(1.0)


def test_a_hand_that_goes_to_another_place_is_held_as_is_usual_there(file):  # noqa: F811
    """A finger that was on the lips doesn't point on at the chin; and one that stays goes on as it was told."""
    f = Figure(file)
    act = f.act({0: {"right hand": {"at": "mouth", "point": 1}}, 1: {"right hand": {"at": "mouth", "tilt": .1}}, 2: {"right hand": {"at": "chin"}}})
    drawn = [{c[1][1]: round(float(v[0]), 6) for c, v in act.inputs(np.array([t])).items() if c[0] == "right hand" and isinstance(c[1], tuple) and c[1][0] == "drawing"} for t in (1.0, 2.0)]
    assert drawn[0]["point"] == 1.0 and drawn[1].get("point", 0.0) < .05 and drawn[1]["relaxed"] > .95


def test_a_hand_that_was_let_go_comes_anew_and_a_finger_that_is_said_is_added(file):  # noqa: F811
    f, R = Figure(file), "right hand"
    hush, side = {R: {"at": "mouth", "point": 1}}, {R: {"at": "right side", "fist": 1}}
    drawn = lambda act, t: {c[1][1]: float(v[0]) for c, v in act.inputs(np.array([t])).items() if c[0] == R and isinstance(c[1], tuple) and c[1][0] == "drawing"}  # noqa: E731
    again = drawn(f.act({0: {R: {"at": "mouth"}}, 1: {R: None}, 2: side, 3: {R: {"at": "mouth"}}}, alive=0), 3.4)
    assert again["relaxed"] > .95 and again.get("fist", 0.0) < .05
    thumb = drawn(f.act({0: hush, 1: {R: {"at": "chin", "thumb": -.2}}}, alive=0), 1.4)
    assert thumb["relaxed"] > .95 and thumb["point"] < .05
