"""A figure in a scene: what the engine works out for it against its plain form, and what a script may do with it."""
import shutil
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import stage, vrm
from palladion.figures.bones import Row
from palladion.figures.words import HANDS
from palladion.rig.misses import ReachWarning
from palladion.rig.reads import current_value, now
from palladion.rig.tests.test_figure import girl as drawn_girl
from palladion.rig.tests.test_figure import values

from .test_figures import small

FPS = 20
POSES = {0: {"jawOpen": .1, "gaze": (.2, -2, 1.7)}, (.4, 1): {"head": {"turn": .4}, "right hand": {"at": (-.2, -.3, 1.3)}, "brows": {"up": .5}}, 1.6: {"gaze": {"at": (-1.5, -1, 1.2), "head": .5}, "right hand": {"at": "right side"}}}


@pytest.fixture(scope="module")
def file(tmp_path_factory):
    d = tmp_path_factory.mktemp("figures")
    vrm.Source(small(d / "small.vrm")).write(d / "small")
    return str(d / "small")


def test_a_figures_height_is_along_z(file):
    girl = P.Figure(file, alive=0)
    _, depth, height = np.ptp(girl.plain.points, axis=0)
    assert height != depth
    assert (girl.height, girl.depth) == pytest.approx((height, depth))


def spots(rows, girl, name) -> np.ndarray:
    """Where a part of it is at every frame, in the figure's own coordinates."""
    girl[name]
    return np.array([[float.fromhex(v) for v in r["at " + name]["properties"]["translation"]] for r in rows])


def test_an_act_in_a_scene_is_the_plain_one(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    parts = [girl[n] for n in ("head", "right hand", "mouth" if "mouth" in girl.plain.card.places else "neck")]
    play = P.Act(girl, POSES, blinks=(.5,))
    s.play(play)
    s.wait(.3)
    rows = values(s, tmp_path, pld_ir)
    act = girl.act(POSES, alive=0, blinks=(.5,))
    S = act.state(np.arange(len(rows)) / round(play.seconds * FPS) * play.seconds)  # a play lasts whole frames, and it comes to rest after it
    for name in girl._parts:
        bone, M = girl._goes_with(name)
        off = np.abs(spots(rows, girl, name) - (S.matrix(bone) @ M)[:, :3, 3]).max(1)
        assert off.max() < 2e-6, (name, [(k, round(float(v), 6)) for k, v in enumerate(off) if v > 2e-6])
    assert len(parts) == 3 and np.ptp(spots(rows, girl, "right hand"), axis=0).max() > .2


def test_what_startles_it_in_a_scene_does_so_as_plainly(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, loose=False)
    s.add(girl)
    girl["head"], girl["hips"], girl["right hand"]
    poses = {.3: {"startled": .9}, .75: {"gaze": (-1.5, -1, 1.2)}}
    play = P.Act(girl, poses)
    s.play(play)
    s.wait(play._whole - play.seconds + 2)  # it comes to rest after its last pose, and its head goes on coming round for a while
    rows, act = values(s, tmp_path, pld_ir), girl.act(poses, alive=0)
    S = act.state(np.arange(len(rows)) / FPS)
    for name in ("head", "hips", "right hand"):
        bone, M = girl._goes_with(name)
        assert np.abs(spots(rows, girl, name) - (S.matrix(bone) @ M)[:, :3, 3]).max() < 7e-4  # its table is read between its rows
    assert play._whole > 1.6  # until it has passed; and meanwhile the head goes on coming round to what it looks at


def test_a_lantern_with_a_lamp_in_it_is_a_thing_like_any_other(file, pld_ir, tmp_path):  # noqa: F811
    """A light in a group makes that no larger, wherever it is read: at the script's line and in the film."""
    from palladion.core import Light

    def rows(*lights):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        lantern = P.Group(P.Box(.08, .08, .12), *map(P.Mobject, lights)).move_to((-.3, -.3, 1.1))
        assert np.allclose(lantern.get_center(), (-.3, -.3, 1.1)) and np.allclose(lantern.get_top(), (-.3, -.26, 1.1))
        s.add(girl, lantern)
        girl["right hand"]
        s.play(P.Act(girl, {.5: {"right hand": {"at": lantern, "holds": lantern}}, 1.0: {"right hand": {"at": (-.2, -.35, 1.3)}}}))
        return spots(values(s, tmp_path, pld_ir), girl, "right hand")

    lamp = Light(kind="rectangle", size=(.05, .05)).aim((0, 1, 0), illuminance=8)
    assert np.allclose(rows(lamp, Light(kind="fill")), rows(), atol=1e-6)


def test_it_goes_on_from_where_it_is_wherever_it_stands(file, pld_ir, tmp_path):  # noqa: F811
    """Two acts and a line, of a figure that is moved, turned and made larger, whose hand stays on a thing that moves."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.shift((1, .2, .5)).rotate(.5, axis=(0, 0, 1)).scale(1.2, about_point=(0, 0, 0))
    turn = 1.2 * np.array([[np.cos(.5), -np.sin(.5), 0], [np.sin(.5), np.cos(.5), 0], [0, 0, 1]])
    away = girl.get_center() - turn @ P.Figure(file).get_center()
    scene = lambda p: turn @ np.array(p, float) + away  # noqa: E731
    dot = P.Sphere(radius=.02).move_to(scene((-.2, -.3, 1.3)))
    s.add(girl, dot)
    hand = girl["right hand"]
    later = P.Act(girl, {.5: {"jawOpen": .5}})  # made before the hand is anywhere
    s.play(P.Act(girl, {.5: {"right hand": {"at": dot, "with": "wrist"}, "gaze": dot}}))
    s.play(later, dot.animate.shift((-.05, .05, -.1)))
    assert girl.get_pose()["face", ("number", "jawOpen")] == pytest.approx(.5)
    assert np.isfinite(girl["head"].get_center()).all()
    s.play(girl.animate.set_pose({"jawOpen": 0, "head": {"nod": .2}}), run_time=.5)
    girl.set_pose({"gaze": None})
    assert not any(v for (n, w), v in girl.get_pose().items() if n == "gaze" and w[0] == "eyes")
    s.wait(.2)
    at = [scene(p) for p in spots(values(s, tmp_path, pld_ir), girl, "right hand")]
    assert np.allclose(at[12], scene((-.2, -.3, 1.3)) + P.smooth(.1) * np.array((-.05, .05, -.1)), atol=1e-4)  # the thing has set out by then
    assert np.allclose(at[-1], scene((-.2, -.3, 1.3)) + (-.05, .05, -.1), atol=1e-4)
    assert hand is girl["right hand"]


def test_it_stands_beside_a_drawn_one(file, pld_ir, tmp_path):  # noqa: F811
    """Both are bent by a rig: what a drawn one's gradients need is not asked of a solid one."""
    s, solid, flat = P.Scene(fps=FPS), P.Figure(file, alive=0), drawn_girl()
    flat.add(P.Square(.3, fill_opacity=1).set_fill(P.LinearGradient(P.RED, P.BLUE)).move_to(flat["left elbow"]), on="left arm")
    s.add(solid, flat)
    solid["head"]
    flat.set_pose({"left elbow": 1.2})
    s.play(P.Act(solid, {.5: {"head": {"turn": .4}}}), flat.animate.set_pose({"left elbow": .3}))
    turned = spots(values(s, tmp_path, pld_ir), solid, "head")
    assert len(turned) > 1 and np.isfinite(turned).all()


def test_a_copy_is_another_figure(file, pld_ir, tmp_path):  # noqa: F811
    s, a = P.Scene(fps=FPS), P.Figure(file, alive=0)
    a.set_pose({"chest": {"turn": .5}})
    a["head"]
    b = a.copy()
    s.add(a, b)
    s.play(P.Act(b, {.5: {"chest": {"turn": -.5}, "head": {"nod": .4}}}))
    assert b["head"].node is not a["head"].node
    assert a.get_pose()["chest", "turn"] == pytest.approx(.5) and b.get_pose()["chest", "turn"] == pytest.approx(-.5)
    s.to_wire()
    assert a.rig.program != b.rig.program and len(a.rig.values) < len(b.rig.values)


def test_a_thing_in_its_hand_goes_with_it(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    cup = P.Sphere(radius=.03)
    girl["right hand"].add(cup)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"right hand": {"at": (.1, -.3, 1.4)}}}))
    s.to_wire()
    assert cup.node.parent is girl["right hand"].node
    with pytest.raises(KeyError, match="'right hoof' is no part of"):
        girl["right hoof"]


def test_a_foothold_is_a_part_and_bears_a_hand(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    at = tuple(girl.plain.card.places["left foothold"][1:])
    assert np.allclose(girl["left foothold"].get_center(), at, atol=1e-6)
    s.play(P.Act(girl, {.5: {"chest": {"turn": .4}, "right hand": {"at": "left foothold"}}}))
    s.to_wire()
    assert np.allclose(girl["left foothold"].get_center(), at, atol=1e-6)


def test_a_figure_looks_into_the_camera_wherever_that_goes(file, pld_ir, tmp_path):  # noqa: F811
    """As it looks at the place where the camera is in the end, and not to where it stood; and after a play in which that moved."""
    heads = []
    for said in ("camera", "place", "first"):
        s = P.Scene(fps=FPS, camera=P.Camera(look_at=(0, 0, 1.4), distance=4, azimuth=-np.pi / 2, elevation=0))
        girl, goes, first = P.Figure(file, alive=0), lambda: s.camera.animate(run_time=1.4).orbit(.7, .2), s.camera._stands_now()  # noqa: B023
        s.add(girl)
        girl["head"]
        if said != "camera":
            s.play(goes())
            assert np.allclose(s.camera._stands_now(), 4 * np.array((np.cos(.2) * np.sin(.7), -np.cos(.2) * np.cos(.7), np.sin(.2))) + (0, 0, 1.4), atol=1e-4)
        at = {"camera": s.camera, "place": s.camera, "first": tuple(first.tolist())}[said]
        look = {"at": at, "head": 1, "body": "still"}
        s.play(P.Act(girl, {.3: {"gaze": look}, 1.5: {"gaze": look, "brows": "up"}}), *([goes()] if said == "camera" else []))
        s.wait(1)
        (tmp_path / said).mkdir()
        heads.append(np.array([float.fromhex(v) for v in values(s, tmp_path / said, pld_ir)[-1]["at head"]["world"]]))
    assert np.allclose(heads[0], heads[1], atol=.03) and np.abs(heads[0] - heads[2]).max() > .3
    assert stage.Goal(s.camera) == stage.Goal(s.camera)


def test_a_way_is_said_by_words_that_are_known():
    from palladion.figures.words import _way

    assert np.allclose(_way("", {"right": 1, "up": 1}, "big"), np.array((-1, 0, 1)) / 2 ** .5) and np.allclose(_way("", "in", "left"), (-1, 0, 0))
    with pytest.raises(ValueError, match="a way is one of forward, back, up, down, left, right, .*not 'in'"):  # of what is on neither side
        _way("trunk: bends", {"in": 1}, "trunk")


def test_hands_take_carry_put_down_and_hand_over(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file), P.Figure(file)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -.88, 0))
    cup = P.Box(.04, .04, .08, key="cup").move_to((-.2, -.35, 1.15))
    s.add(girl, boy, cup)
    home, there, raised = np.array([-.2, -.35, 1.15]), np.array([-.05, -.3, 1.15]), np.array([-.2, -.45, 1.35])
    s.play(P.Act(girl, {.6: {"right hand": {"at": cup, "with": "wrist", "by": (-.03, 0, .01), "holds": cup}, "gaze": cup}, 1.3: {"right hand": {"at": tuple(raised)}},
                        2.1: {"right hand": {"at": tuple(there), "holds": None}}, 2.9: {"right hand": {"at": "right side"}}}))
    assert np.allclose(cup.get_center(), there, atol=1e-4)  # as it was taken, whatever way the arm came
    s.play(cup.animate.shift((0, 0, .1)), run_time=.5)
    s.play(P.Act(girl, {.6: {"left hand": {"at": cup, "with": "wrist", "holds": cup}}, 1.2: {"left hand": {"at": (.02, -.37, 1.35)}}}))
    s.play(P.Act(boy, {.6: {"right hand": {"at": cup, "with": "wrist", "holds": cup}}, 1.4: {"right hand": {"at": (-.2, -.67, 1.2)}}}), P.Act(girl, {1.2: {"left hand": {"at": "left side"}}}))
    s.wait(.2)
    assert np.allclose(cup.get_center(), (-.2, -.67, 1.2), atol=2e-3)
    assert [h for _, h in cup.__dict__["_lent"].hands] == ["right hand", "left hand", "right hand"]
    at = np.array([[float.fromhex(v) for v in r["cup"]["world"][12:15]] for r in values(s, tmp_path, pld_ir)])
    gone = np.linalg.norm(np.diff(at, axis=0), axis=1)
    assert gone.max() < .16, np.flatnonzero(gone > .16)  # it never jumps, taken, let go or handed over
    assert np.allclose(at[:12], home) and np.allclose(at[round(1.45 * FPS)], raised, atol=2e-3)
    assert np.allclose(at[round(2.4 * FPS)], there, atol=2e-3)
    assert np.allclose(at[-1], (-.2, -.67, 1.2), atol=8e-3)  # in a hand in the air, which is never quite still


def test_a_solid_figure_and_a_drawn_one_hand_a_thing_to_each_other(file, pld_ir, tmp_path):  # noqa: F811
    """The solid one stands before the picture that the other is drawn in; the thing goes from hand to hand and back, and is put down."""
    s, solid, drawn = P.Scene(fps=FPS), P.Figure(file, alive=0), drawn_girl()
    solid.rotate(-np.pi / 2, axis=(1, 0, 0), about_point=(0, 0, 0)).shift((-.9, 0, 0))
    drawn.scale(.35, about_point=P.ORIGIN).shift((.08, .25, 0))
    cup = P.Box(.05, .08, .05, key="cup").move_to((-1.1, 1.15, .35))
    s.add(drawn, solid, cup)
    mid, near, end = (-.62, 1.15, .4), (-.2, 1.1), (-.6, 1.1, .4)
    R = "right hand"
    s.play(P.Act(solid, {.6: {R: {"at": cup, "with": "wrist", "holds": cup}}, 1.2: {R: {"at": mid}}, 2.3: {R: {"at": "right side"}}}),
           P.Act(drawn, {1.8: {R: {"at": cup, "holds": cup}}, 2.6: {R: {"at": near}}}))
    assert np.allclose(cup.get_center()[:2], near, atol=2e-3)
    s.play(P.Act(drawn, {.6: {R: {"at": mid[:2]}}, 1.6: {R: {"at": None}}}), P.Act(solid, {1.1: {"left hand": {"at": cup, "with": "wrist", "holds": cup}}, 2: {"left hand": {"at": end, "holds": None}}}))
    s.wait(.2)
    assert [(f() is solid, h) for f, h in cup.__dict__["_lent"].hands] == [(True, R), (False, R), (True, "left hand")]
    at = np.array([[float.fromhex(v) for v in r["cup"]["world"][12:15]] for r in values(s, tmp_path, pld_ir)])
    assert np.linalg.norm(np.diff(at, axis=0), axis=1).max() < .14 and np.allclose(at[-1], end, atol=3e-3)


def test_a_second_hand_goes_with_what_the_first_holds_and_both_tilt_it(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    page = P.Box(.2, .12, .004, key="page").move_to((0, -.3, 1.2))
    s.add(girl, page)
    girl["left hand"]
    s.play(P.Act(girl, {.5: {"right hand": {"at": page, "with": "wrist", "by": (-.1, 0, 0), "holds": page}}, 1: {"left hand": {"at": page, "with": "wrist", "by": (.1, 0, 0)}},
                        1.8: {"right hand": {"at": (.05, -.34, 1.35), "nod": .6}}}))
    s.wait(.2)
    rows = values(s, tmp_path, pld_ir)
    at = np.array([[float.fromhex(v) for v in r["page"]["world"]] for r in rows]).reshape(-1, 4, 4)
    left = spots(rows, girl, "left hand")
    assert np.allclose(at[-1, 3, :3], (.05, -.34, 1.35), atol=2e-3)
    assert np.arctan2(at[-1, 1, 2], at[-1, 1, 1]) == pytest.approx(-.6, abs=.01)  # its further edge up, toward her
    off = np.abs(left[24:] - at[24:, 3, :3] - (.1, 0, 0)).max(1)
    assert off.max() < 14e-3, off.round(4)


def test_a_hand_lies_on_the_side_of_a_thing_that_its_palm_looks_at(file):
    girl = P.Figure(file, alive=0)
    box = P.Box(.1, .1, .3).move_to((-.2, -.3, 1.1))
    by = lambda **how: girl.act({0: {"right hand": {"at": box, "palm": "down", "fingers": "forward", "flat": 1, **how}}}, alive=0).state([.1]).matrix("rightHand")[0, :3, 3]  # noqa: E731
    assert np.allclose(by() - by(by=(0, 0, 0)), (0, 0, .15), atol=1e-6)


def test_a_hand_closes_as_far_as_what_it_takes_is_thick(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    thin, thick = P.Cylinder(radius=.008, height=.3).move_to((-.2, -.35, 1.2)), P.Cylinder(radius=.03, height=.3).move_to((-.5, -.2, 1.2))
    s.add(girl, thin, thick)
    fingers = lambda: _closed(girl)  # noqa: E731
    how = {"palm": "in", "fingers": "forward"}
    s.play(P.Act(girl, {.8: {"right hand": {"at": thin, "holds": thin, **how}}}))
    round_thin = fingers()
    s.play(P.Act(girl, {.5: {"right hand": {"at": "right side", "holds": None}}}))
    assert not np.any(np.abs(fingers()) > 1e-9) and now([current_value(girl._value(("right hand", ("drawing", "relaxed"))))], "it")[0] == 1.0
    s.play(P.Act(girl, {.8: {"right hand": {"at": thick, "holds": thick, **how}}}))
    round_thick = fingers()
    assert all(0 < b < a <= 1 for a, b in zip(round_thin, round_thick)), (round_thin, round_thick)
    s.play(P.Act(girl, {.5: {"right hand": {"holds": thick, "at": thick, "open": 1}}}))  # as a pose says itself
    assert not np.any(np.abs(fingers()) > 1e-9)


def _closed(girl, hand="right hand"):
    """How far its fingers are bent round a thing, all joints of each together, 1 as in a fist."""
    F = ("index", "middle", "ring", "pinky")
    return now([[current_value(girl._value((hand, ("joint", f, k)))) for k in range(3)] for f in F], "a joint").sum(1) / [sum(HANDS["fist"][f]) for f in F]


@pytest.mark.parametrize("who", ["its other hand", "another in the same play", "another, first in it", "another in a later play"])
def test_a_hand_opens_when_another_has_taken_the_thing(file, who):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1)).shift((0, -.7, 0))
    cup = P.Cylinder(radius=.03, height=.12).move_to((0, -.35, 1.2))
    s.add(girl, boy, cup)
    s.play(P.Act(girl, {.8: {"right hand": {"at": cup, "holds": cup}}}))
    assert min(_closed(girl)) > .1
    s.play(P.Act(girl, {.5: {"right hand": {"at": (0, -.35, 1.25), "holds": cup}}}))
    assert min(_closed(girl)) > .1
    takes = {.8: {"left hand": {"at": cup, "holds": cup}}}
    if who == "its other hand":
        s.play(P.Act(girl, {**takes, 1.6: {"jawOpen": .2}}))
    elif who == "another in a later play":
        s.play(P.Act(boy, takes))
        s.play(P.Act(girl, {.6: {"jawOpen": .2}}))
    else:
        acts = [P.Act(boy, {**takes, 1.6: {}}), P.Act(girl, {.3: {"jawOpen": .2}, 1.6: {"jawOpen": .1}})]
        s.play(*(acts if who.endswith("in it") else acts[::-1]))
    assert not np.any(np.abs(_closed(girl)) > 1e-9) and min(_closed(girl if who == "its other hand" else boy, "left hand")) > .1


