"""What a part of a figure has on it, a hat: taken off by a hand, put on again, put on somebody else; and limbs that go to a part of their own figure."""
import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import holding
from palladion.rig.tests.test_figure import values

from .test_stage import FPS, spots
from .test_uses import L, R, _frames, file  # noqa: F401

HAT = (0.0, 0.0, .22)


def _hat(rim=False):
    top = P.Cylinder(radius=.10, height=.10, key="hat").move_to(HAT)
    return P.Group(top, P.Cylinder(radius=.16, height=.01, key="rim").move_to((0, 0, .17))).rotate(-.2, axis=(1, 0, 0)) if rim else top


def _on(frames, girl_rows):
    """How the hat lies on a head at every frame."""
    return np.array([np.linalg.inv(h) @ m for h, m in zip(girl_rows, frames)])


@pytest.mark.parametrize("size, rim", [(1.0, False), (1.3, False), (1.0, True)])
def test_a_hat_is_lifted_and_goes_back_as_it_sat(size, rim, file, pld_ir, tmp_path):  # noqa: F811
    """What was added to a head goes with it, from the first frame on, until a hand takes it off; put on again it lies there as it did, however the head has been turned meanwhile."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.scale(size)
    s.add(girl)
    girl["head"].add(hat := _hat(rim))
    if rim:  # said before it is played, and with a head that is turned then
        s.play(P.Act(girl, {.5: {"head": {"turn": .3}}}))
    s.play(P.Act(girl, {.4: {"head": {"nod": .15}}, 1.0: {R: {"at": hat, "holds": hat}}, 1.8: {R: {"at": tuple(size * np.array((-.3, -.35, 1.5)))}, "head": {"turn": .5}}, 2.8: {"head": {"wears": hat, "nod": .2}}, 3.4: {R: None, "head": {"nod": -.2}}, 4.2: {"head": {"turn": -.4}}}))
    then = (hat[0] if rim else hat).get_center()
    rows = values(s, tmp_path, pld_ir)
    M, H = _frames(rows, "hat"), _frames(rows, "at head")
    M, H = (v[round(.5 * FPS) * rim:] for v in (M, H))
    lies = _on(M, H)
    assert np.allclose(lies[:round(.9 * FPS)], lies[0], atol=1e-4)
    assert rim or np.allclose(M[round(2.1 * FPS), :3, 3], size * np.array((-.3, -.35, 1.5)), atol=.01)
    if rim:
        of = np.linalg.inv(_frames(rows, "hat")) @ _frames(rows, "rim")
        assert np.allclose(of, of[0], atol=1e-5)
    assert np.allclose(lies[round(3.0 * FPS):], lies[0], atol=.03)  # where it sat, and stays there as the head goes on
    assert np.allclose(np.linalg.norm(M[:, :3, 0], axis=1), np.linalg.norm(M[0, :3, 0]), atol=1e-4)  # as large in a hand
    assert np.abs(np.diff(M[:, :3, 3], axis=0)).max() < .12 * size
    assert np.allclose(then, M[-1, :3, 3], atol=.01)


def test_a_hat_goes_from_a_table_onto_a_head_and_from_that_to_another(file, pld_ir, tmp_path):  # noqa: F811
    """A pose says where what was never on it lies; and whoever takes it from there may have it on himself."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    hat = P.Cylinder(radius=.10, height=.10, key="hat").move_to((-.15, -.35, 1.0))
    s.add(girl, hat)
    girl["head"]
    s.play(P.Act(girl, {.8: {R: {"at": hat, "holds": hat}}, 1.8: {"head": {"wears": (hat, (0, 0, .2))}}, 2.4: {R: None}}))
    s.add(boy := P.Figure(file, alive=0).shift((-.45, -.75, 0)).rotate(np.pi, axis=(0, 0, 1)))
    s.play(P.Act(boy, {1.0: {R: {"at": hat, "holds": hat}}, 2.0: {R: {"at": (-.45, -.45, 1.4)}}}))
    assert holding.held(hat).in_hand() and np.allclose(hat.get_center(), (-.45, -.45, 1.4), atol=.01)
    rows = values(s, tmp_path, pld_ir)
    k = round(2.4 * FPS)
    M, H = _frames(rows, "hat"), _frames(rows, "at head")[k]
    assert np.allclose((np.linalg.inv(H) @ np.r_[M[k, :3, 3], 1])[:3], (0, 0, .2), atol=.02) and np.allclose(H[:3, :3].T @ M[k, :3, 2] / np.linalg.norm(M[k, :3, 2]), (0, 0, 1), atol=.1)
    assert np.allclose(M[-1, :3, 3], (-.45, -.45, 1.4), atol=.02) and np.abs(np.diff(M[:, :3, 3], axis=0)).max() < .2


