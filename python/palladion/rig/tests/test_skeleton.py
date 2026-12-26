"""Joints, reaches, poses and acts."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.core import Scene, Tracker
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.pose import Controls, act, mix
from palladion.rig.skeleton import Reach, Skeleton
from palladion.rig.tests.test_drawings import evaluated, number

DEG = math.pi / 180
JOINTS = {"hips": (1, 1.9), "chest": (1, 2.8), "neck": (1, 3.25), "head": (1, 3.8), "shoulder": (1.4, 3.0), "elbow": (1.8, 2.4),
          "hand": (1.95, 1.7), "hip": (1.2, 1.8), "knee": (1.24, 1.0), "foot": (1.22, .12)}
CHAINS = {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}


def girl() -> Skeleton:
    return Skeleton(JOINTS, CHAINS, sides=("arm", "leg"))


def at(p) -> np.ndarray:
    return np.array([p.x, p.y], dtype=float)


def test_a_figure_has_two_arms_and_one_back() -> None:
    s = girl()
    assert s.root == "hips" and s.rest["right hand"] == (2 - 1.95, 1.7) and s.rest["left hand"] == (1.95, 1.7)
    assert s.chains["right arm"] == ("chest", "right shoulder", "right elbow", "right hand")
    assert s.own["right arm"] == ("right shoulder", "right elbow", "right hand") and s.own["body"][0] == "hips"
    placed = s.solve(m=np)
    assert all(np.allclose(at(p), s.rest[j]) and p.turn == 0 for j, p in placed.items())
    # Typed on the other side, they are the same figure.
    other = Skeleton({n: (2 - x, y) if n in ("shoulder", "elbow", "hand") else (x, y) for n, (x, y) in JOINTS.items()}, CHAINS,
                     sides=("arm", "leg"))
    assert all(np.allclose(other.rest[n], s.rest[n]) for n in s.rest)


def test_a_joint_turns_what_hangs_from_it_and_a_gesture_is_the_same_on_both_sides() -> None:
    s = girl()
    p = s.solve({"left elbow": 90 * DEG, "right elbow": 90 * DEG}, m=np)
    assert np.allclose(at(p["left elbow"]), s.rest["left elbow"])
    bone = np.subtract(s.rest["left hand"], s.rest["left elbow"])
    assert np.allclose(at(p["left hand"]) - s.rest["left elbow"], (-bone[1], bone[0]))
    assert np.allclose(at(p["right hand"]) * (-1, 1) + (2, 0), at(p["left hand"]))
    p = s.solve({"chest": 30 * DEG}, m=np)
    assert p["right hand"].turn == p["head"].turn == 30 * DEG and p["left foot"].turn == 0
    # The back leans by itself: the legs that hang from the same hips stay.
    p = s.solve(swing={"chest": .2, "neck": .1}, m=np)
    assert np.allclose(at(p["left foot"]), s.rest["left foot"]) and math.isclose(p["head"].turn, .3)
    assert np.allclose(at(s.solve(stretch={"left hand": 1.5}, at=(1, 2), m=np)["left hand"]),
                       np.add(s.rest["left elbow"], 1.5 * bone) + (1, 2))


def test_a_hand_reaches_and_goes_back_with_its_bones_whole() -> None:
    s, rng = girl(), np.random.default_rng(0)
    length = {j: math.dist(s.rest[j], s.rest[s.parent[j]]) for j in s.rest if s.parent[j]}
    shoulder = np.array(s.rest["left shoulder"])
    full = length["left elbow"] + length["left hand"]
    for _ in range(200):
        far, way = rng.uniform(.1, .93) * full, rng.uniform(-math.pi, math.pi)
        to = shoulder + far * np.array([math.cos(way), math.sin(way)])
        turns = {"left shoulder": rng.uniform(-1, 1), "left elbow": rng.uniform(0, 2)}
        for bend in (1, -1):
            p = s.solve(turns, reaches=[Reach("left hand", to, bend=bend)], m=np)
            assert np.allclose(at(p["left hand"]), to, atol=1e-9)
            v, e = to - shoulder, at(p["left elbow"]) - shoulder
            assert (v[0] * e[1] - v[1] * e[0]) * bend >= -1e-9
            # What hangs from the shoulder and from the elbow lies along its bone.
            for j, n in (("left shoulder", "left elbow"), ("left elbow", "left hand")):
                c, si = math.cos(p[j].turn), math.sin(p[j].turn)
                assert np.allclose(np.array([[c, -si], [si, c]]) @ s.bone(n), at(p[n]) - at(p[j]), atol=1e-9)
        for w in (.2, .5, .8):  # on the way the bones keep their lengths
            p = s.solve(turns, reaches=[Reach("left hand", to, weight=w)], m=np)
            for n in ("left elbow", "left hand"):
                assert math.isclose(math.dist(at(p[n]), at(p[s.parent[n]])), length[n], rel_tol=1e-9)
        assert np.allclose(at(s.solve(turns, reaches=[Reach("left hand", to, weight=0)], m=np)["left hand"]),
                           at(s.solve(turns, m=np)["left hand"]))
    # Out of reach it goes nearly straight, and without a snap as the point goes by.
    ends = np.array([at(s.solve(reaches=[Reach("left hand", shoulder + (r * full, 0))], m=np)["left hand"]) for r in np.linspace(.8, 1.3, 400)])
    speed = np.diff(np.linalg.norm(ends - shoulder, axis=1)) / (full * .5 / 399)
    assert speed.min() > -1e-9 and speed.max() < 1 + 1e-6 and np.abs(np.diff(speed)).max() < .03
    assert np.linalg.norm(ends[-1] - shoulder) < full
    long = s.solve(reaches=[Reach("left hand", shoulder + (1.3 * full, 0), stretch=1)], m=np)
    assert np.allclose(at(long["left hand"]), shoulder + (1.3 * full, 0))


def test_a_foot_stays_flat_and_a_bend_changes_sides_without_a_jump() -> None:
    s = girl()
    to = np.array(s.rest["left foot"]) + (.1, .3)
    p = s.solve({"left hip": .4}, reaches=[Reach("left foot", to, turn=0.0)], m=np)
    assert abs(math.remainder(p["left foot"].turn, 2 * math.pi)) < 1e-12 and np.allclose(at(p["left foot"]), to)
    knees = np.array([at(s.solve(reaches=[Reach("left foot", to, bend=b)], m=np)["left knee"]) for b in np.linspace(-1, 1, 101)])
    assert np.linalg.norm(np.diff(knees, axis=0), axis=1).max() < .02
    # Two legs from one place, with nothing between: the hips don't turn for a foot.
    two = Skeleton({"hips": (0, 2), "knee": (.2, 1), "foot": (.2, 0), "chest": (0, 3)}, {"leg": "hips knee foot", "back": "hips chest"}, sides="leg")
    p = two.solve(reaches=[Reach("left foot", (.5, .3)), Reach("right foot", (-.3, .3))], m=np)
    assert p["hips"].turn == 0 and np.allclose(at(p["chest"]), (0, 3))
    assert np.allclose(at(p["left foot"]), (.5, .3)) and np.allclose(at(p["right foot"]), (-.3, .3))


def test_a_reach_goes_past_half_a_turn_without_a_jump() -> None:
    s = girl()
    top, long = np.array(s.rest["left shoulder"]), .9 * sum(math.hypot(*s.bone(j)) for j in ("left elbow", "left hand"))
    for w in (.5, 1.0):
        for chest in (0.0, 7.0):  # up past the head and to the other side; and on a figure that has turned over
            held = s.solve({"chest": chest}, m=np)["left shoulder"]
            at_ = [s.solve({"chest": chest}, reaches=[Reach("left hand", (held.x + long * math.cos(a + chest), held.y + long * math.sin(a + chest)), weight=w)], m=np)
                   for a in np.linspace(-math.pi / 2, .7 * math.pi, 300)]
            for j in ("left shoulder", "left elbow"):
                assert np.abs(np.diff([p[j].turn for p in at_])).max() < .05, (w, chest, j)
    assert np.allclose(top, s.rest["left shoulder"])


def test_arms_drawn_straight_bend_alike_on_both_sides() -> None:
    s = Skeleton({"hips": (0, 0), "chest": (0, 1), "shoulder": (.2, 1), "elbow": (.6, 1), "hand": (1, 1), "knee": (.1, -.5), "foot": (.1, -1)},
                 {"back": "hips chest", "arm": "chest shoulder elbow hand", "leg": "hips knee foot"}, sides=("arm", "leg"))
    p = s.solve(reaches=[Reach("left hand", (.7, .95)), Reach("right hand", (-.7, .95)), Reach("left foot", (.1, -.8)), Reach("right foot", (-.1, -.8))], m=np)
    for j in ("elbow", "knee"):
        assert np.allclose(at(p[f"left {j}"]) * (-1, 1), at(p[f"right {j}"]))
    assert p["left elbow"].y < .9 and p["left knee"].x > .2


def test_what_a_skeleton_refuses() -> None:
    for joints, chains, sides, words in (
            ({"a": (0, 0), "b": (0, 1)}, {"x": "a c"}, (), "names a joint 'c', which has no place"),
            ({"a": (0, 0), "b": (0, 1), "c": (1, 1)}, {"x": "a b"}, (), "the joint 'c' is in no chain"),
            ({"a": (0, 0), "b": (0, 1), "c": (1, 1)}, {"x": "a b", "y": "c b"}, (), "'b' hangs from 'a' and, in the chain 'y', from 'c'"),
            ({"a": (0, 0), "b": (0, 1)}, {"b": "a b"}, (), "'b' is a joint and a chain"),
            ({"a": (0, 0), "b": (0, 1), "c": (1, 1), "d": (2, 1)}, {"x": "a b", "y": "c d", "z": "d c"}, (), "round in a circle: 'c', 'd'"),
            ({"a": (0, 0), "b": (0, 1)}, {"x": "a b"}, ("y",), "there is no chain 'y'"),
            ({"a": (0, 0), "b": (0, 1), "c": (1, 1)}, {"x": "a b", "y": "b c"}, ("x",), "holds 'b', which there are two of")):
        with pytest.raises(ValueError, match=words):
            Skeleton(joints, chains, sides)
    s = girl()
    with pytest.raises(KeyError, match="did you mean .*'left elbow'"):
        s.solve({"elbow": 1}, m=np)
    with pytest.raises(ValueError, match="it takes two bones to bend"):
        s.solve(reaches=[Reach("chest", (0, 0))], m=np)
    with pytest.raises(ValueError, match="'c' and 'b' stand on one place"):
        Skeleton({"a": (0, 0), "b": (0, 1), "c": (0, 1)}, {"x": "a b c"}).solve(reaches=[Reach("c", (0, 0))], m=np)


def test_poses_are_values() -> None:
    of = Controls(girl(), {"right hand drawing": ("open", "point", "fist")})
    up = of.pose({"right shoulder": 115 * DEG, "right elbow": 50 * DEG, "body": -6 * DEG})
    assert up["chest", "swing"] == up["head", "swing"] == pytest.approx(-2 * DEG) and ("hips", "turn") not in up
    out = up | {"right elbow": 15 * DEG, "right hand drawing": "fist"}
    assert out["right elbow", "turn"] == 15 * DEG and up["right elbow", "turn"] == 50 * DEG
    assert out["right hand drawing", ("drawing", "open")] == 0 and out["right hand drawing", ("drawing", "fist")] == 1
    half = mix(up, out, .5)
    assert half["right elbow", "turn"] == pytest.approx(32.5 * DEG) and half["right hand drawing", ("drawing", "fist")] == .5
    m = up.mirrored()
    assert m["left shoulder", "turn"] == 115 * DEG and m["chest", "swing"] == pytest.approx(2 * DEG) and m.mirrored() == up
    assert set(out.only("right arm")) == {("right shoulder", "turn"), ("right elbow", "turn")}
    assert of.pose({"body": {"stretch": .7}})["neck", "stretch"] == .7 and of.rest["left knee", "stretch"] == 1
    assert "right elbow 50 deg" in repr(up)
    for says, error, words in (({"right elbo": 1}, KeyError, "did you mean 'right elbow'"), ({"right hand drawing": "thumb"}, KeyError, "no drawing 'thumb'"),
                               ({"neck": {"length": 2}}, ValueError, "its turn"), ({"neck": "left"}, TypeError, "plain numbers"),
                               ({"right hand drawing": .5}, TypeError, "made of drawings")):
        with pytest.raises(error, match=words):
            of.pose(says)
    with pytest.raises(ValueError, match="two rigs"):
        up | Controls(girl()).pose({"neck": 1})


def test_an_act_goes_through_its_poses_and_a_wave_runs_out_along_the_arm() -> None:
    of = Controls(girl())
    up = of.pose({"right shoulder": 2.0, "right elbow": .8, "right hand": .2})
    ways = act({.5: up, .8: up | {"right shoulder": 2.4, "right elbow": .2}, 1.4: of.rest.only("right arm")}, of.rest, overlap=.05)
    shoulder, elbow = ways["right shoulder", "turn"], ways["right elbow", "turn"]
    assert shoulder(.5) == 2.0 and elbow(.55) == .8 and ways["right hand", "turn"](.6) == .2 and elbow(9) == 0
    t = np.linspace(0, 1.6, 3000)
    assert shoulder(t).max() <= 2.4 and shoulder(t).min() >= 0
    v = np.gradient(shoulder(t), t)
    assert v[np.searchsorted(t, .5)] > .5 and np.abs(np.diff(v)).max() < .1  # it doesn't stop at a pose it passes
    for way in ways.values():  # the tweens an act becomes are the way itself
        got, value = np.zeros_like(t) + way.values[0], way.values[0]
        for a, b, to, (p, q, r) in way.parts():
            u = np.clip((t - a) / (b - a), 0, 1)
            got = np.where(t >= a, value + (to - value) * (((r * u + q) * u + p) * u), got)
            value = to
        assert np.allclose(got, way(t), atol=1e-12)
    # What stands at 0 is how it begins, out to the last joint.
    assert act({0: up, 1: of.rest.only("right arm")}, of.rest, overlap=.2)["right hand", "turn"](0) == .2
    with pytest.raises(ValueError, match="before it begins"):
        act({-1: up}, of.rest)


def test_the_engine_places_the_joints_as_python_does(pld_ir, tmp_path) -> None:  # noqa: F811
    s, sk = Scene(fps=12), girl()
    s.timeline = s.beat(1)
    turn, to, weight = Tracker(key="turn"), Tracker(key="to"), Tracker(key="weight")
    turn.tween("value", to=(1.2, .5), during=s.timeline)
    to.value = (2.2, 2.2)
    to.tween("value", to=(3.6, 3.6), during=s.timeline)
    weight.tween("value", to=(1, 0), during=s.timeline)
    s.add(turn, to, weight)

    def keep(kind, joint, v):
        t = Tracker(key=f"{joint} {kind}")
        t.value = (*v, 0.0)[:2]
        s.add(t)
        return tuple(t.read("value", i) for i in range(len(v)))

    r = lambda t, i=0: t.read("value", i)  # noqa: E731
    sk.solve({"left shoulder": r(turn), "neck": r(turn, 1)}, swing={"chest": r(turn) * .1}, keep=keep,
             reaches=[Reach("left hand", (r(to), r(to, 1)), weight=r(weight), turn=0.0)])
    for f in evaluated(s, tmp_path, pld_ir, "0:12"):
        a, b, x, y, w = number(f["turn"], "value"), number(f["turn"], "value", 1), number(f["to"], "value"), number(f["to"], "value", 1), number(f["weight"], "value")
        want = sk.solve({"left shoulder": a, "neck": b}, swing={"chest": a * .1}, reaches=[Reach("left hand", (x, y), weight=w, turn=0.0)], m=np)
        for j, p in want.items():
            assert abs(number(f[f"{j} place"], "value") - p.x) < 1e-9 and abs(number(f[f"{j} place"], "value", 1) - p.y) < 1e-9, j
            assert abs(math.remainder(number(f[f"{j} turn"], "value") - p.turn, 2 * math.pi)) < 1e-9, j


def test_a_figure_from_the_side_and_one_drawn_in_three_quarters() -> None:
    s = Skeleton(JOINTS, CHAINS, sides=("arm", "leg"), profile="right")
    assert s.rest["left hand"] == s.rest["right hand"] == JOINTS["hand"]
    p = s.solve({"left shoulder": .4, "right shoulder": .4}, m=np)
    assert np.allclose(at(p["left hand"]), at(p["right hand"]))
    bow = Controls(s).pose({"body": .3, "left elbow": .5}).mirrored()  # its back goes on bowing the way it looks
    assert bow["chest", "swing"] == pytest.approx(.1) and bow["right elbow", "turn"] == .5
    s = Skeleton({**JOINTS, "right shoulder": (.7, 2.9), "right hand": (.6, 1.7)}, CHAINS, sides=("arm", "leg"))
    assert s.rest["right shoulder"] == (.7, 2.9) and s.rest["left shoulder"] == (1.4, 3.0) and s.rest["right elbow"] == (2 - 1.8, 2.4)
    with pytest.raises(ValueError, match="right head"):
        Skeleton({**JOINTS, "right head": (0, 1)}, CHAINS, sides=("arm",))


def test_a_joint_shifts_on_what_carries_it() -> None:
    s = girl()
    p = s.solve({"chest": math.pi / 2}, shift={"left shoulder": (.1, .2), "right shoulder": (.1, .2)}, m=np)
    was = s.solve({"chest": math.pi / 2}, m=np)
    assert np.allclose(at(p["left hand"]) - at(was["left hand"]), (-.2, .1)) and np.allclose(at(p["right hand"]) - at(was["right hand"]), (-.2, -.1))


def test_a_stretch_of_a_chain_is_a_name_for_its_joints() -> None:
    """A forearm beside its arm, whichever is named first; the arm is all of its joints, and a chain's first joint is what it hangs from."""
    joints = {"root": (0, 5), "a": (0, 4), "b": (0, 3), "c": (0, 2), "d": (0, 1)}
    arm, fore = {"arm": "a b c d"}, {"fore": "b c d"}
    for chains in (arm | fore | {"body": "root a"}, {"body": "root a"} | fore | arm):
        s = Skeleton(joints, chains)
        assert s.find("arm") == s.along("arm") == ("b", "c", "d") and s.find("fore") == ("c", "d") and s.along("fore") == ("b", "c", "d")
        assert s.find("body")[-1:] == ("a",) and s.along("body") == ("root", "a")
        of = Controls(s)
        says, up = of.pose({"arm": .3, "fore": 1.0}), of.pose({"arm": 1.0})
        assert {j: round(v, 9) for (j, what), v in says.items()} == {"b": .1, "c": .5, "d": .5}
        for overlap, late in ((.1, (.1, .2)), ({"arm": .1}, (.1, .2)), ({"fore": .2}, (.2, .4)), ({"arm": .1, "fore": .2}, (.2, .4))):
            ways = act({.5: up}, of.rest, overlap=overlap)
            assert [ways[j, "swing"].times[-1] for j in "bcd"] == pytest.approx([.5, *(.5 + v for v in late)])
    s = Skeleton(joints, {"all": "root a b c d", "one": "a b", "other": "a b"})
    assert s.find("one") == s.find("other") == ("b",) and s.along("other") == ("a", "b")