def test_fingers_on_a_thing_lie_still_and_let_go_in_a_later_act(file, pld_ir, tmp_path):  # noqa: F811
    """Alive as it is: only fingers that hold nothing are restless."""
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    cup = P.Cylinder(radius=.03, height=.12).move_to((-.2, -.35, 1.2))
    s.add(girl, cup)
    girl["rightMiddleDistal"], girl["rightHand"]
    s.play(P.Act(girl, {.8: {"right hand": {"at": cup, "holds": cup}}, 3.0: {"brows": {"up": .1}}}))
    assert girl._starts([])["right hand", ("fitted",)] == 1
    s.play(P.Act(girl, {.8: {"right hand": {"at": "right side", "holds": None}}}))
    assert girl._starts([])["right hand", ("fitted",)] == 0 and np.allclose(_closed(girl), 0)
    rows = values(s, tmp_path, pld_ir)
    far = np.linalg.norm(spots(rows, girl, "rightMiddleDistal") - spots(rows, girl, "rightHand"), axis=1)
    assert np.ptp(far[int(1.3 * FPS):int(2.9 * FPS)]) < 1e-6


def test_eyes_that_are_told_to_go_alone_leave_the_head_as_far_round_as_it_was(file):
    girl = P.Figure(file, alive=0)
    s = P.Scene(fps=FPS)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"gaze": {"at": (2, -1, 1.5), "head": .5}}, 2.5: {"brows": {"up": .1}}}))
    before = girl._part_now("head"), girl._bone_now("head")
    girl.set_pose({"gaze": {"at": (1.5, -2, 1.4), "head": "still"}})
    assert np.allclose(girl._bone_now("head"), before[1], atol=1e-6)


def test_a_look_from_an_acts_first_moment_on_is_all_there_is(file):
    """What it looked at before is over, or the head is drawn to both: seen as one who walked past what it had looked at in an act before threw its head round."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"gaze": (1, -2, 1)}, 1.5: {"gaze": (2, -2, 1)}}))
    for look in ({"at": (2, -2, 1), "head": .7}, {"at": (-3, -2, .5), "body": "still"}, (0, -2, 1)):
        s.play(P.Act(girl, {0: {"gaze": look}, 1: {"brows": {"up": .1}}}))
        there = {which: [v for k, v in girl._starts([])._says.items() if k[0] == "gaze" and isinstance(k[1], tuple) and k[1][0] == which and abs(v) > 1e-9] for which in ("eyes", "head", "body")}
        assert all(v == pytest.approx([1.0]) for v in there.values()), (look, there)


@pytest.mark.parametrize("beside", ["walk", "walks", "shift", "none"])
def test_an_act_beside_a_walk_that_sets_out_later_is_known_after_the_play(file, beside):
    """What moves the whole figure has nothing of its pose: the next act goes on from where this one left it."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    moves = {"walk": lambda: [P.Walk(girl, by=.6).at(.35)], "walks": lambda: [P.Walk(girl, by=.6), P.Walk(girl, by=.6).at(.5)], "shift": lambda: [girl.animate.shift((1, 0, 0)).at(.35)], "none": list}[beside]()
    s.play(*moves, P.Act(girl, {.5: {"head": {"turn": .4}, "gaze": (1, -2, 1)}}))
    assert girl.get_pose()["head", "turn"] == pytest.approx(.4)
    s.play(P.Act(girl, {.5: {"head": {"nod": .2}}}))
    assert girl.get_pose()["head", "turn"] == pytest.approx(.4) and girl.get_pose()["head", "nod"] == pytest.approx(.2)


def test_a_sheet_of_a_figure_in_a_scene_looks_at_things_where_they_are(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0).shift((1, 0, 0))
    ball = P.Sphere(radius=.05).move_to((3, -2, 1.4))
    s.add(girl, ball)
    at_it, there, ahead = (girl.sheet({"a": {"gaze": g}}, size=64) for g in (ball, (3, -2, 1.4), None))
    assert np.array_equal(at_it, there) and not np.array_equal(at_it, ahead)


def test_a_sheet_has_things_and_points_where_a_figure_stands_has_them(file, monkeypatch):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0).scale(2).shift((1, 0, 0))
    A, b = girl._stands_at()
    here = np.linalg.solve(A, np.array([3, -2, 1.4]) - b)
    ball = P.Box(.1, .2, .3).move_to((3, -2, 1.4))
    s.add(girl, ball)
    got = []
    monkeypatch.setattr(type(girl.plain), "sheet", lambda self, says=None, **how: got.append(says["a"]))
    for g in (ball, (3, -2, 1.4)):
        girl.sheet({"a": {"gaze": g, "right hand": {"at": g}}})
    for pose in got:
        goals = [pose["gaze", "at"][0], *(w[1] for n, w in pose if isinstance(w, tuple) and w[0] == "on")]
        assert len(goals) == 2 and all(np.allclose(g.at, here) for g in goals)
    assert [v for (n, w), v in got[0].items() if isinstance(w, tuple) and w[0] == "half"] == pytest.approx([.025, .05, .075], abs=1e-6)


def test_a_first_look_with_a_still_body_leaves_the_trunk_ahead(file, pld_ir, tmp_path):  # noqa: F811
    """In the scene as in the plain act, and whatever it looks at later."""
    act, chests = {0: {"gaze": {"at": (3, .8, 1.5), "body": "still"}}, 1.5: {"brows": {"up": .1}}}, []
    for k, later in enumerate(({}, {2.5: {"gaze": (0, -3, 1.5)}})):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, loose=False)
        s.add(girl)
        girl["chest"]
        s.play(P.Act(girl, act | later))
        (tmp_path / str(k)).mkdir()
        chests.append([float.fromhex(v) for v in values(s, tmp_path / str(k), pld_ir)[FPS]["at chest"]["properties"]["rotation"]])
    bone, M = girl._goes_with("chest")
    want = girl.act(act, alive=0).state([1.0]).matrix(bone)[0] @ M[0]
    x, y, z, w = chests[0]
    assert np.allclose(chests[0], chests[1], atol=1e-6) and np.allclose(want[:2, 0], (1 - 2 * (y * y + z * z), 2 * (x * y + z * w)), atol=1e-6)
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    before = girl._bone_now("chest")
    girl.set_pose(act[0])
    assert np.allclose(girl._bone_now("chest")[0, :3, :3], before[0, :3, :3], atol=1e-6)


def test_a_walk_beside_an_act_begins_from_its_feet_as_they_are_then(file):
    """Whichever of the two is named first: not from where the act will have turned them by its end."""
    behind, still = {"gaze": {"at": (.3, 3, 1.4), "head": 1.0}}, {"brows": {"up": .1}}
    for poses, there in (({.5: still, 3.0: behind}, False), ({.5: behind, 3.0: still}, True), ({.5: behind}, True)):
        lies = []
        for act_first in (True, False):
            s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
            s.add(girl)
            s.wait(1)
            act, walk = P.Act(girl, poses), P.Walk(girl, by=1.0).at(2.5)
            s.play(*((act, walk) if act_first else (walk, act)))
            lies.append(walk._lies)
            assert girl._feet_now()  # and after the play they are as the act leaves them
        assert lies[0] == lies[1] and bool(lies[0]) == there


def test_a_pose_is_unknown_whatever_else_is_of_the_figure(file):
    acts = lambda f: [P.Act(f, {.5: {"head": {"turn": .4}}}), P.Act(f, {.5: {"head": {"turn": -.4}}}).at(.2)]  # noqa: E731
    walks = lambda f: [P.Walk(f, by=.6), P.Walk(f, by=.6).at(.2)]  # noqa: E731
    for leaves, known in ((lambda f: walks(f) + acts(f), False), (lambda f: acts(f) + walks(f), False), (walks, True)):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        s.add(girl)
        s.play(*leaves(girl))
        if known:
            girl.get_pose()
        else:
            with pytest.raises(Exception, match="isn't known at this line"):
                girl.get_pose()


def test_an_act_says_in_which_pose_a_word_is_wrong(file):
    with pytest.raises(ValueError) as e:
        P.Act(P.Figure(file), {0: {}, 2.5: {"hips": {"up": 1}}})
    assert "at 2.5" in e.value.__notes__[0]


def test_two_acts_of_one_part_at_once_leave_it_unknown_and_say_so(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"head": {"turn": .4}}}), P.Act(girl, {.5: {"head": {"turn": -.4}}}).at(.2))
    with pytest.raises(Exception, match="nothing says that one is over before the other starts"):
        s.play(P.Act(girl, {.5: {"head": {"nod": .2}}}))


