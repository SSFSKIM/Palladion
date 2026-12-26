"""A hand that closes on a thing's own skin, and the thing where that hand has it."""

import numpy as np
import pytest

import palladion as P
from palladion.figures import grasp, skin, vrm
from palladion.rig.reads import current_value, now

from .test_figures import small


@pytest.fixture(scope="module")
def file(tmp_path_factory):
    d = tmp_path_factory.mktemp("grasp")
    vrm.Source(small(d / "small.vrm")).write(d / "small")
    return str(d / "small")


def _field(thing, reach=.4):
    return skin.Field(skin.of(thing), (0.0, 0.0, 0.0), reach)


def test_how_far_places_are_from_a_skin():
    ring = _field(P.Torus(.04, .015))
    assert ring(np.zeros(3)) == pytest.approx(.025, abs=.004)  # its hole is not in it
    assert ring(np.array([.04, 0, 0])) == pytest.approx(-.0145, abs=.003) and ring(np.array([.3, 0, 0])) == pytest.approx(.245, abs=.004)
    assert np.allclose(ring.out(np.array([[.06, 0, 0]]), .003), (1, 0, 0), atol=.05)
    both = _field(P.Group(P.Sphere(radius=.05), P.Sphere(center=(.05, 0, 0), radius=.05)))
    assert both(np.array([.025, 0, 0])) < -.018  # one in the other: all of it is inside
    sheet = _field(P.Box(.1, .1, .0001))
    assert abs(sheet(np.array([0, 0, .02])) - .02) < .002 and abs(sheet(np.array([0, 0, -.02])) - .02) < .002
    turned = np.array([[0, -1.0, 0], [1.0, 0, 0], [0, 0, 1.0]])
    p = np.array([[.05, .01, .02]])
    assert np.allclose(ring.turned(turned)(p @ turned), ring(p), atol=1e-12)


def test_a_thing_that_has_been_carried_is_where_the_script_has_it(file):
    s, girl = P.Scene(), P.Figure(file, alive=0)
    ball = P.Sphere(radius=.03).move_to((-.2, -.35, 1.2))
    s.add(girl, ball)
    s.play(P.Act(girl, {.5: {"right hand": {"at": ball, "holds": ball}}, 1.0: {"right hand": {"at": (-.2, -.3, 1.3), "holds": ball}}}))
    assert np.allclose(skin.of(ball).reshape(-1, 3).mean(0), ball.get_center(), atol=1e-3) and ball.get_center()[2] > 1.25


def claw():
    """An arm of a machine whose end is a thumb and a finger."""
    bones = {"post": (0, 0, 0), "boom": ("post", (0, 0, .6)), "stick": ("boom", (0, -.45, 1.0)), "claw": ("stick", (0, -.9, .8)),
             "t 1": ("claw", (.03, -.96, .8)), "t 2": ("t 1", (.055, -.99, .8)), "t 3": ("t 2", (.06, -1.03, .8)), "f 1": ("claw", (-.03, -.97, .8)), "f 2": ("f 1", (-.035, -1.02, .8)), "f 3": ("f 2", (-.035, -1.06, .8))}
    rod = lambda a, b: P.Line3D(a, b, thickness=.016)  # noqa: E731
    at = {b: v if not isinstance(v[0], str) else v[1] for b, v in bones.items()}
    parts = {b: rod(at[b], at[c]) for b, c in (("t 1", "t 2"), ("t 2", "t 3"), ("f 1", "f 2"), ("f 2", "f 3"))} | {"t 3": rod(at["t 3"], (.06, -1.06, .8)), "f 3": rod(at["f 3"], (-.035, -1.09, .8)), "claw": P.Sphere(radius=.03).move_to(at["claw"])}
    return P.Figure.made("claw", bones, parts=parts, limbs={"claw": {"bones": ("boom", "stick", "claw"), "to": (0, -1.03, .8), "fingers": {"thumb": ("t 1", "t 2", "t 3"), "index": ("f 1", "f 2", "f 3")}}})


def test_a_claw_takes_a_ring_by_its_side_and_not_by_its_hole():
    s, arm = P.Scene(), claw()
    ring = P.Torus(.05, .012).move_to((.3, -.5, .3))
    s.add(arm, ring)
    s.play(P.Act(arm, {1.0: {"claw": {"at": ring, "holds": ring}}, 1.8: {"claw": {"at": (.2, -.7, .6)}}}))
    S, F = arm._state_now(), arm.plain
    hand, where = F.hand("claw"), skin.Field(skin.of(ring), ring.get_center(), .3)
    tips = [(S.matrix(b)[0] @ np.linalg.inv(F.rig.bones[b]["rest"]) @ np.r_[hand.flesh[f][0], 1])[:3] for f, b in (("thumb", "t 3"), ("index", "f 3"))]
    assert ring.get_center()[2] > .5
    for p in tips:  # their skin is on its skin
        assert where(p) == pytest.approx(.008, abs=.006)
    assert where(np.mean(tips, 0)) < 0  # and it is between them


def test_a_fist_goes_round_a_stick_and_no_finger_through_it(file):
    hand = P.Figure(file, alive=0).plain.hand("right")
    long = float(np.linalg.norm(hand.knuckles - hand.wrist))
    stick = _field(P.Cylinder(radius=.14 * long, height=8 * long, direction=(0, 1, 0)), 3 * long)
    at = hand.grip("palm", None) + (0, 0, .5 * long)
    shift, angles, *_ = grasp.held(stick, hand, at)
    meets = 0
    for f, a in angles.items():
        j = grasp.places(hand, f, np.asarray(a, float)[None])
        far = min(float((stick(spots[0] - at - shift) - hand.flesh[f][1]).min()) for spots in grasp._spots(j)[1:])
        assert far > -.06 * long, f
        meets += far < .05 * long
    assert meets >= 3
    assert min((stick(hand.inside - at - shift))) == pytest.approx(0, abs=.03 * long)  # it lies in the palm


def test_what_is_on_a_flat_hand_lies_on_it(file):
    s, girl = P.Scene(), P.Figure(file, alive=0)
    plate = P.Cylinder(radius=.06, height=.01).move_to((-.2, -.35, 1.2))
    s.add(girl, plate)
    s.play(P.Act(girl, {.8: {"right hand": {"at": plate, "by": (0, 0, -.1), "palm": "up", "fingers": "forward", "flat": 1, "holds": plate}}}))
    hand, S = girl.plain.hand("right"), girl._state_now()
    M = S.matrix(girl.plain.card.side(girl.plain.card.body["hand"], "right"))[0]
    up = M[2, 3] + float(np.max(hand.inside[:, 2]))
    assert plate.get_center()[2] - .005 == pytest.approx(up, abs=.02)  # not a hand's breadth over it, as `by` would have it
    assert now([current_value(girl._value(("right hand", ("drawing", "flat"))))], "it")[0] == 1