def test_what_is_worn_is_a_thing(file):
    girl = P.Figure(file, alive=0)
    with pytest.raises(ValueError, match="what it wears is a thing of the scene"):
        girl.pose({"head": {"wears": "hat"}})


@pytest.mark.parametrize("part, moves", [(R, {R: {"at": (-.1, -.3, 1.2)}}), ("right shoulder", {"chest": {"turn": .4, "nod": .2}}), ("head", {"gaze": (2.0, -1.0, 1.6), "head": {"nod": .2}})])
def test_a_hand_stays_on_a_part_of_its_own_figure(part, moves, file, pld_ir, tmp_path):  # noqa: F811
    """On the other hand, a shoulder or the head, whatever that does: the figure doesn't go after itself."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl[L], girl[part]
    s.add(girl)
    s.play(P.Act(girl, {.6: {R: {"at": (0, -.3, 1.1)}} if part == R else {}, 1.2: {L: {"at": girl[part], "with": "wrist"}}, 2.2: moves}))
    s.wait(1.0)
    rows = values(s, tmp_path, pld_ir)
    a, b = spots(rows, girl, L), spots(rows, girl, part)
    after = slice(round(1.5 * FPS), None)
    assert np.ptp(b[after], 0).max() > .004 and np.linalg.norm(a[after] - b[after], axis=1).max() < .03, np.round(np.c_[a, b][after][::4], 3)


@pytest.mark.parametrize("first", ["the figure", "the part"])
def test_what_is_on_a_part_is_read_where_its_figure_stands(first, file):  # noqa: F811
    s, girl, ball = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Sphere(radius=.1)
    girl.rotate(.5 * np.pi, axis=P.OUT).shift((1.0, 2.0, 0))
    if first == "the figure":
        s.add(girl)
    girl["head"].add(ball.shift((.2, 0, .3)))
    s.add(girl)
    from palladion.figures.stage import Goal, goal_now
    assert np.allclose(goal_now(Goal(ball)), girl["head"].get_center() + (0, .2, .3), atol=1e-3)


def test_a_thing_is_taken_off_a_head_that_goes_on_moving(file, pld_ir, tmp_path):  # noqa: F811
    """It hangs an arm before the other's head, on a twig beside it: the hand comes to where that then is, and neither the thing nor who takes it jumps as it is taken."""
    s = P.Scene(fps=FPS)
    boy, girl = P.Figure(file, alive=0), P.Figure(file, alive=1).rotate(np.pi, axis=P.OUT).shift((-.1, -1.25, 0))
    for part in (R, "chest", "head"):
        boy[part]
    s.add(boy, girl)
    at = girl["head"].get_center()
    pear = P.Sphere(radius=.03, key="pear").shift((0, -.6, 0))
    girl["head"].add(P.Curve3D([(0, 0, .3), (0, -.3, .4), (0, -.6, .3), (0, -.6, .04)], thickness=.006), pear)
    s.play(P.Act(girl, {0: {}, (.2, 2.4): {"head": {"nod": -.35}}}), P.Act(boy, {1.4: {R: {"at": pear, "holds": pear}}, 2.6: {R: {"at": "chest", "by": (0, -.12, 0)}}}))
    s.wait(.4)
    rows = values(s, tmp_path, pld_ir)
    p, hand, chest = _frames(rows, "pear")[:, :3, 3], spots(rows, boy, R), spots(rows, boy, "chest")
    assert np.linalg.norm(p[0] - at - (0, .6, 0)) < .02 and p[round(1.3 * FPS), 2] < p[0, 2] - .1
    for way, most in ((p, .025), (hand, .025), (chest, .012)):
        assert np.linalg.norm(np.diff(way, 2, axis=0), axis=1).max() < most * (24 / FPS) ** 2, np.linalg.norm(np.diff(way, 2, axis=0), axis=1).round(3)
    assert np.linalg.norm(p[-1] - chest[-1] - (0, -.12, 0)) < .06 and np.ptp(np.linalg.norm(p - hand, axis=1)[round(1.7 * FPS):]) < .01