def test_a_body_stays_as_an_act_before_left_it_where_a_look_is_to_leave_it(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    girl["chest"]
    far, near = {"at": (3, .8, 1.5), "head": .9}, {"at": (0, -3, 1.5), "body": "still"}
    s.play(P.Act(girl, {.4: {"gaze": far}, 2.0: {"brows": {"up": .1}}}))
    came = girl._bone_now("chest")
    s.play(P.Act(girl, {.5: {"gaze": near}, 2.0: {"brows": {"up": .2}}}))
    here = girl._bone_now("chest")
    assert np.allclose(came, here, atol=.08)
    s.play(P.Act(girl, {.5: {"gaze": (0, -3, 1.4)}, 2.5: {"brows": {"up": .1}}}))
    assert np.linalg.norm(here[:3, 0] - girl._bone_now("chest")[:3, 0]) > .3
    rows = spots(values(s, tmp_path, pld_ir), girl, "chest")
    assert np.linalg.norm(np.diff(rows, axis=0), axis=1).max() < .06  # nothing jumps from act to act


def test_a_hand_said_again_to_hold_stays_closed_and_lets_go_when_that_is_said(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    cup = P.Cylinder(radius=.03, height=.12).move_to((-.2, -.35, 1.2))
    s.add(girl, cup)
    girl["rightMiddleDistal"], girl["rightHand"]
    s.play(P.Act(girl, {.8: {"right hand": {"at": cup, "holds": cup}}, 1.6: {"right hand": {"at": (-.2, -.3, 1.3), "holds": cup}}, 2.4: {"right hand": None}, 3.2: {"right hand": {"holds": None}}}))
    s.wait(.5)
    assert np.allclose(_closed(girl), 0)
    rows = values(s, tmp_path, pld_ir)
    far = np.linalg.norm(spots(rows, girl, "rightMiddleDistal") - spots(rows, girl, "rightHand"), axis=1)
    held = far[int(1.3 * FPS):int(2.5 * FPS)]
    assert np.ptp(held) < 1e-6 and far[-1] == pytest.approx(far[0], abs=1e-6) and abs(far[0] - held[0]) > .001


def test_a_hand_closes_on_what_comes_to_it(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    ball = P.Sphere(radius=.03).move_to((-3, -3, 1.2))
    s.add(girl, ball)
    s.play(P.Act(girl, {.9: {"right hand": {"at": (-.2, -.35, 1.2), "palm": "up", "holds": ball}}}), ball.animate.move_to((-.2, -.35, 1.2)))
    assert min(_closed(girl)) > .1


def test_a_look_behind_goes_on_by_its_way_in_the_next_play(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, ball = P.Scene(fps=60), P.Figure(file, alive=0), P.Sphere(radius=.03).move_to((-1, 2.5, 1.5))
    s.add(girl, ball)
    for at in ({"at": (.1, 3, 1.5), "head": .9}, {"at": (0, -3, 1.5), "head": .9}, {"at": ball, "head": .9}, (0, -3, 1.5)):
        s.play(act := P.Act(girl, {.5: {"gaze": at}}))
        s.wait(act._whole - act.seconds)  # until it has come round
    ball.move_to((1, 2.5, 1.5))
    s.play(P.Act(girl, {.5: {"gaze": {"at": ball, "head": .9}}}))
    s.wait(1)
    side = now([current_value(v) for (n, w), v in girl._said.items() if n == "gaze" and w[0] == "round"], "a side")
    assert sorted(side) == [1, 1]
    girl.set_pose({"gaze": {"at": (-.1, 3, 1.5), "head": 1}})
    s.wait(.2)
    girl["head"], girl["chest"]
    rows = values(s, tmp_path, pld_ir)
    q = np.array([[float.fromhex(v) for v in r["at chest"]["properties"]["rotation"]] for r in rows])[:-15]
    yaw = np.unwrap(2 * np.arctan2(q[:, 2], q[:, 3]))
    assert np.abs(np.diff(yaw)).max() < .12 and yaw.max() > .5 and yaw.min() < -.5


def test_who_looks_behind_again_before_it_has_come_round_keeps_to_that_side(file, pld_ir, tmp_path):  # noqa: F811
    """An act is over with its last pose, and the head comes round after that: the next act has it look back at what it is still half turned to, which has gone over to its other side by then."""
    s, girl, ball = P.Scene(fps=60), P.Figure(file, alive=0), P.Sphere(radius=.03).move_to((-.15, 3, 1.5))
    s.add(girl, ball)
    s.play(P.Act(girl, {.5: {"gaze": {"at": ball, "head": .9}}}))
    s.wait(2)
    s.play(P.Act(girl, {.5: {"gaze": (0, -3, 1.5)}}))
    ball.move_to((.15, 3, 1.5))
    s.play(P.Act(girl, {.5: {"gaze": {"at": ball, "head": .9}}}))
    s.wait(2)
    girl["chest"], girl["head"]
    q = np.array([[float.fromhex(v) for v in r["at chest"]["properties"]["rotation"]] for r in values(s, tmp_path, pld_ir)])
    yaw = np.unwrap(2 * np.arctan2(q[:, 2], q[:, 3]))
    assert np.abs(yaw).max() > 1 and yaw.min() * yaw.max() > -.05, "to one side and back to it"
    assert np.abs(np.diff(yaw)).max() < .25, "and nowhere at once"  # as fast as it turns; round by the other side it would be .6


def test_who_looks_at_one_that_squats_and_looks_back_looks_down_with_it(file):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1)).shift((0, -2, 0))
    s.add(girl, boy)
    s.play(P.Act(girl, {.5: {"gaze": boy["head"]}}), P.Act(boy, {.5: {"gaze": girl["head"]}}))
    s.play(P.Act(girl, {1.2: {"right hand": {"at": (-.15, -.4, .1)}}}), run_time=1.5)
    goal = next(g for g in stage._goals(boy._said) if isinstance(g.at, stage.Follows))
    assert np.linalg.norm(np.asarray(boy._goal_now(goal, {})) - girl["head"].get_center()) < .12
    s.play(P.Act(girl, {1: {"right hand": {"at": boy["left hand"]}}}))  # her hand goes by where he is turned, and he looks at where she is without
    assert np.isfinite(np.asarray(boy._goal_now(goal, {}))).all()


def test_what_is_held_is_a_thing_of_the_scene(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    a, b = P.Sphere(radius=.03).move_to((-.2, -.3, 1)), P.Sphere(radius=.03)
    whole = P.Group(a, b).shift((0, 0, .1))
    s.add(girl, whole)
    s.play(P.Act(girl, {.5: {"right hand": {"at": a, "holds": a}}, 1: {"right hand": {"at": "chin" if "chin" in girl.plain.own_places else (0, -.3, 1.3)}}}))
    s.to_wire()
    with pytest.raises(ValueError, match="a thing of the scene, or None"):
        girl.pose({"right hand": {"holds": "cup"}})


def test_a_program_is_made_once_for_what_is_said(file, monkeypatch, tmp_path):
    monkeypatch.setenv("PALLADION_CACHE_DIR", str(tmp_path))
    from palladion import results

    monkeypatch.setattr(results, "_stores", {})
    made = []
    real = stage.record.Recording
    monkeypatch.setattr(stage.record, "Recording", lambda *a, **k: made.append(1) or real(*a, **k))

    def film(much, at):
        s, girl = P.Scene(fps=FPS), P.Figure(file)
        s.add(girl)
        s.play(P.Act(girl, {.5: {"jawOpen": much, "gaze": at}}))
        s.to_wire()
        return girl.rig.program

    assert film(.5, (0, -1, 1.5)) == film(.3, (.4, -2, 1)) and len(made) == 1  # an edit of how much or where is no other program
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    s.add(girl.set_pose({"head": {"turn": .1}}))
    s.to_wire()
    assert len(made) == 2


def test_what_hangs_comes_after_and_stands_still_again(file, pld_ir, tmp_path):  # noqa: F811
    """A head that hangs from its neck: as the figure goes aside it stays behind, swings past as that stops, and comes to rest where it hung."""
    d = tmp_path / "small"
    shutil.copytree(file, d)
    card = next(d.glob("*.card.toml"))
    head = P.Figure(file).plain.card.body["head"][-1][0]
    card.write_text(card.read_text() + f'\n[hangs]\nbell = {{ bones = ["{head}"], gives = [0.2], falls = 0.0, swings = [2.0, 0.3] }}\n')

    def film(**how):
        s, girl = P.Scene(fps=FPS), P.Figure(str(d), alive=0, **how)
        s.add(girl)
        s.wait(.2)
        s.play(girl.animate.shift((.03, 0, 0)), run_time=.5)
        s.wait(3)
        rows = values(s, tmp_path, pld_ir)
        turn = [[float.fromhex(v) for v in r["at swung"]["properties"]["rotation"]] for r in rows]
        return 2 * np.array(turn)[:, 2]  # its bone lies along y: above 0 it is thrown to its right, away from where it goes

    def leans(**how):
        real = P.Figure.__init__

        def begins(self, *a, **k):
            real(self, *a, **k)
            self._part(head).node.key = "at swung"

        with pytest.MonkeyPatch.context() as m:
            m.setattr(P.Figure, "__init__", begins)
            return film(**how)

    a = leans()
    assert np.abs(a[:5]).max() < 1e-6 and a.max() > .3 and a.min() < -.1 and a.argmax() < a.argmin() and np.abs(a[-1]) < 2e-3
    assert np.abs(leans(loose={"bell": None})).max() < 1e-6
    assert np.abs(leans(loose={"bell": P.Spring(8, .6)})).max() < .5 * np.abs(a).max()
    with pytest.raises(KeyError, match="bell"):
        P.Figure(str(d), loose={"tail": P.Spring()})


def world(rows, name) -> np.ndarray:
    return np.array([[float.fromhex(v) for v in r[name]["world"]] for r in rows]).reshape(-1, 4, 4)


def test_an_arm_that_hangs_comes_after_a_body_that_turns(file, pld_ir, tmp_path):  # noqa: F811
    """It sets out later than the shoulders, goes past where it hangs and comes to rest there; one whose hand is on something stays with that, and `loose=False` holds them still."""
    got = {}
    for loose in (None, False):
        s, girl = P.Scene(fps=60), P.Figure(file, alive=0, loose=loose)
        s.add(girl)
        girl["left hand"], girl["right hand"]
        s.play(P.Act(girl, {(.2, .7): {"chest": {"turn": .9}}, .15: {"right hand": {"at": (-.2, -.4, 1.1)}}}))
        s.wait(2.5)
        (to := tmp_path / str(loose)).mkdir()
        r = values(s, to, pld_ir)
        got[loose] = {h: np.array([[float.fromhex(v) for v in x[f"at {h} hand"]["world"][12:15]] for x in r]) for h in ("left", "right")}
    off = got[None]["left"] - got[False]["left"]
    way = got[False]["left"][-1] - got[False]["left"][0]
    along = off @ way / np.linalg.norm(way)
    assert along.min() < -.03 and along[np.argmin(along):].max() > .008 and np.abs(off[-1]).max() < 5e-3
    assert np.allclose(got[None]["right"][60:], got[False]["right"][60:], atol=1e-4)


def test_what_is_taken_on_its_way_or_by_one_who_turns_never_jumps(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -1.15, 0))
    ball, cup = P.Sphere(radius=.03, key="ball").move_to((-.2, -.8, 1.3)), P.Box(.04, .04, .08, key="cup").move_to((.2, -.3, 1.15))
    s.add(girl, boy, ball, cup)
    s.play(P.Act(girl, {.8: {"right hand": {"at": ball, "with": "wrist", "holds": ball}}, 1.6: {"right hand": {"at": (-.2, -.4, 1.35)}}}), ball.animate(run_time=.8).shift((0, .45, -.15)))
    s.play(P.Act(girl, {.6: {"left hand": {"at": cup, "with": "wrist", "holds": cup}}}), girl.animate(run_time=1).rotate(.5, axis=(0, 0, 1), about_point=(0, 0, 0)))
    s.play(P.Act(girl, {.8: {"right hand": {"at": (-.2, -.58, 1.2)}}}))  # as far as the arm goes, and the body after it
    s.play(P.Act(boy, {.6: {"right hand": {"at": ball, "with": "wrist", "holds": ball}}}))
    s.play(P.Act(boy, {.5: {"right hand": {"at": (-.2, -.75, 1.3)}}}))
    rows = values(s, tmp_path, pld_ir)
    ball, cup = world(rows, "ball"), world(rows, "cup")
    bends = np.linalg.norm(np.diff(ball[:, 3, :3], 2, axis=0), axis=1)
    assert bends.max() < .035, (np.flatnonzero(bends > .02), bends[bends > .02], ball[70:85, 3, :3].round(3).tolist())
    assert np.linalg.norm(np.diff(cup[:, 3, :3], axis=0), axis=1).max() < .03 and np.abs(np.diff(cup[:, :3, :3], axis=0)).max() < .06
    assert np.allclose(ball[round(1.8 * FPS), 3, :3], (-.2, -.4, 1.35), atol=.01) and np.linalg.norm(cup[-1, 3, :3] - (.2, -.3, 1.15)) < .02


def test_what_is_held_far_out_is_where_the_script_reads_it(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    cup = P.Box(.04, .04, .08, key="cup").move_to((-.2, -.35, 1.15))
    s.add(girl, cup)
    s.play(P.Act(girl, {.6: {"right hand": {"at": cup, "with": "wrist", "holds": cup}, "gaze": cup}, 1.4: {"right hand": {"at": (-.2, -.6, 1.2)}}}))  # chest and shoulder go after it
    read = cup.get_center()
    s.wait(.1)
    assert np.allclose(read, world(values(s, tmp_path, pld_ir), "cup")[-1, 3, :3], atol=2e-3)


def test_a_line_after_two_look_at_each_other(file):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((.4, -1, 0))
    s.add(girl, boy)
    s.play(P.Act(girl, {.5: {"gaze": boy["head"]}}), P.Act(boy, {.5: {"gaze": girl["head"]}}))
    assert np.isfinite(girl["head"].get_center()).all()
    s.play(P.Act(girl, {.5: {"gaze": (0, -1, 1)}}))
    s.to_wire()


def test_a_figure_without_eyes_or_stretched_says_what_it_cannot(file, tmp_path):
    d = tmp_path / "small"
    shutil.copytree(file, d)
    card = next(d.glob("*.card.toml"))
    text = card.read_text()
    a, b = text.index("[eyes]"), text.index("[", text.index("[eyes]") + 6)
    while text[b - 1] != "\n":
        b = text.index("[", b + 1)
    card.write_text(text[:a] + text[b:])
    s, girl = P.Scene(fps=FPS), P.Figure(str(d))
    s.add(girl)
    s.play(P.Act(girl, {.5: {"head": {"turn": .3}}}))
    s.to_wire()
    with pytest.raises(ValueError, match="no eyes"):
        P.Act(girl, {.5: {"gaze": (0, -1, 1)}})
    s, girl, cup = P.Scene(fps=FPS), P.Figure(file), P.Sphere(radius=.03).move_to((-.2, -.35, 1.15))
    girl.stretch(1.2, 2)
    s.add(girl, cup)
    with pytest.raises(NotImplementedError, match="stretched"):
        s.play(P.Act(girl, {.5: {"right hand": {"at": cup, "holds": cup}}}))
    with pytest.raises(TypeError, match="loose"):
        P.Figure(file, loose=True)


def test_a_creatures_limbs_are_the_plain_ones_in_a_scene(file, pld_ir, tmp_path):  # noqa: F811
    d = tmp_path / "small"
    shutil.copytree(file, d)
    card = next(d.glob("*.card.toml"))
    text = card.read_text()
    a, b = text.index("[body]"), text.index("[eyes]")
    card.write_text(text[:a].replace("[body]", "") + """[body]
hips = "hips"
chest = "chest"
head = [["neck", 0.3], ["head", 0.7]]
[limbs]
"* hoof" = { bones = ["*UpperLeg", "*LowerLeg", "*Foot"], stands = true, bends = "forward" }
"* feeler" = { bones = ["*Shoulder", "*UpperArm", "*LowerArm", "*Hand"], bends = "back" }

""" + text[b:text.index("[stands]")] + text[text.index("[face]"):])
    s, it = P.Scene(fps=FPS), P.Figure(str(d), alive=0)
    ball = P.Sphere(radius=.05).move_to((.35, -.4, 1.4))
    it["left feeler"], it["right hoof"]  # asked for, so that their places are in the picture's numbers
    s.add(it, ball)
    s.play(P.Act(it, {.5: {"left feeler": {"at": ball}, "hips": {"shift": (0, 0, -.15)}, "right hoof": {"at": (-.2, -.2, .1), "nod": .3}}}))
    s.play(ball.animate.shift((0, .1, .1)), run_time=.5)
    s.play(P.Act(it, {.4: {"left feeler": {"at": (.3, -.3, 1.2), "holds": ball}}}))
    rows = values(s, tmp_path, pld_ir)
    ends = np.array([[float.fromhex(v) for v in r["at left feeler"]["properties"]["translation"]] for r in rows])
    where = {t: it.plain._goes(it.plain.state({"left feeler": {"at": p}, "hips": {"shift": (0, 0, -.15)}}), "leftHand", it.plain.chains["left feeler"].end)[0] for t, p in ((-1, (.3, -.3, 1.2)),)}
    assert np.allclose(ends[-1], where[-1], atol=1e-5)
    middle = np.array([.35, -.3, 1.5])
    assert np.allclose(np.linalg.norm(ends[int(FPS)] - middle), .05, atol=2e-3)  # on the side of the ball that it comes from
    hoof = np.array([[float.fromhex(v) for v in r["at right hoof"]["properties"]["translation"]] for r in rows])
    assert np.allclose(hoof[-1], (-.2, -.2, .1 + it.plain.rig.bones["rightFoot"]["rest"][2, 3]), atol=1e-5)


@pytest.mark.parametrize("order", ["giver first", "taker first"])
@pytest.mark.parametrize("group", [False, True])
def test_two_hand_a_thing_over_in_one_play_and_back(file, pld_ir, tmp_path, order, group):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -.9, 0))
    cup = P.Box(.04, .04, .08, key="cup").move_to((-.2, -.35, 1.15))
    thing = P.Group(cup, P.Sphere(radius=.01).move_to((-.2, -.35, 1.2))) if group else cup
    s.add(girl, boy, thing)
    off = np.asarray(cup.get_center()) - thing.get_center()
    held = (-.2, -.45, 1.35)
    gives = P.Act(girl, {.6: {"right hand": {"at": thing, "with": "wrist", "holds": thing}}, 1.2: {"right hand": {"at": held}}, 2.6: {"right hand": {"at": "right side"}}})  # who gives it goes once the other has it
    takes = P.Act(boy, {1.8: {"right hand": {"at": thing, "with": "wrist", "by": (0, .02, 0), "holds": thing}}, 2.6: {"right hand": {"at": (-.25, -.5, 1.25)}}})
    s.play(*(gives, takes)[::1 if order == "giver first" else -1])
    assert np.allclose(thing.get_center(), (-.25, -.5, 1.25), atol=5e-3)
    s.play(P.Act(girl, {.8: {"right hand": {"at": thing, "with": "wrist", "holds": thing}}, 1.6: {"right hand": {"at": (-.1, -.4, 1.3)}}}), P.Act(boy, {1.6: {"right hand": {"at": "right side"}}}))
    s.wait(.2)
    assert np.allclose(thing.get_center(), (-.1, -.4, 1.3), atol=5e-3)
    at = np.array([[float.fromhex(v) for v in r["cup"]["world"][12:15]] for r in values(s, tmp_path, pld_ir)]) - off
    gone = np.linalg.norm(np.diff(at, axis=0), axis=1)
    assert gone.max() < .12, np.flatnonzero(gone > .12)
    assert np.allclose(at[round(1.6 * FPS)], held, atol=5e-3) and np.allclose(at[round(2.65 * FPS)], (-.25, -.5, 1.25), atol=1e-2)
    assert np.allclose(at[-1], (-.1, -.4, 1.3), atol=1e-2)


def test_a_look_may_go_beside_a_thing_and_two_sit_on_one_bench(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.shift((.6, 0, 0))
    bench = P.Box(2, .4, .04).move_to((.1, 0, .43))
    s.add(girl, boy, bench)
    s.play(P.Act(girl, {.5: {"gaze": {"at": boy["head"], "by": (0, -.5, 0), "head": 1}, "blink": False, "hips": {"at": bench}}}), P.Act(boy, {.5: {"gaze": {"at": girl["head"], "by": (0, -.5, 0), "head": 1}, "hips": {"at": bench}}}))
    a, b = girl["hips"].get_center(), boy["hips"].get_center()
    assert np.allclose(b - a, (.6, 0, 0), atol=1e-6) and a[2] < .7  # each where it stood before the bench
    turn = girl._bone_now("head")[0, :3, :3] @ girl.plain.rig.bones["head"]["back"][:3, :3]
    assert 35 < np.degrees(np.arctan2(turn[1, 0], turn[0, 0])) < 60  # and not in profile
    s.wait(.1)
    s.to_wire()
    with pytest.raises(ValueError, match="no \"gaze\""):
        girl.pose({"blink": False})
    with pytest.raises(ValueError, match="so say what it looks `at`"):
        girl.pose({"gaze": {"by": (0, 0, 1)}})


def _two(file):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -.9, 0))
    cup = P.Box(.04, .04, .08, key="cup").move_to((-.2, -.35, 1.15))
    s.add(girl, boy, cup)
    return s, girl, boy, cup


def _cup(s, tmp_path, pld_ir):
    return np.array([[float.fromhex(v) for v in r["cup"]["world"][12:15]] for r in values(s, tmp_path, pld_ir)])


HAS = {"with": "wrist"}


@pytest.mark.parametrize("how", ["made before", "one after the other", "lagged", "lagged, the later first"])
def test_who_takes_it_later_has_it_however_the_acts_are_written(file, pld_ir, tmp_path, how):  # noqa: F811
    s, girl, boy, cup = _two(file)
    late = how.startswith("lagged")
    a = P.Act(girl, {1.0: {"right hand": {"at": cup, "holds": cup} | HAS}, 1.6: {"right hand": {"at": (-.2, -.5, 1.2)}}})
    b = P.Act(boy, {.6: {"right hand": {"at": cup, "holds": cup} | HAS}, 1.4: {"right hand": {"at": (-.3, -.6, 1.4)}}})
    if how == "made before":
        s.play(a)
        s.play(b)
    elif not late:
        s.play(P.Succession(a, b))
    elif how == "lagged":
        s.play(P.LaggedStart(a, b, lag_ratio=1.0 - 1e-3))
    else:
        s.play(P.Sequential(P.Wait(1.7), b), a)
    assert np.allclose(cup.get_center(), (-.3, -.6, 1.4), atol=5e-3)
    s.wait(.3)
    at = _cup(s, tmp_path, pld_ir)
    assert np.allclose(at[-1], (-.3, -.6, 1.4), atol=1e-2)
    assert np.linalg.norm(np.diff(at, axis=0), axis=1).max() < .12


def test_what_it_has_before_the_film_begins_is_in_its_hand(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, cup = _two(file)
    girl.set_pose({"right hand": {"at": cup, "holds": cup} | HAS})
    girl.set_pose({"right hand": {"at": (-.2, -.45, 1.35)}})
    s.wait(.3)
    s.play(P.Act(girl, {.6: {"right hand": {"at": (-.1, -.4, 1.2)}}}))
    s.wait(.1)
    at = _cup(s, tmp_path, pld_ir)
    assert np.allclose(at[:5], (-.2, -.45, 1.35), atol=2e-3) and np.allclose(at[-1], (-.1, -.4, 1.2), atol=2e-3)


@pytest.mark.parametrize("order", [1, -1])
def test_who_had_it_since_an_earlier_play_moves_it_and_another_takes_it(file, pld_ir, tmp_path, order):  # noqa: F811
    """The script reads it where the film has it, and the hand that gave it is held as if it never had."""
    s, girl, boy, cup = _two(file)
    aside = {"right hand": {"at": "right side"}}
    girl.set_pose(aside)
    free = girl._bone_now("right hand")[0]
    s.play(P.Act(girl, {.6: {"right hand": {"at": cup, "holds": cup} | HAS}}))
    s.play(*[P.Act(girl, {.6: {"right hand": {"at": (-.2, -.5, 1.3)}}, 2.2: aside}), P.Act(boy, {1.4: {"right hand": {"at": cup, "holds": cup} | HAS}})][::order])
    assert np.allclose(cup.get_center(), (-.2, -.5, 1.3), atol=5e-3)
    assert np.allclose(girl._bone_now("right hand")[0], free, atol=1e-2)
    s.wait(.2)
    assert np.allclose(_cup(s, tmp_path, pld_ir)[-1], (-.2, -.5, 1.3), atol=1e-2)


def test_a_group_goes_as_a_whole_or_member_by_member(file):
    s, girl, boy, cup = _two(file)
    pen = P.Sphere(radius=.01).move_to((-.2, -.3, 1.15))
    tray = P.Group(cup, pen)
    s.add(pen)
    act = lambda what: s.play(P.Act(girl, {.6: {"right hand": {"at": what, "holds": what} | HAS}, 1: {"right hand": {"holds": None}}}))  # noqa: E731
    act(tray)
    with pytest.raises(NotImplementedError, match="takes as a whole"):
        act(pen)
    s, girl, boy, cup = _two(file)
    s.add(pen := P.Sphere(radius=.01).move_to((-.2, -.3, 1.15)))
    act(pen)
    with pytest.raises(NotImplementedError, match="takes it by itself"):
        act(P.Group(cup, pen))


@pytest.mark.parametrize("nod", [0, .8])
@pytest.mark.parametrize("stands", [False, True])
def test_a_limb_puts_what_it_holds_where_its_pose_says(file, pld_ir, tmp_path, stands, nod):  # noqa: F811
    d = tmp_path / "small"
    shutil.copytree(file, d)
    card = next(d.glob("*.card.toml"))
    card.write_text(card.read_text().split("[body]")[0] + f"""[body]
hips = "hips"
chest = "chest"
[limbs]
feeler = {{ bones = {'["leftUpperLeg", "leftLowerLeg", "leftFoot"]' if stands else '["leftShoulder", "leftUpperArm", "leftLowerArm", "leftHand"]'}, bends = "{'forward' if stands else 'back'}", stands = {str(stands).lower()} }}
""")
    at, to = ((.1, -.2, .1), (.12, -.3, .35)) if stands else ((.35, -.4, 1.4), (.3, -.35, 1.2))
    s, it, ball = P.Scene(fps=FPS), P.Figure(str(d), alive=0), P.Sphere(radius=.1, key="cup").move_to(at)
    s.add(it, ball)
    s.play(P.Act(it, {.5: {"feeler": {"at": ball, "holds": ball}}, 1.2: {"feeler": {"at": to, "nod": nod}}}))
    assert np.allclose(ball.get_center(), to, atol=2e-3)
    s.wait(.2)
    at = _cup(s, tmp_path, pld_ir)
    assert np.allclose(at[-1], to, atol=2e-3)
    assert np.linalg.norm(np.diff(at, axis=0), axis=1).max() < .06


R, L = (lambda at, side=side, **more: {f"{side} hand": {"at": at} | HAS | more} for side in ("right", "left"))  # noqa: E731


def _ends(s, cup, at, tmp_path, pld_ir):
    """The script and the film have it at a place at the end."""
    assert np.allclose(cup.get_center(), at, atol=1e-2)
    s.wait(.2)
    film = _cup(s, tmp_path, pld_ir)
    assert np.allclose(film[-1], at, atol=1e-2), film[-1]
    return film


@pytest.mark.parametrize("order", [1, -1])
def test_one_figures_hands_may_be_two_acts_of_a_play(file, pld_ir, tmp_path, order):  # noqa: F811
    s, girl, boy, cup = _two(file)
    cup.move_to((-.05, -.35, 1.15))
    s.play(*[P.Act(girl, {.6: R(cup, holds=cup), 1.2: R((0, -.4, 1.3))}), P.Act(girl, {2: L(cup, holds=cup), 2.8: L((.15, -.4, 1.2))})][::order])
    film = _ends(s, cup, (.15, -.4, 1.2), tmp_path, pld_ir)
    assert np.allclose(film[round(1.4 * FPS)], (0, -.4, 1.3), atol=1e-2)


def test_an_act_that_is_not_played_takes_nothing(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, cup = _two(file)
    act = P.Act(girl, {.6: R(cup, holds=cup), 1.4: R((-.2, -.5, 1.3)), 2.2: R((-.1, -.5, 1.2), holds=None)})
    P.Act(boy, {1.0: R(cup, holds=cup), 1.8: R((-.3, -.6, 1.4))})
    s.play(act)
    _ends(s, cup, (-.1, -.5, 1.2), tmp_path, pld_ir)


def test_a_hand_may_be_said_again_to_hold_what_it_holds(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, cup = _two(file)
    s.play(P.Act(girl, {.6: R(cup, holds=cup), 1.2: R((-.2, -.5, 1.3), holds=cup), 2: R((0, -.4, 1.2), holds=cup)}))
    before = cup.get_center()
    s.play(P.Act(girl, {.6: R(cup, holds=cup)}))
    _ends(s, cup, before, tmp_path, pld_ir)


@pytest.mark.parametrize("order", [1, -1])
def test_who_takes_it_last_by_words_has_it(file, pld_ir, tmp_path, order):  # noqa: F811
    """Acts whose moments are other items' edges."""
    s, girl, boy, cup = _two(file)
    dot = P.Sphere(radius=.02).move_to((1, 1, 1))
    s.add(dot)
    m = [dot.animate(run_time=.6).shift((.1, 0, 0)) for _ in range(4)]
    acts = [P.Act(girl, {m[0].start + .1: {"head": {"turn": .2}}, m[0].end: R(cup, holds=cup), m[1].end: R((-.2, -.5, 1.2))}), P.Act(boy, {m[2].end: R(cup, holds=cup), m[3].end: R((-.3, -.6, 1.4))})]
    s.play(P.Sequential(*m), *acts[::order])
    s.play(P.Act(boy, {1.0: R((-.3, -.6, 1.3), holds=None), 2.0: {"right hand": {"at": "right side"}}}))
    _ends(s, cup, (-.3, -.6, 1.3), tmp_path, pld_ir)


@pytest.mark.parametrize("plays", [1, 4])
def test_two_trade_two_things(file, pld_ir, tmp_path, plays):  # noqa: F811
    s, girl, boy, cup = _two(file)
    pen = P.Box(.02, .02, .1, key="pen").move_to((.02, -.55, 1.15))
    s.add(pen)
    acts = [P.Act(girl, {.6: R(cup, holds=cup), 1.2: R((-.2, -.5, 1.2), holds=None)}), P.Act(boy, {.8: L(pen, holds=pen), 1.4: L((-.05, -.5, 1.2), holds=None)}),
            P.Act(boy, {.7: R(cup, holds=cup), 1.4: R((-.3, -.6, 1.3))}), P.Act(girl, {.9: L(pen, holds=pen), 1.6: L((.1, -.4, 1.25))})]
    if plays == 1:
        s.play(P.Sequential(P.Parallel(*acts[:2]), P.Parallel(*acts[2:])))
    else:
        for a in acts:
            s.play(a)
    assert np.allclose(pen.get_center(), (.1, -.4, 1.25), atol=1e-2)
    film = _ends(s, cup, (-.3, -.6, 1.3), tmp_path, pld_ir)
    assert np.linalg.norm(np.diff(film, axis=0), axis=1).max() < .12


def test_one_changes_hands_with_two_things(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, cup = _two(file)
    pen = P.Box(.02, .02, .1, key="pen").move_to((.2, -.35, 1.15))
    s.add(pen)
    s.play(P.Act(girl, {.6: R(cup, holds=cup) | L(pen, holds=pen), 1.2: R((-.05, -.4, 1.2), holds=None) | L((.05, -.4, 1.2), holds=None)}))
    s.play(P.Act(girl, {.6: R("right side") | L("left side")}))
    s.play(P.Act(girl, {.8: R(pen, holds=pen), 1.4: R((-.2, -.4, 1.3))}))
    s.play(P.Act(girl, {.8: L(cup, holds=cup), 1.4: L((.2, -.4, 1.3))}))
    assert np.allclose(pen.get_center(), (-.2, -.4, 1.3), atol=1e-2)
    _ends(s, cup, (.2, -.4, 1.3), tmp_path, pld_ir)


def test_hands_keep_off_a_table_of_the_scene(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.shift((1, .2, 0)).rotate(.5, axis=(0, 0, 1))
    A, b = girl._stands_at()
    at = lambda p: tuple(float(v) for v in A @ np.array(p, float) + b)  # noqa: E731
    table = P.Box(1.6, .64, .04).move_to(at((0, -.62, .98)))
    s.add(girl, table)
    girl["right hand"]
    assert girl.keep_off(table) is girl
    s.play(P.Act(girl, {0: {"right hand": {"at": at((-.18, -.16, .84)), "with": "wrist"}}, 1.2: {"right hand": {"at": at((-.2, -.45, 1.03)), "with": "wrist"}}}))
    p = spots(values(s, tmp_path, pld_ir), girl, "right hand") @ A.T + b
    inside = (np.array([.8, .32, .02]) + .03 - np.abs(p - np.array(table.get_center()))).min(1)
    assert inside.max() < .021 and np.linalg.norm(p[-1] - at((-.2, -.45, 1.03))) < .03  # it lies on the table at the end
    with pytest.raises(TypeError, match="keep_off: a thing of the scene"):
        girl.keep_off((1, 2, 3))


def test_a_hand_on_a_thing_stays_with_it_while_one_in_the_air_drifts(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    ball = P.Sphere(radius=.02).move_to((-.2, -.35, 1.45))
    s.add(girl, ball)
    girl["left hand"], girl["right hand"]
    s.play(P.Act(girl, {0: {"right hand": {"at": ball, "with": "wrist", "by": (0, 0, .03)}, "left hand": {"at": (.2, -.35, 1.45), "with": "wrist"}}}), P.Wait(3))
    rows = values(s, tmp_path, pld_ir)
    right, left = (np.ptp(spots(rows, girl, n)[4:], axis=0).max() for n in ("right hand", "left hand"))
    assert right < 1e-4 and left > .003


def test_a_thing_is_taken_from_a_table_carried_and_put_down_as_it_was(file, pld_ir, tmp_path):  # noqa: F811
    """Nothing is told of the table: its hand comes over the edge, its fingers lie on it and close as the thing leaves it, and it opens where it lets go."""
    s, girl, top = P.Scene(fps=FPS), P.Figure(file, alive=0), 1.0
    girl.shift((2, 1, 0)).rotate(.4, axis=(0, 0, 1))
    A, b = girl._stands_at()
    at = lambda x, y, z: tuple(float(v) for v in A @ np.array((x, y, z)) + b)  # noqa: E731
    table = P.Box(3, 3, .04).move_to(at(0, -1.82, top - .02))  # as wide as a room, and she stands before it
    cup = P.Cylinder(radius=.03, height=.1, key="cup").move_to(at(-.2, -.42, top + .05))
    s.add(girl, table, cup)
    fingers = ["rightHand", *(f"right{f}Distal" for f in ("Index", "Middle", "Ring", "Little"))]
    for f in fingers:
        girl[f]
    was = np.array(cup.get_center())
    s.play(P.Act(girl, {.9: {"right hand": {"at": cup, "holds": cup}}, 1.5: {"right hand": {"at": at(-.15, -.4, top + .3)}}, 2.4: {"right hand": {"at": at(-.05, -.45, top + .05), "holds": None}}, 3.3: {"right hand": {"at": "right side"}}}))
    rows = values(s, tmp_path, pld_ir)
    M = np.array([[float.fromhex(v) for v in r["cup"]["world"]] for r in rows]).reshape(-1, 4, 4)
    assert np.allclose(M[-1, 3, :3], at(-.05, -.45, top + .05), atol=2e-3) and np.allclose(M[-1, 2, :3] / np.linalg.norm(M[-1, 2, :3]), (0, 0, 1), atol=.02)  # upright, where it was put
    assert np.allclose(M[:16, 3, :3], was, atol=1e-6) and M[:, 3, 2].min() > top + .045 and M[:, 3, 2].max() > top + .25
    assert np.linalg.norm(np.diff(M[:, 3, :3], axis=0), axis=1).max() < .08
    for f in fingers:
        p = (spots(rows, girl, f) @ A.T + b)[6:]  # her hands stand in it as the act begins
        over = (np.abs(p[:, :2] - np.array(table.get_center())[:2]) < 1.45).all(1)
        assert over.any() and p[over, 2].min() > top - .032, (f, p[over, 2].min())  # where two holds are as good, which is taken goes by the last bit of a sine, and so by the processor
    assert not np.any(np.abs(_closed(girl)) > 1e-9)


def test_a_hand_opens_under_what_a_thing_lies_on_and_closes_as_it_leaves_that(file):
    s, girl, top = P.Scene(fps=FPS), P.Figure(file, alive=0), 1.0
    ball = P.Sphere(radius=.03).move_to((-.2, -.42, top + .03))
    s.add(girl, P.Box(1.6, .7, .04).move_to((0, -.6, top - .02)), ball)
    s.play(P.Act(girl, {.9: {"right hand": {"at": ball, "holds": ball}}}))
    on_it = _closed(girl)
    s.play(P.Act(girl, {.8: {"right hand": {"at": (-.2, -.4, top + .3)}}}))
    in_air = _closed(girl)
    assert (in_air > on_it + 1e-6).any() and (in_air >= on_it - 1e-6).all(), (on_it, in_air)
    s.play(P.Act(girl, {.8: {"right hand": {"at": (-.1, -.42, top + .03)}}}))  # and lies on it as it brings it back
    assert (_closed(girl) < in_air - 1e-6).any()


def test_what_is_in_a_turned_hand_far_from_the_middle_of_a_scene_is_taken_where_it_is(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    far = np.array([6.0, -4.0, 0])
    girl.shift(far)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift(far + (0, -.85, 0))
    book = P.Box(.12, .18, .02, key="book").move_to(far + (-.2, -.35, 1.2))
    s.add(girl, boy, book)
    s.play(P.Act(girl, {.8: {"right hand": {"at": book, "holds": book}}, 1.6: {"right hand": {"at": tuple(far + (-.02, -.42, 1.25)), "nod": .5, "turn": .5}}}))
    s.play(P.Act(boy, {1.0: {"right hand": {"at": book, "holds": book}}, 2.0: {"right hand": {"at": tuple(far + (-.15, -.6, 1.3))}}}), P.Act(girl, {1.4: {"right hand": {"at": "right side"}}}))
    rows = values(s, tmp_path, pld_ir)
    M = np.array([[float.fromhex(v) for v in r["book"]["world"]] for r in rows]).reshape(-1, 4, 4)
    p = M[:, 3, :3]
    gone = np.linalg.norm(np.diff(p, axis=0), axis=1)
    assert gone[round(1.7 * FPS):round(2.55 * FPS)].max() < .012, gone.round(3)  # she holds it still, and it is as still as he takes it
    assert gone.max() < .08, ' '.join(f'{v:.3f}' for v in gone)
    assert np.allclose(p[-1], far + (-.15, -.6, 1.3), atol=1e-2)


def test_what_is_only_planned_or_posed_leaves_a_hold_as_it_is(file):
    top, made = 1.0, []
    for plans in (False, True):
        s, girl, ball = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Sphere(radius=.035).move_to((-.2, -.42, top + .035))
        s.add(girl, P.Box(1.6, .7, .04).move_to((0, -.6, top - .02)), ball)
        s.play(P.Act(girl, {.9: {"right hand": {"at": ball, "holds": ball}}}))
        if plans:  # not played
            girl.set_pose({"jawOpen": .1})
            P.Act(girl, {.5: {"right hand": {"at": (-.2, -.4, top + .3)}}, 1.0: {"right hand": {"at": (-.1, -.42, top + .035), "holds": None}}})
        s.play(P.Act(girl, {.8: {"right hand": {"at": (-.2, -.4, top + .3)}}}))
        made.append(_closed(girl))
    assert np.allclose(*made)
    girl.set_pose({"right hand": {"at": (-.1, -.4, top + .2), "holds": None}})
    assert not np.any(np.abs(_closed(girl)) > 1e-9) and girl._starts([])["right hand", ("fitted",)] == 0


def test_what_only_seems_near_is_not_in_a_hands_way(file):
    s, girl, ball = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Sphere(radius=.035).move_to((-.2, -.4, 1.2))
    s.add(girl, ball, P.Box(6, .1, .1).rotate(.785, axis=P.OUT).move_to((-.2, 1.1, 1.2)))
    s.play(P.Act(girl, {.9: {"right hand": {"at": ball, "holds": ball}}}))
    assert min(_closed(girl)) > .1


def test_what_another_brings_is_taken_where_it_then_is_and_not_from_the_table(file, pld_ir, tmp_path):  # noqa: F811
    """In one play: he takes a ring from a table and holds it up on its edge, and she has it on a hand that is told to be flat and gives way a little under it."""
    s, girl, boy, top = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0), .95
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((0, -.95, 0))
    ring = P.Torus(.04, .015, key="ring").rotate(P.PI / 2, axis=P.RIGHT).move_to((0, -.5, top + .055))
    s.add(girl, boy, P.Box(1.6, .5, .04).move_to((0, -.5, top - .02)), ring)
    girl["right hand"]
    s.play(P.Act(boy, {.8: {"left hand": {"at": ring, "holds": ring}}, 1.6: {"left hand": {"at": (-.12, -.42, 1.35)}}, 3.6: {}}),
           P.Act(girl, {2.4: {"right hand": {"at": ring, "holds": ring, "palm": "up", "flat": 1}}, 3.3: {"right hand": {"at": (-.15, -.35, 1.35)}}}))
    assert min(_closed(girl)[:2]) > .05  # it would fall from a flat hand
    rows = values(s, tmp_path, pld_ir)
    p = np.array([[float.fromhex(v) for v in r["ring"]["world"]] for r in rows]).reshape(-1, 4, 4)[:, 3, :3]
    hand = spots(rows, girl, "right hand")
    assert p[round(1.8 * FPS):, 2].min() > 1.32 and np.allclose(p[-1], (-.15, -.35, 1.35), atol=1e-2)
    assert hand[round(2.25 * FPS):, 2].min() > 1.1  # she goes to where it is, and not by the table
    assert np.linalg.norm(hand[round(2.6 * FPS):] - p[round(2.6 * FPS):], axis=1).max() < .16


def test_who_walks_and_takes_in_one_play_has_the_hold_of_where_it_then_stands(file, pld_ir, tmp_path):  # noqa: F811
    """The same as in two plays: it comes 2 m from the side and round by a quarter, and then takes a box from a table."""
    made = []
    for together in (True, False):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        girl.shift((-2, .1, 0)).rotate(np.pi / 2, axis=(0, 0, 1))
        box = P.Box(.05, .05, .1, key="box").move_to((-.2, -.42, 1.0))
        s.add(girl, P.Box(1.6, .6, .04).move_to((0, -.6, .93)), box)
        walk = P.Walk(girl, to=(0, 0, 0), facing=(0, -2, 0))
        late = walk.there + .3 if together else .1
        act = P.Act(girl, {late + .7: {"right hand": {"at": box, "holds": box}}, late + 1.6: {"right hand": {"at": (-.1, -.35, 1.25)}}})
        s.play(walk, act) if together else (s.play(walk), s.play(act))
        made.append((_closed(girl), np.subtract(box.get_center(), girl._part_now("right hand")), girl._part_now("right hand")))
        rows = values(s, tmp_path / str(together), pld_ir) if (tmp_path / str(together)).mkdir() is None else None
        p = np.array([[float.fromhex(v) for v in r["box"]["world"]] for r in rows]).reshape(-1, 4, 4)[:, 3, :3]
        assert np.allclose(p[-1], (-.1, -.35, 1.25), atol=1e-2) and np.linalg.norm(np.diff(p, axis=0), axis=1).max() < .06
    for a, b in zip(*made):
        assert np.allclose(a, b, atol=.03), (a, b)


def test_one_moment_of_many_is_as_it_is_by_itself(file):
    F = P.Figure(file).plain
    act = F.act({0: {"head": {"turn": .2}}, 1: {"right hand": {"at": (-.2, -.3, 1.2)}, "chest": {"nod": .2}}})
    t = np.array([0.0, .4, 1.0])
    many = act.state(t)
    for k, at in enumerate(t):
        one, row = act.state(np.array([at])), Row(many, k)
        assert all(np.allclose(row.matrix(b), one.matrix(b), atol=1e-9) and row.matrix(b).shape == (1, 4, 4) for b in F.rig.bones)


@pytest.mark.parametrize("far, says", [(.35, False), (1.6, True)])
def test_a_hand_that_stops_short_says_so(file, far, says):
    s, girl, ball = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Sphere(radius=.03).move_to((-.2, -far, 1.1))
    s.add(girl, ball)
    with warnings.catch_warnings(record=True) as told:
        warnings.simplefilter("always", ReachWarning)
        s.play(P.Act(girl, {.8: {"right hand": {"at": ball}}, 1.6: {"right hand": {"at": "right side"}}}))
        s.wait(.2)
        s.to_wire()
    told = [str(w.message) for w in told if issubclass(w.category, ReachWarning)]
    assert bool(told) == says and all("'right hand' at 0.8 s stops" in m for m in told)


def test_one_place_of_a_body_is_not_taken_for_another(file):
    """How it stands is kept by numbers, and a place of its own is told by its name alone."""
    girl = P.Figure(file)
    hands = []
    for place in ("chin", "left side"):
        says = girl.pose({"right hand": {"at": place}})
        ahead = stage._Ahead(girl, {0.0: dict(says)}, girl._starts([says]), lambda keys: {c: lambda t, v=v: np.full(np.shape(t), float(v)) for c, v in keys[0.0].items()})
        hands.append(ahead.then(0.0)[1].matrix(girl.plain.hand("right").bones["index"][0])[0, :3, 3])
    assert np.linalg.norm(hands[0] - hands[1]) > .1


def test_it_greets_the_first_time_its_eyes_come_to_another_and_not_again(file):
    s = P.Scene(fps=FPS)
    girl, boy = P.Figure(file, alive=1), P.Figure(file, alive=1).shift((1.2, -.5, 0))
    s.add(girl, boy)
    look, away = {.5: {"gaze": boy}}, {.5: {"gaze": (0, -2, 1.5)}}
    greets = lambda poses: [t for t, much in girl.act(poses).greets if much]  # noqa: E731
    assert greets(look) == [.5] and greets(look) == [.5]  # asked for a picture it has met nobody yet
    assert greets(away) == [] and greets({.5: {"gaze": boy, "greets": 0}}) == [] and girl.act({.5: {"gaze": boy, "greets": 1.5}}).greets == [(.5, 1.5)]
    P.Act(girl, look)  # and one that isn't played counts nothing
    assert greets(look) == [.5]
    s.play(P.Act(girl, look))
    s.play(P.Act(girl, away))
    assert greets(look) == []
    boy.alive.set_value(0)
    assert [t for t, _ in boy.act({.5: {"gaze": girl}}).greets] == []


def test_an_eye_behind_a_clear_front_has_no_gloss_of_its_own():
    """The lamp mirrors itself in the front; the gloss of the iris behind lay over the pupil in the sun as a pale veil. A face with a clear eye in it is not behind that."""
    from types import SimpleNamespace as N

    box = lambda middle, half: N(own=None, points=np.array([[sx, sy, sz] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]) * half + middle)  # noqa: E731
    meshes = {"front": box((.05, -.12, 1.0), (.025, .01, .025)), "eye": box((.05, -.09, 1.0), (.03, .03, .03)), "other": box((-.05, -.09, 1.0), (.03, .03, .03)), "face": box((0, 0, 1.0), (.1, .13, .15))}
    assert stage._under_clear(N(skins=N(meshes=meshes)), ("front",), list(meshes)) == {"eye"}
    assert not stage._under_clear(N(skins=N(meshes=meshes)), ("front",), ["eye", "other", "face"])  # a front that isn't drawn mirrors nothing
"""A figure in a scene: what the engine works out for it against its plain form, and what a script may do with it."""
import shutil
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import stage, vrm
from palladion.figures.bones import Row
from palladion.figures.words import HANDS
from palladion.rig.misses import ReachWarning
from palladion.rig.reads import current_value, now
from palladion.rig.tests.test_figure import girl as drawn_girl
from palladion.rig.tests.test_figure import values

from .test_figures import small

FPS = 20
POSES = {0: {"jawOpen": .1, "gaze": (.2, -2, 1.7)}, (.4, 1): {"head": {"turn": .4}, "right hand": {"at": (-.2, -.3, 1.3)}, "brows": {"up": .5}}, 1.6: {"gaze": {"at": (-1.5, -1, 1.2), "head": .5}, "right hand": {"at": "right side"}}}


@pytest.fixture(scope="module")
def file(tmp_path_factory):
    d = tmp_path_factory.mktemp("figures")
    vrm.Source(small(d / "small.vrm")).write(d / "small")
    return str(d / "small")


def spots(rows, girl, name) -> np.ndarray:
    """Where a part of it is at every frame, in the figure's own coordinates."""
    girl[name]
    return np.array([[float.fromhex(v) for v in r["at " + name]["properties"]["translation"]] for r in rows])


def test_an_act_in_a_scene_is_the_plain_one(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    parts = [girl[n] for n in ("head", "right hand", "mouth" if "mouth" in girl.plain.card.places else "neck")]
    play = P.Act(girl, POSES, blinks=(.5,))
    s.play(play)
    s.wait(.3)
    rows = values(s, tmp_path, pld_ir)
    act = girl.act(POSES, alive=0, blinks=(.5,))
    S = act.state(np.arange(len(rows)) / round(play.seconds * FPS) * play.seconds)  # a play lasts whole frames, and it comes to rest after it
    for name in girl._parts:
        bone, M = girl._goes_with(name)
        off = np.abs(spots(rows, girl, name) - (S.matrix(bone) @ M)[:, :3, 3]).max(1)
        assert off.max() < 2e-6, (name, [(k, round(float(v), 6)) for k, v in enumerate(off) if v > 2e-6])
    assert len(parts) == 3 and np.ptp(spots(rows, girl, "right hand"), axis=0).max() > .2


def test_what_startles_it_in_a_scene_does_so_as_plainly(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, loose=False)
    s.add(girl)
    girl["head"], girl["hips"], girl["right hand"]
    poses = {.3: {"startled": .9}, .75: {"gaze": (-1.5, -1, 1.2)}}
    play = P.Act(girl, poses)
    s.play(play)
    s.wait(play._whole - play.seconds + 2)  # it comes to rest after its last pose, and its head goes on coming round for a while
    rows, act = values(s, tmp_path, pld_ir), girl.act(poses, alive=0)
    S = act.state(np.arange(len(rows)) / FPS)
    for name in ("head", "hips", "right hand"):
        bone, M = girl._goes_with(name)
        assert np.abs(spots(rows, girl, name) - (S.matrix(bone) @ M)[:, :3, 3]).max() < 7e-4  # its table is read between its rows
    assert play._whole > 1.6  # until it has passed; and meanwhile the head goes on coming round to what it looks at


def test_a_lantern_with_a_lamp_in_it_is_a_thing_like_any_other(file, pld_ir, tmp_path):  # noqa: F811
    """A light in a group makes that no larger, wherever it is read: at the script's line and in the film."""
    from palladion.core import Light

    def rows(*lights):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        lantern = P.Group(P.Box(.08, .08, .12), *map(P.Mobject, lights)).move_to((-.3, -.3, 1.1))
        assert np.allclose(lantern.get_center(), (-.3, -.3, 1.1)) and np.allclose(lantern.get_top(), (-.3, -.26, 1.1))
        s.add(girl, lantern)
        girl["right hand"]
        s.play(P.Act(girl, {.5: {"right hand": {"at": lantern, "holds": lantern}}, 1.0: {"right hand": {"at": (-.2, -.35, 1.3)}}}))
        return spots(values(s, tmp_path, pld_ir), girl, "right hand")

    lamp = Light(kind="rectangle", size=(.05, .05)).aim((0, 1, 0), illuminance=8)
    assert np.allclose(rows(lamp, Light(kind="fill")), rows(), atol=1e-6)


def test_it_goes_on_from_where_it_is_wherever_it_stands(file, pld_ir, tmp_path):  # noqa: F811
    """Two acts and a line, of a figure that is moved, turned and made larger, whose hand stays on a thing that moves."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.shift((1, .2, .5)).rotate(.5, axis=(0, 0, 1)).scale(1.2, about_point=(0, 0, 0))
    turn = 1.2 * np.array([[np.cos(.5), -np.sin(.5), 0], [np.sin(.5), np.cos(.5), 0], [0, 0, 1]])
    away = girl.get_center() - turn @ P.Figure(file).get_center()
    scene = lambda p: turn @ np.array(p, float) + away  # noqa: E731
    dot = P.Sphere(radius=.02).move_to(scene((-.2, -.3, 1.3)))
    s.add(girl, dot)
    hand = girl["right hand"]
    later = P.Act(girl, {.5: {"jawOpen": .5}})  # made before the hand is anywhere
    s.play(P.Act(girl, {.5: {"right hand": {"at": dot, "with": "wrist"}, "gaze": dot}}))
    s.play(later, dot.animate.shift((-.05, .05, -.1)))
    assert girl.get_pose()["face", ("number", "jawOpen")] == pytest.approx(.5)
    assert np.isfinite(girl["head"].get_center()).all()
    s.play(girl.animate.set_pose({"jawOpen": 0, "head": {"nod": .2}}), run_time=.5)
    girl.set_pose({"gaze": None})
    assert not any(v for (n, w), v in girl.get_pose().items() if n == "gaze" and w[0] == "eyes")
    s.wait(.2)
    at = [scene(p) for p in spots(values(s, tmp_path, pld_ir), girl, "right hand")]
    assert np.allclose(at[12], scene((-.2, -.3, 1.3)) + P.smooth(.1) * np.array((-.05, .05, -.1)), atol=1e-4)  # the thing has set out by then
    assert np.allclose(at[-1], scene((-.2, -.3, 1.3)) + (-.05, .05, -.1), atol=1e-4)
    assert hand is girl["right hand"]


def test_it_stands_beside_a_drawn_one(file, pld_ir, tmp_path):  # noqa: F811
    """Both are bent by a rig: what a drawn one's gradients need is not asked of a solid one."""
    s, solid, flat = P.Scene(fps=FPS), P.Figure(file, alive=0), drawn_girl()
    flat.add(P.Square(.3, fill_opacity=1).set_fill(P.LinearGradient(P.RED, P.BLUE)).move_to(flat["left elbow"]), on="left arm")
    s.add(solid, flat)
    solid["head"]
    flat.set_pose({"left elbow": 1.2})
    s.play(P.Act(solid, {.5: {"head": {"turn": .4}}}), flat.animate.set_pose({"left elbow": .3}))
    turned = spots(values(s, tmp_path, pld_ir), solid, "head")
    assert len(turned) > 1 and np.isfinite(turned).all()


def test_a_copy_is_another_figure(file, pld_ir, tmp_path):  # noqa: F811
    s, a = P.Scene(fps=FPS), P.Figure(file, alive=0)
    a.set_pose({"chest": {"turn": .5}})
    a["head"]
    b = a.copy()
    s.add(a, b)
    s.play(P.Act(b, {.5: {"chest": {"turn": -.5}, "head": {"nod": .4}}}))
    assert b["head"].node is not a["head"].node
    assert a.get_pose()["chest", "turn"] == pytest.approx(.5) and b.get_pose()["chest", "turn"] == pytest.approx(-.5)
    s.to_wire()
    assert a.rig.program != b.rig.program and len(a.rig.values) < len(b.rig.values)


def test_a_thing_in_its_hand_goes_with_it(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    cup = P.Sphere(radius=.03)
    girl["right hand"].add(cup)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"right hand": {"at": (.1, -.3, 1.4)}}}))
    s.to_wire()
    assert cup.node.parent is girl["right hand"].node
    with pytest.raises(KeyError, match="'right hoof' is no part of"):
        girl["right hoof"]


def test_a_foothold_is_a_part_and_bears_a_hand(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    at = tuple(girl.plain.card.places["left foothold"][1:])
    assert np.allclose(girl["left foothold"].get_center(), at, atol=1e-6)
    s.play(P.Act(girl, {.5: {"chest": {"turn": .4}, "right hand": {"at": "left foothold"}}}))
    s.to_wire()
    assert np.allclose(girl["left foothold"].get_center(), at, atol=1e-6)


def test_a_figure_looks_into_the_camera_wherever_that_goes(file, pld_ir, tmp_path):  # noqa: F811
    """As it looks at the place where the camera is in the end, and not to where it stood; and after a play in which that moved."""
    heads = []
    for said in ("camera", "place", "first"):
        s = P.Scene(fps=FPS, camera=P.Camera(look_at=(0, 0, 1.4), distance=4, azimuth=-np.pi / 2, elevation=0))
        girl, goes, first = P.Figure(file, alive=0), lambda: s.camera.animate(run_time=1.4).orbit(.7, .2), s.camera._stands_now()  # noqa: B023
        s.add(girl)
        girl["head"]
        if said != "camera":
            s.play(goes())
            assert np.allclose(s.camera._stands_now(), 4 * np.array((np.cos(.2) * np.sin(.7), -np.cos(.2) * np.cos(.7), np.sin(.2))) + (0, 0, 1.4), atol=1e-4)
        at = {"camera": s.camera, "place": s.camera, "first": tuple(first.tolist())}[said]
        look = {"at": at, "head": 1, "body": "still"}
        s.play(P.Act(girl, {.3: {"gaze": look}, 1.5: {"gaze": look, "brows": "up"}}), *([goes()] if said == "camera" else []))
        s.wait(1)
        (tmp_path / said).mkdir()
        heads.append(np.array([float.fromhex(v) for v in values(s, tmp_path / said, pld_ir)[-1]["at head"]["world"]]))
    assert np.allclose(heads[0], heads[1], atol=.03) and np.abs(heads[0] - heads[2]).max() > .3
    assert stage.Goal(s.camera) == stage.Goal(s.camera)


def test_a_way_is_said_by_words_that_are_known():
    from palladion.figures.words import _way

    assert np.allclose(_way("", {"right": 1, "up": 1}, "big"), np.array((-1, 0, 1)) / 2 ** .5) and np.allclose(_way("", "in", "left"), (-1, 0, 0))
    with pytest.raises(ValueError, match="a way is one of forward, back, up, down, left, right, .*not 'in'"):  # of what is on neither side
        _way("trunk: bends", {"in": 1}, "trunk")


def test_hands_take_carry_put_down_and_hand_over(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file), P.Figure(file)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -.88, 0))
    cup = P.Box(.04, .04, .08, key="cup").move_to((-.2, -.35, 1.15))
    s.add(girl, boy, cup)
    home, there, raised = np.array([-.2, -.35, 1.15]), np.array([-.05, -.3, 1.15]), np.array([-.2, -.45, 1.35])
    s.play(P.Act(girl, {.6: {"right hand": {"at": cup, "with": "wrist", "by": (-.03, 0, .01), "holds": cup}, "gaze": cup}, 1.3: {"right hand": {"at": tuple(raised)}},
                        2.1: {"right hand": {"at": tuple(there), "holds": None}}, 2.9: {"right hand": {"at": "right side"}}}))
    assert np.allclose(cup.get_center(), there, atol=1e-4)  # as it was taken, whatever way the arm came
    s.play(cup.animate.shift((0, 0, .1)), run_time=.5)
    s.play(P.Act(girl, {.6: {"left hand": {"at": cup, "with": "wrist", "holds": cup}}, 1.2: {"left hand": {"at": (.02, -.37, 1.35)}}}))
    s.play(P.Act(boy, {.6: {"right hand": {"at": cup, "with": "wrist", "holds": cup}}, 1.4: {"right hand": {"at": (-.2, -.67, 1.2)}}}), P.Act(girl, {1.2: {"left hand": {"at": "left side"}}}))
    s.wait(.2)
    assert np.allclose(cup.get_center(), (-.2, -.67, 1.2), atol=2e-3)
    assert [h for _, h in cup.__dict__["_lent"].hands] == ["right hand", "left hand", "right hand"]
    at = np.array([[float.fromhex(v) for v in r["cup"]["world"][12:15]] for r in values(s, tmp_path, pld_ir)])
    gone = np.linalg.norm(np.diff(at, axis=0), axis=1)
    assert gone.max() < .16, np.flatnonzero(gone > .16)  # it never jumps, taken, let go or handed over
    assert np.allclose(at[:12], home) and np.allclose(at[round(1.45 * FPS)], raised, atol=2e-3)
    assert np.allclose(at[round(2.4 * FPS)], there, atol=2e-3)
    assert np.allclose(at[-1], (-.2, -.67, 1.2), atol=8e-3)  # in a hand in the air, which is never quite still


def test_a_solid_figure_and_a_drawn_one_hand_a_thing_to_each_other(file, pld_ir, tmp_path):  # noqa: F811
    """The solid one stands before the picture that the other is drawn in; the thing goes from hand to hand and back, and is put down."""
    s, solid, drawn = P.Scene(fps=FPS), P.Figure(file, alive=0), drawn_girl()
    solid.rotate(-np.pi / 2, axis=(1, 0, 0), about_point=(0, 0, 0)).shift((-.9, 0, 0))
    drawn.scale(.35, about_point=P.ORIGIN).shift((.08, .25, 0))
    cup = P.Box(.05, .08, .05, key="cup").move_to((-1.1, 1.15, .35))
    s.add(drawn, solid, cup)
    mid, near, end = (-.62, 1.15, .4), (-.2, 1.1), (-.6, 1.1, .4)
    R = "right hand"
    s.play(P.Act(solid, {.6: {R: {"at": cup, "with": "wrist", "holds": cup}}, 1.2: {R: {"at": mid}}, 2.3: {R: {"at": "right side"}}}),
           P.Act(drawn, {1.8: {R: {"at": cup, "holds": cup}}, 2.6: {R: {"at": near}}}))
    assert np.allclose(cup.get_center()[:2], near, atol=2e-3)
    s.play(P.Act(drawn, {.6: {R: {"at": mid[:2]}}, 1.6: {R: {"at": None}}}), P.Act(solid, {1.1: {"left hand": {"at": cup, "with": "wrist", "holds": cup}}, 2: {"left hand": {"at": end, "holds": None}}}))
    s.wait(.2)
    assert [(f() is solid, h) for f, h in cup.__dict__["_lent"].hands] == [(True, R), (False, R), (True, "left hand")]
    at = np.array([[float.fromhex(v) for v in r["cup"]["world"][12:15]] for r in values(s, tmp_path, pld_ir)])
    assert np.linalg.norm(np.diff(at, axis=0), axis=1).max() < .14 and np.allclose(at[-1], end, atol=3e-3)


def test_a_second_hand_goes_with_what_the_first_holds_and_both_tilt_it(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    page = P.Box(.2, .12, .004, key="page").move_to((0, -.3, 1.2))
    s.add(girl, page)
    girl["left hand"]
    s.play(P.Act(girl, {.5: {"right hand": {"at": page, "with": "wrist", "by": (-.1, 0, 0), "holds": page}}, 1: {"left hand": {"at": page, "with": "wrist", "by": (.1, 0, 0)}},
                        1.8: {"right hand": {"at": (.05, -.34, 1.35), "nod": .6}}}))
    s.wait(.2)
    rows = values(s, tmp_path, pld_ir)
    at = np.array([[float.fromhex(v) for v in r["page"]["world"]] for r in rows]).reshape(-1, 4, 4)
    left = spots(rows, girl, "left hand")
    assert np.allclose(at[-1, 3, :3], (.05, -.34, 1.35), atol=2e-3)
    assert np.arctan2(at[-1, 1, 2], at[-1, 1, 1]) == pytest.approx(-.6, abs=.01)  # its further edge up, toward her
    off = np.abs(left[24:] - at[24:, 3, :3] - (.1, 0, 0)).max(1)
    assert off.max() < 14e-3, off.round(4)


def test_a_hand_lies_on_the_side_of_a_thing_that_its_palm_looks_at(file):
    girl = P.Figure(file, alive=0)
    box = P.Box(.1, .1, .3).move_to((-.2, -.3, 1.1))
    by = lambda **how: girl.act({0: {"right hand": {"at": box, "palm": "down", "fingers": "forward", "flat": 1, **how}}}, alive=0).state([.1]).matrix("rightHand")[0, :3, 3]  # noqa: E731
    assert np.allclose(by() - by(by=(0, 0, 0)), (0, 0, .15), atol=1e-6)


def test_a_hand_closes_as_far_as_what_it_takes_is_thick(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    thin, thick = P.Cylinder(radius=.008, height=.3).move_to((-.2, -.35, 1.2)), P.Cylinder(radius=.03, height=.3).move_to((-.5, -.2, 1.2))
    s.add(girl, thin, thick)
    fingers = lambda: _closed(girl)  # noqa: E731
    how = {"palm": "in", "fingers": "forward"}
    s.play(P.Act(girl, {.8: {"right hand": {"at": thin, "holds": thin, **how}}}))
    round_thin = fingers()
    s.play(P.Act(girl, {.5: {"right hand": {"at": "right side", "holds": None}}}))
    assert not np.any(np.abs(fingers()) > 1e-9) and now([current_value(girl._value(("right hand", ("drawing", "relaxed"))))], "it")[0] == 1.0
    s.play(P.Act(girl, {.8: {"right hand": {"at": thick, "holds": thick, **how}}}))
    round_thick = fingers()
    assert all(0 < b < a <= 1 for a, b in zip(round_thin, round_thick)), (round_thin, round_thick)
    s.play(P.Act(girl, {.5: {"right hand": {"holds": thick, "at": thick, "open": 1}}}))  # as a pose says itself
    assert not np.any(np.abs(fingers()) > 1e-9)


def _closed(girl, hand="right hand"):
    """How far its fingers are bent round a thing, all joints of each together, 1 as in a fist."""
    F = ("index", "middle", "ring", "pinky")
    return now([[current_value(girl._value((hand, ("joint", f, k)))) for k in range(3)] for f in F], "a joint").sum(1) / [sum(HANDS["fist"][f]) for f in F]


@pytest.mark.parametrize("who", ["its other hand", "another in the same play", "another, first in it", "another in a later play"])
def test_a_hand_opens_when_another_has_taken_the_thing(file, who):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1)).shift((0, -.7, 0))
    cup = P.Cylinder(radius=.03, height=.12).move_to((0, -.35, 1.2))
    s.add(girl, boy, cup)
    s.play(P.Act(girl, {.8: {"right hand": {"at": cup, "holds": cup}}}))
    assert min(_closed(girl)) > .1
    s.play(P.Act(girl, {.5: {"right hand": {"at": (0, -.35, 1.25), "holds": cup}}}))
    assert min(_closed(girl)) > .1
    takes = {.8: {"left hand": {"at": cup, "holds": cup}}}
    if who == "its other hand":
        s.play(P.Act(girl, {**takes, 1.6: {"jawOpen": .2}}))
    elif who == "another in a later play":
        s.play(P.Act(boy, takes))
        s.play(P.Act(girl, {.6: {"jawOpen": .2}}))
    else:
        acts = [P.Act(boy, {**takes, 1.6: {}}), P.Act(girl, {.3: {"jawOpen": .2}, 1.6: {"jawOpen": .1}})]
        s.play(*(acts if who.endswith("in it") else acts[::-1]))
    assert not np.any(np.abs(_closed(girl)) > 1e-9) and min(_closed(girl if who == "its other hand" else boy, "left hand")) > .1


def test_fingers_on_a_thing_lie_still_and_let_go_in_a_later_act(file, pld_ir, tmp_path):  # noqa: F811
    """Alive as it is: only fingers that hold nothing are restless."""
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    cup = P.Cylinder(radius=.03, height=.12).move_to((-.2, -.35, 1.2))
    s.add(girl, cup)
    girl["rightMiddleDistal"], girl["rightHand"]
    s.play(P.Act(girl, {.8: {"right hand": {"at": cup, "holds": cup}}, 3.0: {"brows": {"up": .1}}}))
    assert girl._starts([])["right hand", ("fitted",)] == 1
    s.play(P.Act(girl, {.8: {"right hand": {"at": "right side", "holds": None}}}))
    assert girl._starts([])["right hand", ("fitted",)] == 0 and np.allclose(_closed(girl), 0)
    rows = values(s, tmp_path, pld_ir)
    far = np.linalg.norm(spots(rows, girl, "rightMiddleDistal") - spots(rows, girl, "rightHand"), axis=1)
    assert np.ptp(far[int(1.3 * FPS):int(2.9 * FPS)]) < 1e-6


def test_eyes_that_are_told_to_go_alone_leave_the_head_as_far_round_as_it_was(file):
    girl = P.Figure(file, alive=0)
    s = P.Scene(fps=FPS)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"gaze": {"at": (2, -1, 1.5), "head": .5}}, 2.5: {"brows": {"up": .1}}}))
    before = girl._part_now("head"), girl._bone_now("head")
    girl.set_pose({"gaze": {"at": (1.5, -2, 1.4), "head": "still"}})
    assert np.allclose(girl._bone_now("head"), before[1], atol=1e-6)


def test_a_look_from_an_acts_first_moment_on_is_all_there_is(file):
    """What it looked at before is over, or the head is drawn to both: seen as one who walked past what it had looked at in an act before threw its head round."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"gaze": (1, -2, 1)}, 1.5: {"gaze": (2, -2, 1)}}))
    for look in ({"at": (2, -2, 1), "head": .7}, {"at": (-3, -2, .5), "body": "still"}, (0, -2, 1)):
        s.play(P.Act(girl, {0: {"gaze": look}, 1: {"brows": {"up": .1}}}))
        there = {which: [v for k, v in girl._starts([])._says.items() if k[0] == "gaze" and isinstance(k[1], tuple) and k[1][0] == which and abs(v) > 1e-9] for which in ("eyes", "head", "body")}
        assert all(v == pytest.approx([1.0]) for v in there.values()), (look, there)


@pytest.mark.parametrize("beside", ["walk", "walks", "shift", "none"])
def test_an_act_beside_a_walk_that_sets_out_later_is_known_after_the_play(file, beside):
    """What moves the whole figure has nothing of its pose: the next act goes on from where this one left it."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    moves = {"walk": lambda: [P.Walk(girl, by=.6).at(.35)], "walks": lambda: [P.Walk(girl, by=.6), P.Walk(girl, by=.6).at(.5)], "shift": lambda: [girl.animate.shift((1, 0, 0)).at(.35)], "none": list}[beside]()
    s.play(*moves, P.Act(girl, {.5: {"head": {"turn": .4}, "gaze": (1, -2, 1)}}))
    assert girl.get_pose()["head", "turn"] == pytest.approx(.4)
    s.play(P.Act(girl, {.5: {"head": {"nod": .2}}}))
    assert girl.get_pose()["head", "turn"] == pytest.approx(.4) and girl.get_pose()["head", "nod"] == pytest.approx(.2)


def test_a_sheet_of_a_figure_in_a_scene_looks_at_things_where_they_are(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0).shift((1, 0, 0))
    ball = P.Sphere(radius=.05).move_to((3, -2, 1.4))
    s.add(girl, ball)
    at_it, there, ahead = (girl.sheet({"a": {"gaze": g}}, size=64) for g in (ball, (3, -2, 1.4), None))
    assert np.array_equal(at_it, there) and not np.array_equal(at_it, ahead)


def test_a_sheet_has_things_and_points_where_a_figure_stands_has_them(file, monkeypatch):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0).scale(2).shift((1, 0, 0))
    A, b = girl._stands_at()
    here = np.linalg.solve(A, np.array([3, -2, 1.4]) - b)
    ball = P.Box(.1, .2, .3).move_to((3, -2, 1.4))
    s.add(girl, ball)
    got = []
    monkeypatch.setattr(type(girl.plain), "sheet", lambda self, says=None, **how: got.append(says["a"]))
    for g in (ball, (3, -2, 1.4)):
        girl.sheet({"a": {"gaze": g, "right hand": {"at": g}}})
    for pose in got:
        goals = [pose["gaze", "at"][0], *(w[1] for n, w in pose if isinstance(w, tuple) and w[0] == "on")]
        assert len(goals) == 2 and all(np.allclose(g.at, here) for g in goals)
    assert [v for (n, w), v in got[0].items() if isinstance(w, tuple) and w[0] == "half"] == pytest.approx([.025, .05, .075], abs=1e-6)


def test_a_first_look_with_a_still_body_leaves_the_trunk_ahead(file, pld_ir, tmp_path):  # noqa: F811
    """In the scene as in the plain act, and whatever it looks at later."""
    act, chests = {0: {"gaze": {"at": (3, .8, 1.5), "body": "still"}}, 1.5: {"brows": {"up": .1}}}, []
    for k, later in enumerate(({}, {2.5: {"gaze": (0, -3, 1.5)}})):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0, loose=False)
        s.add(girl)
        girl["chest"]
        s.play(P.Act(girl, act | later))
        (tmp_path / str(k)).mkdir()
        chests.append([float.fromhex(v) for v in values(s, tmp_path / str(k), pld_ir)[FPS]["at chest"]["properties"]["rotation"]])
    bone, M = girl._goes_with("chest")
    want = girl.act(act, alive=0).state([1.0]).matrix(bone)[0] @ M[0]
    x, y, z, w = chests[0]
    assert np.allclose(chests[0], chests[1], atol=1e-6) and np.allclose(want[:2, 0], (1 - 2 * (y * y + z * z), 2 * (x * y + z * w)), atol=1e-6)
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    before = girl._bone_now("chest")
    girl.set_pose(act[0])
    assert np.allclose(girl._bone_now("chest")[0, :3, :3], before[0, :3, :3], atol=1e-6)


def test_a_walk_beside_an_act_begins_from_its_feet_as_they_are_then(file):
    """Whichever of the two is named first: not from where the act will have turned them by its end."""
    behind, still = {"gaze": {"at": (.3, 3, 1.4), "head": 1.0}}, {"brows": {"up": .1}}
    for poses, there in (({.5: still, 3.0: behind}, False), ({.5: behind, 3.0: still}, True), ({.5: behind}, True)):
        lies = []
        for act_first in (True, False):
            s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
            s.add(girl)
            s.wait(1)
            act, walk = P.Act(girl, poses), P.Walk(girl, by=1.0).at(2.5)
            s.play(*((act, walk) if act_first else (walk, act)))
            lies.append(walk._lies)
            assert girl._feet_now()  # and after the play they are as the act leaves them
        assert lies[0] == lies[1] and bool(lies[0]) == there


def test_a_pose_is_unknown_whatever_else_is_of_the_figure(file):
    acts = lambda f: [P.Act(f, {.5: {"head": {"turn": .4}}}), P.Act(f, {.5: {"head": {"turn": -.4}}}).at(.2)]  # noqa: E731
    walks = lambda f: [P.Walk(f, by=.6), P.Walk(f, by=.6).at(.2)]  # noqa: E731
    for leaves, known in ((lambda f: walks(f) + acts(f), False), (lambda f: acts(f) + walks(f), False), (walks, True)):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        s.add(girl)
        s.play(*leaves(girl))
        if known:
            girl.get_pose()
        else:
            with pytest.raises(Exception, match="isn't known at this line"):
                girl.get_pose()


def test_an_act_says_in_which_pose_a_word_is_wrong(file):
    with pytest.raises(ValueError) as e:
        P.Act(P.Figure(file), {0: {}, 2.5: {"hips": {"up": 1}}})
    assert "at 2.5" in e.value.__notes__[0]


def test_two_acts_of_one_part_at_once_leave_it_unknown_and_say_so(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"head": {"turn": .4}}}), P.Act(girl, {.5: {"head": {"turn": -.4}}}).at(.2))
    with pytest.raises(Exception, match="nothing says that one is over before the other starts"):
        s.play(P.Act(girl, {.5: {"head": {"nod": .2}}}))


def test_a_body_stays_as_an_act_before_left_it_where_a_look_is_to_leave_it(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    girl["chest"]
    far, near = {"at": (3, .8, 1.5), "head": .9}, {"at": (0, -3, 1.5), "body": "still"}
    s.play(P.Act(girl, {.4: {"gaze": far}, 2.0: {"brows": {"up": .1}}}))
    came = girl._bone_now("chest")
    s.play(P.Act(girl, {.5: {"gaze": near}, 2.0: {"brows": {"up": .2}}}))
    here = girl._bone_now("chest")
    assert np.allclose(came, here, atol=.08)
    s.play(P.Act(girl, {.5: {"gaze": (0, -3, 1.4)}, 2.5: {"brows": {"up": .1}}}))
    assert np.linalg.norm(here[:3, 0] - girl._bone_now("chest")[:3, 0]) > .3
    rows = spots(values(s, tmp_path, pld_ir), girl, "chest")
    assert np.linalg.norm(np.diff(rows, axis=0), axis=1).max() < .06  # nothing jumps from act to act


def test_a_hand_said_again_to_hold_stays_closed_and_lets_go_when_that_is_said(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    cup = P.Cylinder(radius=.03, height=.12).move_to((-.2, -.35, 1.2))
    s.add(girl, cup)
    girl["rightMiddleDistal"], girl["rightHand"]
    s.play(P.Act(girl, {.8: {"right hand": {"at": cup, "holds": cup}}, 1.6: {"right hand": {"at": (-.2, -.3, 1.3), "holds": cup}}, 2.4: {"right hand": None}, 3.2: {"right hand": {"holds": None}}}))
    s.wait(.5)
    assert np.allclose(_closed(girl), 0)
    rows = values(s, tmp_path, pld_ir)
    far = np.linalg.norm(spots(rows, girl, "rightMiddleDistal") - spots(rows, girl, "rightHand"), axis=1)
    held = far[int(1.3 * FPS):int(2.5 * FPS)]
    assert np.ptp(held) < 1e-6 and far[-1] == pytest.approx(far[0], abs=1e-6) and abs(far[0] - held[0]) > .001


def test_a_hand_closes_on_what_comes_to_it(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    ball = P.Sphere(radius=.03).move_to((-3, -3, 1.2))
    s.add(girl, ball)
    s.play(P.Act(girl, {.9: {"right hand": {"at": (-.2, -.35, 1.2), "palm": "up", "holds": ball}}}), ball.animate.move_to((-.2, -.35, 1.2)))
    assert min(_closed(girl)) > .1


def test_a_look_behind_goes_on_by_its_way_in_the_next_play(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, ball = P.Scene(fps=60), P.Figure(file, alive=0), P.Sphere(radius=.03).move_to((-1, 2.5, 1.5))
    s.add(girl, ball)
    for at in ({"at": (.1, 3, 1.5), "head": .9}, {"at": (0, -3, 1.5), "head": .9}, {"at": ball, "head": .9}, (0, -3, 1.5)):
        s.play(act := P.Act(girl, {.5: {"gaze": at}}))
        s.wait(act._whole - act.seconds)  # until it has come round
    ball.move_to((1, 2.5, 1.5))
    s.play(P.Act(girl, {.5: {"gaze": {"at": ball, "head": .9}}}))
    s.wait(1)
    side = now([current_value(v) for (n, w), v in girl._said.items() if n == "gaze" and w[0] == "round"], "a side")
    assert sorted(side) == [1, 1]
    girl.set_pose({"gaze": {"at": (-.1, 3, 1.5), "head": 1}})
    s.wait(.2)
    girl["head"], girl["chest"]
    rows = values(s, tmp_path, pld_ir)
    q = np.array([[float.fromhex(v) for v in r["at chest"]["properties"]["rotation"]] for r in rows])[:-15]
    yaw = np.unwrap(2 * np.arctan2(q[:, 2], q[:, 3]))
    assert np.abs(np.diff(yaw)).max() < .12 and yaw.max() > .5 and yaw.min() < -.5


def test_who_looks_behind_again_before_it_has_come_round_keeps_to_that_side(file, pld_ir, tmp_path):  # noqa: F811
    """An act is over with its last pose, and the head comes round after that: the next act has it look back at what it is still half turned to, which has gone over to its other side by then."""
    s, girl, ball = P.Scene(fps=60), P.Figure(file, alive=0), P.Sphere(radius=.03).move_to((-.15, 3, 1.5))
    s.add(girl, ball)
    s.play(P.Act(girl, {.5: {"gaze": {"at": ball, "head": .9}}}))
    s.wait(2)
    s.play(P.Act(girl, {.5: {"gaze": (0, -3, 1.5)}}))
    ball.move_to((.15, 3, 1.5))
    s.play(P.Act(girl, {.5: {"gaze": {"at": ball, "head": .9}}}))
    s.wait(2)
    girl["chest"], girl["head"]
    q = np.array([[float.fromhex(v) for v in r["at chest"]["properties"]["rotation"]] for r in values(s, tmp_path, pld_ir)])
    yaw = np.unwrap(2 * np.arctan2(q[:, 2], q[:, 3]))
    assert np.abs(yaw).max() > 1 and yaw.min() * yaw.max() > -.05, "to one side and back to it"
    assert np.abs(np.diff(yaw)).max() < .25, "and nowhere at once"  # as fast as it turns; round by the other side it would be .6


def test_who_looks_at_one_that_squats_and_looks_back_looks_down_with_it(file):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1)).shift((0, -2, 0))
    s.add(girl, boy)
    s.play(P.Act(girl, {.5: {"gaze": boy["head"]}}), P.Act(boy, {.5: {"gaze": girl["head"]}}))
    s.play(P.Act(girl, {1.2: {"right hand": {"at": (-.15, -.4, .1)}}}), run_time=1.5)
    goal = next(g for g in stage._goals(boy._said) if isinstance(g.at, stage.Follows))
    assert np.linalg.norm(np.asarray(boy._goal_now(goal, {})) - girl["head"].get_center()) < .12
    s.play(P.Act(girl, {1: {"right hand": {"at": boy["left hand"]}}}))  # her hand goes by where he is turned, and he looks at where she is without
    assert np.isfinite(np.asarray(boy._goal_now(goal, {}))).all()


def test_what_is_held_is_a_thing_of_the_scene(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    a, b = P.Sphere(radius=.03).move_to((-.2, -.3, 1)), P.Sphere(radius=.03)
    whole = P.Group(a, b).shift((0, 0, .1))
    s.add(girl, whole)
    s.play(P.Act(girl, {.5: {"right hand": {"at": a, "holds": a}}, 1: {"right hand": {"at": "chin" if "chin" in girl.plain.own_places else (0, -.3, 1.3)}}}))
    s.to_wire()
    with pytest.raises(ValueError, match="a thing of the scene, or None"):
        girl.pose({"right hand": {"holds": "cup"}})


def test_a_program_is_made_once_for_what_is_said(file, monkeypatch, tmp_path):
    monkeypatch.setenv("PALLADION_CACHE_DIR", str(tmp_path))
    from palladion import results

    monkeypatch.setattr(results, "_stores", {})
    made = []
    real = stage.record.Recording
    monkeypatch.setattr(stage.record, "Recording", lambda *a, **k: made.append(1) or real(*a, **k))

    def film(much, at):
        s, girl = P.Scene(fps=FPS), P.Figure(file)
        s.add(girl)
        s.play(P.Act(girl, {.5: {"jawOpen": much, "gaze": at}}))
        s.to_wire()
        return girl.rig.program

    assert film(.5, (0, -1, 1.5)) == film(.3, (.4, -2, 1)) and len(made) == 1  # an edit of how much or where is no other program
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    s.add(girl.set_pose({"head": {"turn": .1}}))
    s.to_wire()
    assert len(made) == 2


def test_what_hangs_comes_after_and_stands_still_again(file, pld_ir, tmp_path):  # noqa: F811
    """A head that hangs from its neck: as the figure goes aside it stays behind, swings past as that stops, and comes to rest where it hung."""
    d = tmp_path / "small"
    shutil.copytree(file, d)
    card = next(d.glob("*.card.toml"))
    head = P.Figure(file).plain.card.body["head"][-1][0]
    card.write_text(card.read_text() + f'\n[hangs]\nbell = {{ bones = ["{head}"], gives = [0.2], falls = 0.0, swings = [2.0, 0.3] }}\n')

    def film(**how):
        s, girl = P.Scene(fps=FPS), P.Figure(str(d), alive=0, **how)
        s.add(girl)
        s.wait(.2)
        s.play(girl.animate.shift((.03, 0, 0)), run_time=.5)
        s.wait(3)
        rows = values(s, tmp_path, pld_ir)
        turn = [[float.fromhex(v) for v in r["at swung"]["properties"]["rotation"]] for r in rows]
        return 2 * np.array(turn)[:, 2]  # its bone lies along y: above 0 it is thrown to its right, away from where it goes

    def leans(**how):
        real = P.Figure.__init__

        def begins(self, *a, **k):
            real(self, *a, **k)
            self._part(head).node.key = "at swung"

        with pytest.MonkeyPatch.context() as m:
            m.setattr(P.Figure, "__init__", begins)
            return film(**how)

    a = leans()
    assert np.abs(a[:5]).max() < 1e-6 and a.max() > .3 and a.min() < -.1 and a.argmax() < a.argmin() and np.abs(a[-1]) < 2e-3
    assert np.abs(leans(loose={"bell": None})).max() < 1e-6
    assert np.abs(leans(loose={"bell": P.Spring(8, .6)})).max() < .5 * np.abs(a).max()
    with pytest.raises(KeyError, match="bell"):
        P.Figure(str(d), loose={"tail": P.Spring()})


def world(rows, name) -> np.ndarray:
    return np.array([[float.fromhex(v) for v in r[name]["world"]] for r in rows]).reshape(-1, 4, 4)


def test_an_arm_that_hangs_comes_after_a_body_that_turns(file, pld_ir, tmp_path):  # noqa: F811
    """It sets out later than the shoulders, goes past where it hangs and comes to rest there; one whose hand is on something stays with that, and `loose=False` holds them still."""
    got = {}
    for loose in (None, False):
        s, girl = P.Scene(fps=60), P.Figure(file, alive=0, loose=loose)
        s.add(girl)
        girl["left hand"], girl["right hand"]
        s.play(P.Act(girl, {(.2, .7): {"chest": {"turn": .9}}, .15: {"right hand": {"at": (-.2, -.4, 1.1)}}}))
        s.wait(2.5)
        (to := tmp_path / str(loose)).mkdir()
        r = values(s, to, pld_ir)
        got[loose] = {h: np.array([[float.fromhex(v) for v in x[f"at {h} hand"]["world"][12:15]] for x in r]) for h in ("left", "right")}
    off = got[None]["left"] - got[False]["left"]
    way = got[False]["left"][-1] - got[False]["left"][0]
    along = off @ way / np.linalg.norm(way)
    assert along.min() < -.03 and along[np.argmin(along):].max() > .008 and np.abs(off[-1]).max() < 5e-3
    assert np.allclose(got[None]["right"][60:], got[False]["right"][60:], atol=1e-4)


def test_what_is_taken_on_its_way_or_by_one_who_turns_never_jumps(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -1.15, 0))
    ball, cup = P.Sphere(radius=.03, key="ball").move_to((-.2, -.8, 1.3)), P.Box(.04, .04, .08, key="cup").move_to((.2, -.3, 1.15))
    s.add(girl, boy, ball, cup)
    s.play(P.Act(girl, {.8: {"right hand": {"at": ball, "with": "wrist", "holds": ball}}, 1.6: {"right hand": {"at": (-.2, -.4, 1.35)}}}), ball.animate(run_time=.8).shift((0, .45, -.15)))
    s.play(P.Act(girl, {.6: {"left hand": {"at": cup, "with": "wrist", "holds": cup}}}), girl.animate(run_time=1).rotate(.5, axis=(0, 0, 1), about_point=(0, 0, 0)))
    s.play(P.Act(girl, {.8: {"right hand": {"at": (-.2, -.58, 1.2)}}}))  # as far as the arm goes, and the body after it
    s.play(P.Act(boy, {.6: {"right hand": {"at": ball, "with": "wrist", "holds": ball}}}))
    s.play(P.Act(boy, {.5: {"right hand": {"at": (-.2, -.75, 1.3)}}}))
    rows = values(s, tmp_path, pld_ir)
    ball, cup = world(rows, "ball"), world(rows, "cup")
    bends = np.linalg.norm(np.diff(ball[:, 3, :3], 2, axis=0), axis=1)
    assert bends.max() < .035, (np.flatnonzero(bends > .02), bends[bends > .02], ball[70:85, 3, :3].round(3).tolist())
    assert np.linalg.norm(np.diff(cup[:, 3, :3], axis=0), axis=1).max() < .03 and np.abs(np.diff(cup[:, :3, :3], axis=0)).max() < .06
    assert np.allclose(ball[round(1.8 * FPS), 3, :3], (-.2, -.4, 1.35), atol=.01) and np.linalg.norm(cup[-1, 3, :3] - (.2, -.3, 1.15)) < .02


def test_what_is_held_far_out_is_where_the_script_reads_it(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    cup = P.Box(.04, .04, .08, key="cup").move_to((-.2, -.35, 1.15))
    s.add(girl, cup)
    s.play(P.Act(girl, {.6: {"right hand": {"at": cup, "with": "wrist", "holds": cup}, "gaze": cup}, 1.4: {"right hand": {"at": (-.2, -.6, 1.2)}}}))  # chest and shoulder go after it
    read = cup.get_center()
    s.wait(.1)
    assert np.allclose(read, world(values(s, tmp_path, pld_ir), "cup")[-1, 3, :3], atol=2e-3)


def test_a_line_after_two_look_at_each_other(file):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((.4, -1, 0))
    s.add(girl, boy)
    s.play(P.Act(girl, {.5: {"gaze": boy["head"]}}), P.Act(boy, {.5: {"gaze": girl["head"]}}))
    assert np.isfinite(girl["head"].get_center()).all()
    s.play(P.Act(girl, {.5: {"gaze": (0, -1, 1)}}))
    s.to_wire()


def test_a_figure_without_eyes_or_stretched_says_what_it_cannot(file, tmp_path):
    d = tmp_path / "small"
    shutil.copytree(file, d)
    card = next(d.glob("*.card.toml"))
    text = card.read_text()
    a, b = text.index("[eyes]"), text.index("[", text.index("[eyes]") + 6)
    while text[b - 1] != "\n":
        b = text.index("[", b + 1)
    card.write_text(text[:a] + text[b:])
    s, girl = P.Scene(fps=FPS), P.Figure(str(d))
    s.add(girl)
    s.play(P.Act(girl, {.5: {"head": {"turn": .3}}}))
    s.to_wire()
    with pytest.raises(ValueError, match="no eyes"):
        P.Act(girl, {.5: {"gaze": (0, -1, 1)}})
    s, girl, cup = P.Scene(fps=FPS), P.Figure(file), P.Sphere(radius=.03).move_to((-.2, -.35, 1.15))
    girl.stretch(1.2, 2)
    s.add(girl, cup)
    with pytest.raises(NotImplementedError, match="stretched"):
        s.play(P.Act(girl, {.5: {"right hand": {"at": cup, "holds": cup}}}))
    with pytest.raises(TypeError, match="loose"):
        P.Figure(file, loose=True)


def test_a_creatures_limbs_are_the_plain_ones_in_a_scene(file, pld_ir, tmp_path):  # noqa: F811
    d = tmp_path / "small"
    shutil.copytree(file, d)
    card = next(d.glob("*.card.toml"))
    text = card.read_text()
    a, b = text.index("[body]"), text.index("[eyes]")
    card.write_text(text[:a].replace("[body]", "") + """[body]
hips = "hips"
chest = "chest"
head = [["neck", 0.3], ["head", 0.7]]
[limbs]
"* hoof" = { bones = ["*UpperLeg", "*LowerLeg", "*Foot"], stands = true, bends = "forward" }
"* feeler" = { bones = ["*Shoulder", "*UpperArm", "*LowerArm", "*Hand"], bends = "back" }

""" + text[b:text.index("[stands]")] + text[text.index("[face]"):])
    s, it = P.Scene(fps=FPS), P.Figure(str(d), alive=0)
    ball = P.Sphere(radius=.05).move_to((.35, -.4, 1.4))
    it["left feeler"], it["right hoof"]  # asked for, so that their places are in the picture's numbers
    s.add(it, ball)
    s.play(P.Act(it, {.5: {"left feeler": {"at": ball}, "hips": {"shift": (0, 0, -.15)}, "right hoof": {"at": (-.2, -.2, .1), "nod": .3}}}))
    s.play(ball.animate.shift((0, .1, .1)), run_time=.5)
    s.play(P.Act(it, {.4: {"left feeler": {"at": (.3, -.3, 1.2), "holds": ball}}}))
    rows = values(s, tmp_path, pld_ir)
    ends = np.array([[float.fromhex(v) for v in r["at left feeler"]["properties"]["translation"]] for r in rows])
    where = {t: it.plain._goes(it.plain.state({"left feeler": {"at": p}, "hips": {"shift": (0, 0, -.15)}}), "leftHand", it.plain.chains["left feeler"].end)[0] for t, p in ((-1, (.3, -.3, 1.2)),)}
    assert np.allclose(ends[-1], where[-1], atol=1e-5)
    middle = np.array([.35, -.3, 1.5])
    assert np.allclose(np.linalg.norm(ends[int(FPS)] - middle), .05, atol=2e-3)  # on the side of the ball that it comes from
    hoof = np.array([[float.fromhex(v) for v in r["at right hoof"]["properties"]["translation"]] for r in rows])
    assert np.allclose(hoof[-1], (-.2, -.2, .1 + it.plain.rig.bones["rightFoot"]["rest"][2, 3]), atol=1e-5)


@pytest.mark.parametrize("order", ["giver first", "taker first"])
@pytest.mark.parametrize("group", [False, True])
def test_two_hand_a_thing_over_in_one_play_and_back(file, pld_ir, tmp_path, order, group):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -.9, 0))
    cup = P.Box(.04, .04, .08, key="cup").move_to((-.2, -.35, 1.15))
    thing = P.Group(cup, P.Sphere(radius=.01).move_to((-.2, -.35, 1.2))) if group else cup
    s.add(girl, boy, thing)
    off = np.asarray(cup.get_center()) - thing.get_center()
    held = (-.2, -.45, 1.35)
    gives = P.Act(girl, {.6: {"right hand": {"at": thing, "with": "wrist", "holds": thing}}, 1.2: {"right hand": {"at": held}}, 2.6: {"right hand": {"at": "right side"}}})  # who gives it goes once the other has it
    takes = P.Act(boy, {1.8: {"right hand": {"at": thing, "with": "wrist", "by": (0, .02, 0), "holds": thing}}, 2.6: {"right hand": {"at": (-.25, -.5, 1.25)}}})
    s.play(*(gives, takes)[::1 if order == "giver first" else -1])
    assert np.allclose(thing.get_center(), (-.25, -.5, 1.25), atol=5e-3)
    s.play(P.Act(girl, {.8: {"right hand": {"at": thing, "with": "wrist", "holds": thing}}, 1.6: {"right hand": {"at": (-.1, -.4, 1.3)}}}), P.Act(boy, {1.6: {"right hand": {"at": "right side"}}}))
    s.wait(.2)
    assert np.allclose(thing.get_center(), (-.1, -.4, 1.3), atol=5e-3)
    at = np.array([[float.fromhex(v) for v in r["cup"]["world"][12:15]] for r in values(s, tmp_path, pld_ir)]) - off
    gone = np.linalg.norm(np.diff(at, axis=0), axis=1)
    assert gone.max() < .12, np.flatnonzero(gone > .12)
    assert np.allclose(at[round(1.6 * FPS)], held, atol=5e-3) and np.allclose(at[round(2.65 * FPS)], (-.25, -.5, 1.25), atol=1e-2)
    assert np.allclose(at[-1], (-.1, -.4, 1.3), atol=1e-2)


def test_a_look_may_go_beside_a_thing_and_two_sit_on_one_bench(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.shift((.6, 0, 0))
    bench = P.Box(2, .4, .04).move_to((.1, 0, .43))
    s.add(girl, boy, bench)
    s.play(P.Act(girl, {.5: {"gaze": {"at": boy["head"], "by": (0, -.5, 0), "head": 1}, "blink": False, "hips": {"at": bench}}}), P.Act(boy, {.5: {"gaze": {"at": girl["head"], "by": (0, -.5, 0), "head": 1}, "hips": {"at": bench}}}))
    a, b = girl["hips"].get_center(), boy["hips"].get_center()
    assert np.allclose(b - a, (.6, 0, 0), atol=1e-6) and a[2] < .7  # each where it stood before the bench
    turn = girl._bone_now("head")[0, :3, :3] @ girl.plain.rig.bones["head"]["back"][:3, :3]
    assert 35 < np.degrees(np.arctan2(turn[1, 0], turn[0, 0])) < 60  # and not in profile
    s.wait(.1)
    s.to_wire()
    with pytest.raises(ValueError, match="no \"gaze\""):
        girl.pose({"blink": False})
    with pytest.raises(ValueError, match="so say what it looks `at`"):
        girl.pose({"gaze": {"by": (0, 0, 1)}})


def _two(file):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -.9, 0))
    cup = P.Box(.04, .04, .08, key="cup").move_to((-.2, -.35, 1.15))
    s.add(girl, boy, cup)
    return s, girl, boy, cup


def _cup(s, tmp_path, pld_ir):
    return np.array([[float.fromhex(v) for v in r["cup"]["world"][12:15]] for r in values(s, tmp_path, pld_ir)])


HAS = {"with": "wrist"}


@pytest.mark.parametrize("how", ["made before", "one after the other", "lagged", "lagged, the later first"])
def test_who_takes_it_later_has_it_however_the_acts_are_written(file, pld_ir, tmp_path, how):  # noqa: F811
    s, girl, boy, cup = _two(file)
    late = how.startswith("lagged")
    a = P.Act(girl, {1.0: {"right hand": {"at": cup, "holds": cup} | HAS}, 1.6: {"right hand": {"at": (-.2, -.5, 1.2)}}})
    b = P.Act(boy, {.6: {"right hand": {"at": cup, "holds": cup} | HAS}, 1.4: {"right hand": {"at": (-.3, -.6, 1.4)}}})
    if how == "made before":
        s.play(a)
        s.play(b)
    elif not late:
        s.play(P.Succession(a, b))
    elif how == "lagged":
        s.play(P.LaggedStart(a, b, lag_ratio=1.0 - 1e-3))
    else:
        s.play(P.Sequential(P.Wait(1.7), b), a)
    assert np.allclose(cup.get_center(), (-.3, -.6, 1.4), atol=5e-3)
    s.wait(.3)
    at = _cup(s, tmp_path, pld_ir)
    assert np.allclose(at[-1], (-.3, -.6, 1.4), atol=1e-2)
    assert np.linalg.norm(np.diff(at, axis=0), axis=1).max() < .12


def test_what_it_has_before_the_film_begins_is_in_its_hand(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, cup = _two(file)
    girl.set_pose({"right hand": {"at": cup, "holds": cup} | HAS})
    girl.set_pose({"right hand": {"at": (-.2, -.45, 1.35)}})
    s.wait(.3)
    s.play(P.Act(girl, {.6: {"right hand": {"at": (-.1, -.4, 1.2)}}}))
    s.wait(.1)
    at = _cup(s, tmp_path, pld_ir)
    assert np.allclose(at[:5], (-.2, -.45, 1.35), atol=2e-3) and np.allclose(at[-1], (-.1, -.4, 1.2), atol=2e-3)


@pytest.mark.parametrize("order", [1, -1])
def test_who_had_it_since_an_earlier_play_moves_it_and_another_takes_it(file, pld_ir, tmp_path, order):  # noqa: F811
    """The script reads it where the film has it, and the hand that gave it is held as if it never had."""
    s, girl, boy, cup = _two(file)
    aside = {"right hand": {"at": "right side"}}
    girl.set_pose(aside)
    free = girl._bone_now("right hand")[0]
    s.play(P.Act(girl, {.6: {"right hand": {"at": cup, "holds": cup} | HAS}}))
    s.play(*[P.Act(girl, {.6: {"right hand": {"at": (-.2, -.5, 1.3)}}, 2.2: aside}), P.Act(boy, {1.4: {"right hand": {"at": cup, "holds": cup} | HAS}})][::order])
    assert np.allclose(cup.get_center(), (-.2, -.5, 1.3), atol=5e-3)
    assert np.allclose(girl._bone_now("right hand")[0], free, atol=1e-2)
    s.wait(.2)
    assert np.allclose(_cup(s, tmp_path, pld_ir)[-1], (-.2, -.5, 1.3), atol=1e-2)


def test_a_group_goes_as_a_whole_or_member_by_member(file):
    s, girl, boy, cup = _two(file)
    pen = P.Sphere(radius=.01).move_to((-.2, -.3, 1.15))
    tray = P.Group(cup, pen)
    s.add(pen)
    act = lambda what: s.play(P.Act(girl, {.6: {"right hand": {"at": what, "holds": what} | HAS}, 1: {"right hand": {"holds": None}}}))  # noqa: E731
    act(tray)
    with pytest.raises(NotImplementedError, match="takes as a whole"):
        act(pen)
    s, girl, boy, cup = _two(file)
    s.add(pen := P.Sphere(radius=.01).move_to((-.2, -.3, 1.15)))
    act(pen)
    with pytest.raises(NotImplementedError, match="takes it by itself"):
        act(P.Group(cup, pen))


@pytest.mark.parametrize("nod", [0, .8])
@pytest.mark.parametrize("stands", [False, True])
def test_a_limb_puts_what_it_holds_where_its_pose_says(file, pld_ir, tmp_path, stands, nod):  # noqa: F811
    d = tmp_path / "small"
    shutil.copytree(file, d)
    card = next(d.glob("*.card.toml"))
    card.write_text(card.read_text().split("[body]")[0] + f"""[body]
hips = "hips"
chest = "chest"
[limbs]
feeler = {{ bones = {'["leftUpperLeg", "leftLowerLeg", "leftFoot"]' if stands else '["leftShoulder", "leftUpperArm", "leftLowerArm", "leftHand"]'}, bends = "{'forward' if stands else 'back'}", stands = {str(stands).lower()} }}
""")
    at, to = ((.1, -.2, .1), (.12, -.3, .35)) if stands else ((.35, -.4, 1.4), (.3, -.35, 1.2))
    s, it, ball = P.Scene(fps=FPS), P.Figure(str(d), alive=0), P.Sphere(radius=.1, key="cup").move_to(at)
    s.add(it, ball)
    s.play(P.Act(it, {.5: {"feeler": {"at": ball, "holds": ball}}, 1.2: {"feeler": {"at": to, "nod": nod}}}))
    assert np.allclose(ball.get_center(), to, atol=2e-3)
    s.wait(.2)
    at = _cup(s, tmp_path, pld_ir)
    assert np.allclose(at[-1], to, atol=2e-3)
    assert np.linalg.norm(np.diff(at, axis=0), axis=1).max() < .06


R, L = (lambda at, side=side, **more: {f"{side} hand": {"at": at} | HAS | more} for side in ("right", "left"))  # noqa: E731


def _ends(s, cup, at, tmp_path, pld_ir):
    """The script and the film have it at a place at the end."""
    assert np.allclose(cup.get_center(), at, atol=1e-2)
    s.wait(.2)
    film = _cup(s, tmp_path, pld_ir)
    assert np.allclose(film[-1], at, atol=1e-2), film[-1]
    return film


@pytest.mark.parametrize("order", [1, -1])
def test_one_figures_hands_may_be_two_acts_of_a_play(file, pld_ir, tmp_path, order):  # noqa: F811
    s, girl, boy, cup = _two(file)
    cup.move_to((-.05, -.35, 1.15))
    s.play(*[P.Act(girl, {.6: R(cup, holds=cup), 1.2: R((0, -.4, 1.3))}), P.Act(girl, {2: L(cup, holds=cup), 2.8: L((.15, -.4, 1.2))})][::order])
    film = _ends(s, cup, (.15, -.4, 1.2), tmp_path, pld_ir)
    assert np.allclose(film[round(1.4 * FPS)], (0, -.4, 1.3), atol=1e-2)


def test_an_act_that_is_not_played_takes_nothing(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, cup = _two(file)
    act = P.Act(girl, {.6: R(cup, holds=cup), 1.4: R((-.2, -.5, 1.3)), 2.2: R((-.1, -.5, 1.2), holds=None)})
    P.Act(boy, {1.0: R(cup, holds=cup), 1.8: R((-.3, -.6, 1.4))})
    s.play(act)
    _ends(s, cup, (-.1, -.5, 1.2), tmp_path, pld_ir)


def test_a_hand_may_be_said_again_to_hold_what_it_holds(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, cup = _two(file)
    s.play(P.Act(girl, {.6: R(cup, holds=cup), 1.2: R((-.2, -.5, 1.3), holds=cup), 2: R((0, -.4, 1.2), holds=cup)}))
    before = cup.get_center()
    s.play(P.Act(girl, {.6: R(cup, holds=cup)}))
    _ends(s, cup, before, tmp_path, pld_ir)


@pytest.mark.parametrize("order", [1, -1])
def test_who_takes_it_last_by_words_has_it(file, pld_ir, tmp_path, order):  # noqa: F811
    """Acts whose moments are other items' edges."""
    s, girl, boy, cup = _two(file)
    dot = P.Sphere(radius=.02).move_to((1, 1, 1))
    s.add(dot)
    m = [dot.animate(run_time=.6).shift((.1, 0, 0)) for _ in range(4)]
    acts = [P.Act(girl, {m[0].start + .1: {"head": {"turn": .2}}, m[0].end: R(cup, holds=cup), m[1].end: R((-.2, -.5, 1.2))}), P.Act(boy, {m[2].end: R(cup, holds=cup), m[3].end: R((-.3, -.6, 1.4))})]
    s.play(P.Sequential(*m), *acts[::order])
    s.play(P.Act(boy, {1.0: R((-.3, -.6, 1.3), holds=None), 2.0: {"right hand": {"at": "right side"}}}))
    _ends(s, cup, (-.3, -.6, 1.3), tmp_path, pld_ir)


@pytest.mark.parametrize("plays", [1, 4])
def test_two_trade_two_things(file, pld_ir, tmp_path, plays):  # noqa: F811
    s, girl, boy, cup = _two(file)
    pen = P.Box(.02, .02, .1, key="pen").move_to((.02, -.55, 1.15))
    s.add(pen)
    acts = [P.Act(girl, {.6: R(cup, holds=cup), 1.2: R((-.2, -.5, 1.2), holds=None)}), P.Act(boy, {.8: L(pen, holds=pen), 1.4: L((-.05, -.5, 1.2), holds=None)}),
            P.Act(boy, {.7: R(cup, holds=cup), 1.4: R((-.3, -.6, 1.3))}), P.Act(girl, {.9: L(pen, holds=pen), 1.6: L((.1, -.4, 1.25))})]
    if plays == 1:
        s.play(P.Sequential(P.Parallel(*acts[:2]), P.Parallel(*acts[2:])))
    else:
        for a in acts:
            s.play(a)
    assert np.allclose(pen.get_center(), (.1, -.4, 1.25), atol=1e-2)
    film = _ends(s, cup, (-.3, -.6, 1.3), tmp_path, pld_ir)
    assert np.linalg.norm(np.diff(film, axis=0), axis=1).max() < .12


def test_one_changes_hands_with_two_things(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, cup = _two(file)
    pen = P.Box(.02, .02, .1, key="pen").move_to((.2, -.35, 1.15))
    s.add(pen)
    s.play(P.Act(girl, {.6: R(cup, holds=cup) | L(pen, holds=pen), 1.2: R((-.05, -.4, 1.2), holds=None) | L((.05, -.4, 1.2), holds=None)}))
    s.play(P.Act(girl, {.6: R("right side") | L("left side")}))
    s.play(P.Act(girl, {.8: R(pen, holds=pen), 1.4: R((-.2, -.4, 1.3))}))
    s.play(P.Act(girl, {.8: L(cup, holds=cup), 1.4: L((.2, -.4, 1.3))}))
    assert np.allclose(pen.get_center(), (-.2, -.4, 1.3), atol=1e-2)
    _ends(s, cup, (.2, -.4, 1.3), tmp_path, pld_ir)


def test_hands_keep_off_a_table_of_the_scene(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.shift((1, .2, 0)).rotate(.5, axis=(0, 0, 1))
    A, b = girl._stands_at()
    at = lambda p: tuple(float(v) for v in A @ np.array(p, float) + b)  # noqa: E731
    table = P.Box(1.6, .64, .04).move_to(at((0, -.62, .98)))
    s.add(girl, table)
    girl["right hand"]
    assert girl.keep_off(table) is girl
    s.play(P.Act(girl, {0: {"right hand": {"at": at((-.18, -.16, .84)), "with": "wrist"}}, 1.2: {"right hand": {"at": at((-.2, -.45, 1.03)), "with": "wrist"}}}))
    p = spots(values(s, tmp_path, pld_ir), girl, "right hand") @ A.T + b
    inside = (np.array([.8, .32, .02]) + .03 - np.abs(p - np.array(table.get_center()))).min(1)
    assert inside.max() < .021 and np.linalg.norm(p[-1] - at((-.2, -.45, 1.03))) < .03  # it lies on the table at the end
    with pytest.raises(TypeError, match="keep_off: a thing of the scene"):
        girl.keep_off((1, 2, 3))


def test_a_hand_on_a_thing_stays_with_it_while_one_in_the_air_drifts(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    ball = P.Sphere(radius=.02).move_to((-.2, -.35, 1.45))
    s.add(girl, ball)
    girl["left hand"], girl["right hand"]
    s.play(P.Act(girl, {0: {"right hand": {"at": ball, "with": "wrist", "by": (0, 0, .03)}, "left hand": {"at": (.2, -.35, 1.45), "with": "wrist"}}}), P.Wait(3))
    rows = values(s, tmp_path, pld_ir)
    right, left = (np.ptp(spots(rows, girl, n)[4:], axis=0).max() for n in ("right hand", "left hand"))
    assert right < 1e-4 and left > .003


def test_a_thing_is_taken_from_a_table_carried_and_put_down_as_it_was(file, pld_ir, tmp_path):  # noqa: F811
    """Nothing is told of the table: its hand comes over the edge, its fingers lie on it and close as the thing leaves it, and it opens where it lets go."""
    s, girl, top = P.Scene(fps=FPS), P.Figure(file, alive=0), 1.0
    girl.shift((2, 1, 0)).rotate(.4, axis=(0, 0, 1))
    A, b = girl._stands_at()
    at = lambda x, y, z: tuple(float(v) for v in A @ np.array((x, y, z)) + b)  # noqa: E731
    table = P.Box(3, 3, .04).move_to(at(0, -1.82, top - .02))  # as wide as a room, and she stands before it
    cup = P.Cylinder(radius=.03, height=.1, key="cup").move_to(at(-.2, -.42, top + .05))
    s.add(girl, table, cup)
    fingers = ["rightHand", *(f"right{f}Distal" for f in ("Index", "Middle", "Ring", "Little"))]
    for f in fingers:
        girl[f]
    was = np.array(cup.get_center())
    s.play(P.Act(girl, {.9: {"right hand": {"at": cup, "holds": cup}}, 1.5: {"right hand": {"at": at(-.15, -.4, top + .3)}}, 2.4: {"right hand": {"at": at(-.05, -.45, top + .05), "holds": None}}, 3.3: {"right hand": {"at": "right side"}}}))
    rows = values(s, tmp_path, pld_ir)
    M = np.array([[float.fromhex(v) for v in r["cup"]["world"]] for r in rows]).reshape(-1, 4, 4)
    assert np.allclose(M[-1, 3, :3], at(-.05, -.45, top + .05), atol=2e-3) and np.allclose(M[-1, 2, :3] / np.linalg.norm(M[-1, 2, :3]), (0, 0, 1), atol=.02)  # upright, where it was put
    assert np.allclose(M[:16, 3, :3], was, atol=1e-6) and M[:, 3, 2].min() > top + .045 and M[:, 3, 2].max() > top + .25
    assert np.linalg.norm(np.diff(M[:, 3, :3], axis=0), axis=1).max() < .08
    for f in fingers:
        p = (spots(rows, girl, f) @ A.T + b)[6:]  # her hands stand in it as the act begins
        over = (np.abs(p[:, :2] - np.array(table.get_center())[:2]) < 1.45).all(1)
        assert over.any() and p[over, 2].min() > top - .032, (f, p[over, 2].min())  # where two holds are as good, which is taken goes by the last bit of a sine, and so by the processor
    assert not np.any(np.abs(_closed(girl)) > 1e-9)


def test_a_hand_opens_under_what_a_thing_lies_on_and_closes_as_it_leaves_that(file):
    s, girl, top = P.Scene(fps=FPS), P.Figure(file, alive=0), 1.0
    ball = P.Sphere(radius=.03).move_to((-.2, -.42, top + .03))
    s.add(girl, P.Box(1.6, .7, .04).move_to((0, -.6, top - .02)), ball)
    s.play(P.Act(girl, {.9: {"right hand": {"at": ball, "holds": ball}}}))
    on_it = _closed(girl)
    s.play(P.Act(girl, {.8: {"right hand": {"at": (-.2, -.4, top + .3)}}}))
    in_air = _closed(girl)
    assert (in_air > on_it + 1e-6).any() and (in_air >= on_it - 1e-6).all(), (on_it, in_air)
    s.play(P.Act(girl, {.8: {"right hand": {"at": (-.1, -.42, top + .03)}}}))  # and lies on it as it brings it back
    assert (_closed(girl) < in_air - 1e-6).any()


def test_what_is_in_a_turned_hand_far_from_the_middle_of_a_scene_is_taken_where_it_is(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    far = np.array([6.0, -4.0, 0])
    girl.shift(far)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift(far + (0, -.85, 0))
    book = P.Box(.12, .18, .02, key="book").move_to(far + (-.2, -.35, 1.2))
    s.add(girl, boy, book)
    s.play(P.Act(girl, {.8: {"right hand": {"at": book, "holds": book}}, 1.6: {"right hand": {"at": tuple(far + (-.02, -.42, 1.25)), "nod": .5, "turn": .5}}}))
    s.play(P.Act(boy, {1.0: {"right hand": {"at": book, "holds": book}}, 2.0: {"right hand": {"at": tuple(far + (-.15, -.6, 1.3))}}}), P.Act(girl, {1.4: {"right hand": {"at": "right side"}}}))
    rows = values(s, tmp_path, pld_ir)
    M = np.array([[float.fromhex(v) for v in r["book"]["world"]] for r in rows]).reshape(-1, 4, 4)
    p = M[:, 3, :3]
    gone = np.linalg.norm(np.diff(p, axis=0), axis=1)
    assert gone[round(1.7 * FPS):round(2.55 * FPS)].max() < .012, gone.round(3)  # she holds it still, and it is as still as he takes it
    assert gone.max() < .08, ' '.join(f'{v:.3f}' for v in gone)
    assert np.allclose(p[-1], far + (-.15, -.6, 1.3), atol=1e-2)


def test_what_is_only_planned_or_posed_leaves_a_hold_as_it_is(file):
    top, made = 1.0, []
    for plans in (False, True):
        s, girl, ball = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Sphere(radius=.035).move_to((-.2, -.42, top + .035))
        s.add(girl, P.Box(1.6, .7, .04).move_to((0, -.6, top - .02)), ball)
        s.play(P.Act(girl, {.9: {"right hand": {"at": ball, "holds": ball}}}))
        if plans:  # not played
            girl.set_pose({"jawOpen": .1})
            P.Act(girl, {.5: {"right hand": {"at": (-.2, -.4, top + .3)}}, 1.0: {"right hand": {"at": (-.1, -.42, top + .035), "holds": None}}})
        s.play(P.Act(girl, {.8: {"right hand": {"at": (-.2, -.4, top + .3)}}}))
        made.append(_closed(girl))
    assert np.allclose(*made)
    girl.set_pose({"right hand": {"at": (-.1, -.4, top + .2), "holds": None}})
    assert not np.any(np.abs(_closed(girl)) > 1e-9) and girl._starts([])["right hand", ("fitted",)] == 0


def test_what_only_seems_near_is_not_in_a_hands_way(file):
    s, girl, ball = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Sphere(radius=.035).move_to((-.2, -.4, 1.2))
    s.add(girl, ball, P.Box(6, .1, .1).rotate(.785, axis=P.OUT).move_to((-.2, 1.1, 1.2)))
    s.play(P.Act(girl, {.9: {"right hand": {"at": ball, "holds": ball}}}))
    assert min(_closed(girl)) > .1


def test_what_another_brings_is_taken_where_it_then_is_and_not_from_the_table(file, pld_ir, tmp_path):  # noqa: F811
    """In one play: he takes a ring from a table and holds it up on its edge, and she has it on a hand that is told to be flat and gives way a little under it."""
    s, girl, boy, top = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0), .95
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((0, -.95, 0))
    ring = P.Torus(.04, .015, key="ring").rotate(P.PI / 2, axis=P.RIGHT).move_to((0, -.5, top + .055))
    s.add(girl, boy, P.Box(1.6, .5, .04).move_to((0, -.5, top - .02)), ring)
    girl["right hand"]
    s.play(P.Act(boy, {.8: {"left hand": {"at": ring, "holds": ring}}, 1.6: {"left hand": {"at": (-.12, -.42, 1.35)}}, 3.6: {}}),
           P.Act(girl, {2.4: {"right hand": {"at": ring, "holds": ring, "palm": "up", "flat": 1}}, 3.3: {"right hand": {"at": (-.15, -.35, 1.35)}}}))
    assert min(_closed(girl)[:2]) > .05  # it would fall from a flat hand
    rows = values(s, tmp_path, pld_ir)
    p = np.array([[float.fromhex(v) for v in r["ring"]["world"]] for r in rows]).reshape(-1, 4, 4)[:, 3, :3]
    hand = spots(rows, girl, "right hand")
    assert p[round(1.8 * FPS):, 2].min() > 1.32 and np.allclose(p[-1], (-.15, -.35, 1.35), atol=1e-2)
    assert hand[round(2.25 * FPS):, 2].min() > 1.1  # she goes to where it is, and not by the table
    assert np.linalg.norm(hand[round(2.6 * FPS):] - p[round(2.6 * FPS):], axis=1).max() < .16


def test_who_walks_and_takes_in_one_play_has_the_hold_of_where_it_then_stands(file, pld_ir, tmp_path):  # noqa: F811
    """The same as in two plays: it comes 2 m from the side and round by a quarter, and then takes a box from a table."""
    made = []
    for together in (True, False):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        girl.shift((-2, .1, 0)).rotate(np.pi / 2, axis=(0, 0, 1))
        box = P.Box(.05, .05, .1, key="box").move_to((-.2, -.42, 1.0))
        s.add(girl, P.Box(1.6, .6, .04).move_to((0, -.6, .93)), box)
        walk = P.Walk(girl, to=(0, 0, 0), facing=(0, -2, 0))
        late = walk.there + .3 if together else .1
        act = P.Act(girl, {late + .7: {"right hand": {"at": box, "holds": box}}, late + 1.6: {"right hand": {"at": (-.1, -.35, 1.25)}}})
        s.play(walk, act) if together else (s.play(walk), s.play(act))
        made.append((_closed(girl), np.subtract(box.get_center(), girl._part_now("right hand")), girl._part_now("right hand")))
        rows = values(s, tmp_path / str(together), pld_ir) if (tmp_path / str(together)).mkdir() is None else None
        p = np.array([[float.fromhex(v) for v in r["box"]["world"]] for r in rows]).reshape(-1, 4, 4)[:, 3, :3]
        assert np.allclose(p[-1], (-.1, -.35, 1.25), atol=1e-2) and np.linalg.norm(np.diff(p, axis=0), axis=1).max() < .06
    for a, b in zip(*made):
        assert np.allclose(a, b, atol=.03), (a, b)


def test_one_moment_of_many_is_as_it_is_by_itself(file):
    F = P.Figure(file).plain
    act = F.act({0: {"head": {"turn": .2}}, 1: {"right hand": {"at": (-.2, -.3, 1.2)}, "chest": {"nod": .2}}})
    t = np.array([0.0, .4, 1.0])
    many = act.state(t)
    for k, at in enumerate(t):
        one, row = act.state(np.array([at])), Row(many, k)
        assert all(np.allclose(row.matrix(b), one.matrix(b), atol=1e-9) and row.matrix(b).shape == (1, 4, 4) for b in F.rig.bones)


@pytest.mark.parametrize("far, says", [(.35, False), (1.6, True)])
def test_a_hand_that_stops_short_says_so(file, far, says):
    s, girl, ball = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Sphere(radius=.03).move_to((-.2, -far, 1.1))
    s.add(girl, ball)
    with warnings.catch_warnings(record=True) as told:
        warnings.simplefilter("always", ReachWarning)
        s.play(P.Act(girl, {.8: {"right hand": {"at": ball}}, 1.6: {"right hand": {"at": "right side"}}}))
        s.wait(.2)
        s.to_wire()
    told = [str(w.message) for w in told if issubclass(w.category, ReachWarning)]
    assert bool(told) == says and all("'right hand' at 0.8 s stops" in m for m in told)


def test_one_place_of_a_body_is_not_taken_for_another(file):
    """How it stands is kept by numbers, and a place of its own is told by its name alone."""
    girl = P.Figure(file)
    hands = []
    for place in ("chin", "left side"):
        says = girl.pose({"right hand": {"at": place}})
        ahead = stage._Ahead(girl, {0.0: dict(says)}, girl._starts([says]), lambda keys: {c: lambda t, v=v: np.full(np.shape(t), float(v)) for c, v in keys[0.0].items()})
        hands.append(ahead.then(0.0)[1].matrix(girl.plain.hand("right").bones["index"][0])[0, :3, 3])
    assert np.linalg.norm(hands[0] - hands[1]) > .1


def test_it_greets_the_first_time_its_eyes_come_to_another_and_not_again(file):
    s = P.Scene(fps=FPS)
    girl, boy = P.Figure(file, alive=1), P.Figure(file, alive=1).shift((1.2, -.5, 0))
    s.add(girl, boy)
    look, away = {.5: {"gaze": boy}}, {.5: {"gaze": (0, -2, 1.5)}}
    greets = lambda poses: [t for t, much in girl.act(poses).greets if much]  # noqa: E731
    assert greets(look) == [.5] and greets(look) == [.5]  # asked for a picture it has met nobody yet
    assert greets(away) == [] and greets({.5: {"gaze": boy, "greets": 0}}) == [] and girl.act({.5: {"gaze": boy, "greets": 1.5}}).greets == [(.5, 1.5)]
    P.Act(girl, look)  # and one that isn't played counts nothing
    assert greets(look) == [.5]
    s.play(P.Act(girl, look))
    s.play(P.Act(girl, away))
    assert greets(look) == []
    boy.alive.set_value(0)
    assert [t for t, _ in boy.act({.5: {"gaze": girl}}).greets] == []


def test_an_eye_behind_a_clear_front_has_no_gloss_of_its_own():
    """The lamp mirrors itself in the front; the gloss of the iris behind lay over the pupil in the sun as a pale veil. A face with a clear eye in it is not behind that."""
    from types import SimpleNamespace as N

    box = lambda middle, half: N(own=None, points=np.array([[sx, sy, sz] for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)]) * half + middle)  # noqa: E731
    meshes = {"front": box((.05, -.12, 1.0), (.025, .01, .025)), "eye": box((.05, -.09, 1.0), (.03, .03, .03)), "other": box((-.05, -.09, 1.0), (.03, .03, .03)), "face": box((0, 0, 1.0), (.1, .13, .15))}
    assert stage._under_clear(N(skins=N(meshes=meshes)), ("front",), list(meshes)) == {"eye"}
    assert not stage._under_clear(N(skins=N(meshes=meshes)), ("front",), ["eye", "other", "face"])  # a front that isn't drawn mirrors nothing


def test_who_brings_what_it_looks_at_to_its_ear_looks_ahead_before_that(file):
    s, girl, cup = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Cylinder(radius=.03, height=.06).move_to((.2, -.35, 1.1))
    s.add(girl, cup)
    seen, find = [], type(girl)._looks_off
    with pytest.MonkeyPatch.context() as m:
        m.setattr(type(girl), "_looks_off", lambda self, *a: seen.append(find(self, *a)) or seen[-1])
        s.play(P.Act(girl, {0: {"gaze": cup}, .8: {"left hand": {"at": cup, "holds": cup}}, 1.6: {"left hand": {"at": "chin"}}, (2.0, 2.9): {"left hand": {"at": "left ear"}}}))
        assert [(round(t, 2), g[0] is None) for t, g in seen[-1]] == [(0.0, False), (2.0 + stage.LOOKS_OFF, True)]
        s.play(P.Act(girl, {.5: {"left hand": {"at": (.2, -.35, 1.2)}}, 1.0: {"gaze": (0, -2, 1)}, 2.0: {"left hand": {"at": "left ear"}}}))  # and who looks at something else goes on with that
        assert len(seen[-1]) == 1
