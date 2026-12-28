"""What hands do besides taking a thing: use it, have hold of what stays or moves by itself, and have one thing by both."""
import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import skin, stage, vrm
from palladion.rig import holding
from palladion.rig.reads import now
from palladion.rig.tests.test_figure import values

from .test_figures import small
from .test_grasp import claw
from .test_stage import FPS, spots

R, L = "right hand", "left hand"


@pytest.fixture(scope="module")
def file(tmp_path_factory):
    d = tmp_path_factory.mktemp("uses")
    vrm.Source(small(d / "small.vrm")).write(d / "small")
    return str(d / "small")


def _frames(rows, key) -> np.ndarray:
    """A thing's matrix at every frame."""
    return np.array([[float.fromhex(v) for v in r[key]["world"]] for r in rows]).reshape(-1, 4, 4).transpose(0, 2, 1)


def _turns(M) -> np.ndarray:
    return M[:, :3, :3] / np.linalg.norm(M[:, :3, :3], axis=1, keepdims=True)


def test_a_pen_writes_with_its_tip_and_lies_down_as_it_lay(file, pld_ir, tmp_path):  # noqa: F811
    """A point on it goes to the places that are said, and it slants as it is told, until it is told otherwise or put down."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.shift((2, 1, 0)).rotate(.4, axis=(0, 0, 1))
    A, b = girl._stands_at()
    at = lambda x, y, z: tuple(float(v) for v in A @ np.array((x, y, z)) + b)  # noqa: E731
    lay, slant, up = np.array(at(-.2, -.4, 1.1)), np.array((.1, .45, -1.0)), np.array((.1, .45, 1.0))
    pen = P.Cylinder(radius=.005, height=.15, direction=(1, 0, 0), key="pen").move_to(lay)
    nib = lay + (.075, 0, 0)
    s.add(girl, pen)
    s.play(P.Act(girl, {.8: {R: {"at": pen, "holds": pen}}, 1.6: {R: {"at": at(-.15, -.4, 1.2), "with": tuple(nib), "aims": tuple(slant)}}, 2.2: {R: {"at": at(-.05, -.4, 1.2)}}}))
    s.play(P.Act(girl, {.6: {R: {"at": at(-.1, -.42, 1.25)}}, 1.2: {R: {"aims": tuple(up)}}}))
    s.play(P.Act(girl, {.8: {R: {"at": tuple(lay), "holds": None}}, 1.6: {R: {"at": "right side"}}}))
    M = _frames(values(s, tmp_path, pld_ir), "pen")
    own = np.linalg.solve(M[0], np.r_[nib, 1])
    tip = lambda t: (M[round(t * FPS)] @ own)[:3]  # noqa: E731
    way = lambda t: (tip(t) - M[round(t * FPS), :3, 3]) / .075  # noqa: E731
    scene = lambda v: A @ (v * (1, -1, 1)) / np.linalg.norm(v)  # noqa: E731  a way of the body, forward as a plus
    end = [t for t in np.arange(len(M)) / FPS if np.allclose(tip(t), at(-.05, -.4, 1.2), atol=2e-3)]
    assert end and np.allclose(way(end[-1]), scene(slant), atol=.02)
    aimed = [t for t in np.arange(len(M)) / FPS if np.allclose(tip(t), at(-.1, -.42, 1.25), atol=2e-3)]
    assert np.allclose(way(aimed[0]), scene(slant), atol=.03) and np.allclose(way(aimed[-1]), scene(up), atol=.03)  # by the same point in the next act
    assert np.allclose(M[-1], M[0], atol=3e-3)


@pytest.mark.parametrize("when", ["before it is taken", "in the hand"])
def test_a_point_on_it_goes_along_with_what_the_script_does_to_it(when, file):
    """It is said of the thing as that lies at the line, and the thing is moved, turned and sized before that act is played."""
    s, girl = P.Scene(), P.Figure(file, alive=0)
    pen = P.Group(P.Cylinder(radius=.005, height=.15, direction=(1, 0, 0)).move_to((-.2, -.4, 1.1)), P.Sphere(radius=.002).move_to((-.125, -.4, 1.1)))
    s.add(girl, pen)
    take = P.Act(girl, {.8: {R: {"at": pen, "holds": pen}}})
    if when == "in the hand":
        s.play(take)
    use = P.Act(girl, {.8: {R: {"at": (-.15, -.4, 1.2), "with": tuple(pen[1].get_center()), "aims": "down"}}})
    pen.shift((.03, .02, .01)).rotate(.4).scale(1.2)
    if when != "in the hand":
        s.play(take)
    s.play(use)
    assert np.allclose(pen[1].get_center(), (-.15, -.4, 1.2), atol=2e-3)
    assert np.allclose(pen[0].get_center(), (-.15, -.4, 1.29), atol=4e-3)


@pytest.mark.parametrize("how", ["a line", "a play"])
@pytest.mark.parametrize("does, along", [("rotate", ((np.cos(.5), -np.sin(.5), 0), (np.sin(.5), np.cos(.5), 0), (0, 0, 1))), ("stretch", np.diag((2., 1, 1)))])
def test_what_a_hand_has_tilted_is_turned_and_widened_along_the_scenes_axes(does, along, how, file, pld_ir, tmp_path):  # noqa: F811
    """As it is where no hand has it, though these are no axes of its own there."""
    s, girl, mug = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Cylinder(radius=.02, height=.1, key="mug").move_to((-.2, -.4, 1.1))
    s.add(girl, mug)
    s.play(P.Act(girl, {.8: {R: {"at": mug, "holds": mug}}, 1.6: {R: {"at": (-.15, -.4, 1.2), "turn": .3, "nod": .6}}}))
    s.wait(.3)
    middle, of = mug.get_center(), mug if how == "a line" else mug.animate(run_time=.3)
    edit = of.rotate(.5) if does == "rotate" else of.stretch(2, 0)
    if how == "a play":
        s.play(edit)
    assert np.allclose(mug.get_center(), middle, atol=1e-4)
    s.wait(.3)
    M = _frames(values(s, tmp_path, pld_ir), "mug")
    was = M[round(1.8 * FPS)]
    assert abs(was[2, 2] - 1) > .05
    assert np.allclose(M[-1, :3, :3], np.array(along) @ was[:3, :3], atol=2e-3) and np.allclose(M[-1, :3, 3], was[:3, 3], atol=2e-3)


@pytest.mark.parametrize("by", ["a line", "a play"])
def test_taken_off_what_a_hand_holds_it_goes_as_far_as_it_is_told(by, file, pld_ir, tmp_path):  # noqa: F811
    """The hand that has it stays where it took it."""
    s, waiter, guest = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((.1, -.75, 0)).rotate(np.pi, axis=P.OUT)
    tray = P.Box(.2, .14, .01, key="tray").move_to((.1, -.38, 1.0))
    mug = P.Cylinder(radius=.02, height=.08, key="mug").move_to(tray.live.get_center() + (-.05, 0, .045))
    s.add(waiter, guest, tray, mug)
    s.play(P.Act(waiter, {.8: {L: {"at": tray, "holds": tray}}, 1.4: {L: {"at": (.1, -.4, 1.1)}}}))
    s.play(P.Act(guest, {.8: {R: {"at": mug, "holds": mug}}}))
    s.wait(.5)
    mug.shift((.01, -.02, .06)) if by == "a line" else s.play(mug.animate(run_time=.5).shift((.01, -.02, .06)))
    where = lambda: now(tuple(mug.get_center()), "a place")  # noqa: E731
    there = where()
    s.wait(.5)
    s.play(P.Act(guest, {.8: {R: {"at": (-.15, -.4, 1.2)}}}))
    s.wait(.5)
    last, at = where(), _frames(values(s, tmp_path, pld_ir), "mug")[:, :3, 3]
    k = round((2.7 + (.5 if by == "a play" else 0) + .45) * FPS)
    assert np.allclose(there, (.06, -.42, 1.205), atol=1e-3) and np.allclose(at[k], there, atol=1e-3)
    assert np.allclose(at[-1], last, atol=1e-3) and abs(last[2] - 1.26) < 1e-3 and abs(np.linalg.norm(last - (-.15, -.4, 1.2)) - np.linalg.norm((.01, -.02, .06))) < 1e-3


def _laid(two=False, file=None, **how):
    """A tray with a mug attached to it, before somebody and, if `two`, before another who stands across from them."""
    s, waiter = P.Scene(fps=FPS), P.Figure(file, alive=0)
    guest = P.Figure(file, alive=0).shift((.1, -.75, 0)).rotate(np.pi, axis=P.OUT)
    tray, mug = P.Box(.2, .14, .01, key="tray").move_to((.1, -.38, 1.0)), P.Cylinder(radius=.02, height=.08, key="mug").move_to((.05, -.38, 1.045))
    s.add(waiter, tray, mug, *([guest] if two else []))
    mug.attach_to(tray, **how)
    return s, waiter, guest, tray, mug


def _to(tray, mug) -> np.ndarray:
    """How the mug lies to the tray, each frame."""
    T, M = _turns(tray), _turns(mug)
    return np.concatenate([T.transpose(0, 2, 1) @ M, np.einsum("kji,kj->ki", T, mug[:, :3, 3] - tray[:, :3, 3])[..., None]], axis=2)


@pytest.mark.parametrize("upright", [False, True], ids=["turning", "upright"])
@pytest.mark.parametrize("by", ["itself", "a hand"])
def test_what_is_attached_to_a_tray_tips_with_it(by, upright, file, pld_ir, tmp_path):  # noqa: F811
    """Unless it is kept upright, when its foot stays where it stands on the tray."""
    s, waiter, _, tray, mug = _laid(file=file, **({"upright": True} if upright else {}))
    if by == "itself":
        s.play(P.Rotate(tray, .5, axis=(1, .3, .2), run_time=.5))
        s.play(tray.animate(run_time=.3).shift((.1, .05, .2)))
    else:
        s.play(P.Act(waiter, {.8: {L: {"at": tray, "holds": tray}}, 1.4: {L: {"at": (.1, -.4, 1.1), "tilt": .3}}}))
        s.wait(.5)
    says = now(tuple(mug.get_center()), "a place")
    rows = values(s, tmp_path, pld_ir)
    T, M = _frames(rows, "tray"), _frames(rows, "mug")
    assert np.allclose(M[-1, :3, 3], says, atol=1e-3) and _turns(T)[-1][2, 2] < .97
    if not upright:
        assert np.allclose(_to(T, M), _to(T, M)[0], atol=1e-6)
    else:
        foot = M[:, :3, 3] - (0, 0, .04)
        assert np.allclose(_turns(M), _turns(M)[0], atol=1e-6)
        assert np.allclose(np.einsum("kji,kj->ki", _turns(T), foot - T[:, :3, 3]), (-.05, 0, .005), atol=1e-6)


@pytest.mark.parametrize("who", ["one's own other hand", "another's, who puts it back"])
def test_a_mug_is_taken_off_a_tray_that_somebody_holds(who, file, pld_ir, tmp_path):  # noqa: F811
    s, waiter, guest, tray, mug = _laid(two=who.startswith("another"), file=file)
    s.play(P.Act(waiter, {.8: {L: {"at": tray, "holds": tray}}, 1.4: {L: {"at": (.1, -.4, 1.1)}}}))
    where, says = lambda: now(tuple(mug.get_center()), "a place"), []  # noqa: E731
    if who.startswith("one's"):
        s.play(P.Act(waiter, {.8: {R: {"at": mug, "holds": mug}}, 1.6: {R: {"at": (-.15, -.4, 1.2)}}}))
        assert np.allclose(where(), (-.15, -.4, 1.2), atol=2e-3)
    else:
        s.play(P.Act(guest, {.8: {R: {"at": mug, "holds": mug}}, 1.5: {R: {"at": (0, -.42, 1.25)}}}))
        assert np.allclose(where(), (0, -.42, 1.25), atol=2e-3)
        s.play(P.Act(guest, {.8: {R: {"at": (.12, -.4, 1.145), "holds": None}}, 1.4: {R: {"at": "right side"}}}))
        assert np.allclose(where(), (.12, -.4, 1.145), atol=2e-3)
        s.play(P.Act(waiter, {.8: {L: {"at": (.1, -.4, 1.0), "tilt": .2}}}))  # and it goes along again
        assert abs(where()[2] - 1.045) < .01
    s.wait(.5)
    says = where()
    rows = values(s, tmp_path, pld_ir)
    T, M = _frames(rows, "tray"), _frames(rows, "mug")
    assert np.allclose(M[-1, :3, 3], says, atol=1e-3) and np.linalg.norm(np.diff(M[:, :3, 3], axis=0), axis=1).max() < .16
    k = round(1.5 * FPS)
    assert np.allclose(_to(T, M)[:k], _to(T, M)[0], atol=1e-6)
    if who.startswith("another"):
        back = round((1.4 + 1.5 + 1.45) * FPS)
        assert np.allclose(_to(T, M)[back:], _to(T, M)[-1], atol=1e-5) and _turns(M)[-1][2, 2] < .99


@pytest.mark.parametrize("whose", ["one's own hand", "another's hand"])
def test_a_hat_nods_with_the_head_and_is_taken_off(whose, file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy, _, hat = _laid(two=whose.startswith("another"), file=file)
    hat.detach()
    hat.move_to(girl["head"].get_center() + (0, 0, .2))
    hat.attach_to(girl["head"])
    s.play(P.Act(girl, {.5: {"head": {"nod": -.4}}}))
    s.wait(.6)
    nods, who, to = now(tuple(hat.get_center()), "a place"), *((girl, (-.25, -.35, 1.2)) if whose.startswith("one's") else (boy, (.1, -.35, 1.3)))
    s.play(P.Act(who, {.8: {R: {"at": hat, "holds": hat}}, 1.6: {R: {"at": to}}}))
    s.wait(.5)
    says = now(tuple(hat.get_center()), "a place")
    M = _frames(values(s, tmp_path, pld_ir), "mug")
    assert _turns(M)[round(1.05 * FPS)][2, 2] < .95 and np.allclose(M[round(1.05 * FPS), :3, 3], nods, atol=1e-3)
    assert np.allclose(says, to, atol=2e-3) and np.allclose(M[-1, :3, 3], says, atol=1e-3)


@pytest.mark.parametrize("does", ["shift", "rotate", "tip", "scale"])
def test_a_tray_and_what_is_on_it_are_moved_once_in_one_group(does, file, pld_ir, tmp_path):  # noqa: F811
    s, _, _, tray, mug = _laid(file=file)
    them = P.Group(tray, mug)
    c, was, a, u = np.array(them.get_center()), np.array(mug.get_center()), .4, np.array((1, .3, 0)) / np.hypot(1, .3)
    s.play({"shift": lambda: them.animate(run_time=.4).shift((.1, .05, .2)), "rotate": lambda: them.animate(run_time=.4).rotate(a),
            "tip": lambda: P.Rotate(them, a, axis=(1, .3, 0), run_time=.4), "scale": lambda: them.animate(run_time=.4).scale(1.5)}[does]())
    s.wait(.1)
    v = was - c
    spun = lambda u: v * np.cos(a) + np.cross(u, v) * np.sin(a) + u * (u @ v) * (1 - np.cos(a))  # noqa: E731
    meant = {"shift": was + (.1, .05, .2), "rotate": c + spun(np.array((0, 0, 1.))), "tip": c + spun(u), "scale": c + 1.5 * v}[does]
    assert np.allclose(mug.get_center(), meant, atol=1e-6)
    rows = values(s, tmp_path, pld_ir)
    T, M = _frames(rows, "tray"), _frames(rows, "mug")
    assert np.allclose(M[-1, :3, 3], meant, atol=1e-5) and np.allclose(_to(T, M)[:, :, :3], _to(T, M)[0, :, :3], atol=1e-6)


@pytest.mark.parametrize("does", ["stretch", "turn", "both"])
@pytest.mark.parametrize("has", ["in the hand", "put down", "attached"])
def test_a_flat_card_that_is_tilted_is_stretched_and_turned_as_the_scene_has_it(has, does, file, pld_ir, tmp_path):  # noqa: F811
    """What tilted it, a hand or what it is attached to, leaves the script's corners where the film has them."""
    s, girl, card = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Rectangle(width=.2, height=.12, key="card").move_to((-.2, -.4, 1.1))
    s.add(girl, card)
    if has == "attached":
        tray = P.Rectangle(width=.5, height=.3).move_to(card.get_center() + (0, 0, -.01))
        s.add(tray)
        holding.holding(card)
        card.attach_to(tray)
        s.play(P.Rotate(tray, .5, axis=(1, .3, 0), run_time=.5))
    else:
        s.play(P.Act(girl, {.8: {R: {"at": card, "holds": card}}, 1.6: {R: {"at": (-.15, -.4, 1.2), "nod": .6, "turn": .2} | ({"holds": None} if has == "put down" else {})}}))
    s.wait(.6)
    corners = lambda: np.array([now(tuple(p), "a place") for p in card.get_vertices()])  # noqa: E731
    was = corners()
    x = card.animate(run_time=.4)
    x = x.stretch(2, 0) if does != "turn" else x
    s.play(x.rotate(.5) if does != "stretch" else x)
    c, z, m = np.cos(.5), np.sin(.5), was.mean(0)
    meant = (was - m) * ((2, 1, 1) if does != "turn" else 1)
    meant = m + (meant @ np.array([(c, z, 0), (-z, c, 0), (0, 0, 1)]) if does != "stretch" else meant)
    assert np.ptp(was[:, 2]) > .02 and np.allclose(corners(), meant, atol=1e-4)
    s.wait(.6)
    M = _frames(values(s, tmp_path, pld_ir), "card")[-1]
    drawn = np.array([(k * .1, j * .06, 0, 1) for k, j in ((1, 1), (-1, 1), (-1, -1), (1, -1))]) @ M.T
    assert all(np.abs(drawn[:, :3] - p).max(axis=1).min() < 1e-3 for p in meant)


def test_a_hand_takes_a_flat_picture(file, pld_ir, tmp_path):  # noqa: F811
    """Nothing is said of its depth, which it hasn't. The hand goes to it at the height at which it lies, and not by the ground."""
    s, girl, card = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Square(.2).move_to((-.2, -.4, 1.1))
    s.add(girl, card)
    s.play(P.Act(girl, {.8: {R: {"at": card, "holds": card}}, 1.6: {R: {"at": (-.15, -.4, 1.2)}}}))
    assert np.allclose(card.get_center(), (-.15, -.4, 1.2), atol=2e-3)
    girl[R]
    hand = _frames(values(s, tmp_path, pld_ir), "at right hand")[:, :3, 3]
    assert hand[:, 2].min() > .9 and np.linalg.norm(np.diff(hand, axis=0), axis=1).max() < .1


def test_what_a_hand_has_goes_by_its_middle_again_when_it_is_told_so(file):
    s, girl, pen = P.Scene(), P.Figure(file, alive=0), P.Cylinder(radius=.005, height=.15, direction=(1, 0, 0)).move_to((-.2, -.4, 1.1))
    s.add(girl, pen)
    s.play(P.Act(girl, {.8: {R: {"at": pen, "holds": pen}}, 1.6: {R: {"at": (-.15, -.4, 1.2), "with": (-.125, -.4, 1.1)}}}))
    assert np.allclose(pen.get_center(), (-.225, -.4, 1.2), atol=2e-3)
    s.play(P.Act(girl, {.6: {R: {"with": "palm"}}}))
    assert np.allclose(pen.get_center(), (-.15, -.4, 1.2), atol=2e-3)
    s.play(P.Act(girl, {.6: {R: {"at": (-.1, -.42, 1.15)}}}))
    assert np.allclose(pen.get_center(), (-.1, -.42, 1.15), atol=2e-3)


def test_a_hand_lying_on_a_mug_drinks_from_it_and_puts_it_down_as_it_stood(file):
    """It has hold of it first, then takes it without a word of where, tips it at the mouth, and stands it where it is told in a later act."""
    s, girl = P.Scene(), P.Figure(file, alive=0)
    mug = P.Cylinder(radius=.03, height=.09).move_to((-.2, -.38, 1.1))
    s.add(girl, mug)
    s.play(P.Act(girl, {0: {R: {"at": mug, "hold": 1}}, .5: {R: {"holds": mug}}, 1.4: {R: {"at": (-.05, -.3, 1.45), "with": (-.2, -.35, 1.145), "aims": {"up": 1, "back": 2}, "holds": mug}}}))
    turn = np.array([holding.turned(holding.holding(mug).now()[1], v) for v in np.eye(3)]).T
    assert np.allclose(turn @ (np.array((0, .03, .045)) / np.hypot(.03, .045)), np.array((0, 2, 1)) / 5 ** .5, atol=.03)
    assert np.allclose(turn[:, 0], (1, 0, 0), atol=.03)  # it tips and doesn't roll
    s.play(P.Act(girl, {.8: {R: {"at": (-.1, -.38, 1.1), "holds": None}}, 1.6: {R: {"at": "right side"}}}))
    turn = np.array([holding.turned(holding.holding(mug).now()[1], v) for v in np.eye(3)]).T
    assert np.allclose(turn, np.eye(3), atol=.02) and np.allclose(mug.get_center(), (-.1, -.38, 1.1), atol=5e-3)


def test_what_a_hand_is_said_again_to_hold_is_used_all_the_same(file):
    s, girl, pen = P.Scene(), P.Figure(file, alive=0), P.Cylinder(radius=.005, height=.15, direction=(1, 0, 0)).move_to((-.2, -.4, 1.1))
    s.add(girl, pen)
    s.play(P.Act(girl, {.8: {R: {"at": pen, "holds": pen}}, 1.6: {R: {"at": (-.15, -.4, 1.2), "holds": pen, "with": (-.125, -.4, 1.1)}}}))
    assert np.allclose(pen.get_center(), (-.225, -.4, 1.2), atol=2e-3)


def test_what_cannot_be_used_so_says_why(file):
    s, girl, ball = P.Scene(), P.Figure(file, alive=0), P.Sphere(radius=.03).move_to((-.2, -.35, 1.2))
    s.add(girl, ball)
    with pytest.raises(ValueError, match="after the one that takes it"):
        s.play(P.Act(girl, {.5: {R: {"at": ball, "holds": ball, "with": (-.2, -.35, 1.23)}}}))
    with pytest.raises(ValueError, match="a point of the scene"):
        P.Act(girl, {.5: {R: {"at": ball, "with": "nib"}}})
    s, girl, ball = P.Scene(), P.Figure(file, alive=0), P.Sphere(radius=.03).move_to((-.2, -.35, 1.2))
    s.add(girl, ball)
    with pytest.raises(ValueError, match="say which"):
        s.play(P.Act(girl, {.5: {R: {"at": ball, "holds": ball}}, 1.0: {R: {"at": (-.2, -.3, 1.3), "aims": "down"}}}))


def test_a_hand_is_told_how_it_uses_a_thing_and_has_none(file):
    s, girl = P.Scene(), P.Figure(file, alive=0)
    s.add(girl)
    with pytest.raises(ValueError, match="has nothing"):
        s.play(P.Act(girl, {.5: {R: {"at": (-.2, -.35, 1.2), "with": (-.2, -.35, 1.23)}}}))


def test_hands_on_a_wheel_go_round_with_it(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    way = np.array((0, -np.sin(1.0), np.cos(1.0)))
    wheel = P.Torus(.15, .012, key="wheel").rotate(1.0, axis=P.RIGHT).move_to((0, -.38, 1.15))
    s.add(girl, wheel)
    girl[R], girl[L]
    s.play(P.Act(girl, {.9: {R: {"at": wheel, "by": (-.15, 0, 0), "hold": 1}, L: {"at": wheel, "by": (.15, 0, 0), "hold": 1}}}), run_time=1.5)
    assert min(girl._starts([]).get((h, ("fitted",)), 0) for h in (R, L)) == 1
    s.play(P.Rotate(wheel, .7, axis=tuple(way), about_point=wheel.get_center()), run_time=1)
    rows = values(s, tmp_path, pld_ir)
    M, hands = _frames(rows, "wheel")[33:], {h: spots(rows, girl, h)[33:] for h in (R, L)}  # as the last of each finger has come to it
    for p in hands.values():
        own = np.einsum("nji,nj->ni", _turns(M), p - M[:, :3, 3])  # as the wheel has it
        assert np.linalg.norm(p[-1] - p[0]) > .07 and np.linalg.norm(own - own[0], axis=1).max() < .012, np.linalg.norm(own - own[0], axis=1).round(3)


def test_a_hand_goes_along_with_what_turns_by_a_value(file, pld_ir, tmp_path):  # noqa: F811
    """A lever whose turn is a value of the time: the hand that has hold of it stays on its place and turns with it."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl[R]
    by = P.stops({1.0: 0.0, 2.0: .5})
    lever = P.Cylinder(radius=.015, height=1.0, direction=(1, 0, 0), key="lever").move_to((0, -.35, 1.0)).rotate(by, axis=(0, 1, 0), about_point=(.5, -.35, 1.0))
    s.add(girl, lever)
    s.play(P.Act(girl, {.6: {R: {"at": lever, "by": (-.2, 0, 0), "hold": 1}}}))
    s.wait(1.6)
    rows = values(s, tmp_path, pld_ir)
    M, hand = _frames(rows, "lever"), spots(rows, girl, R)
    own = np.array([np.linalg.solve(m, np.r_[p, 1])[:3] for m, p in zip(M, hand)])[round(.75 * FPS):]
    assert np.ptp(hand[round(.75 * FPS):, 2]) > .25 and np.ptp(own, 0).max() < .02


def test_both_hands_have_a_box_and_it_stays_level(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    box = P.Box(.3, .2, .2, key="box").move_to((0, -.42, 1.1))
    s.add(girl, box)
    girl[R], girl[L]
    both = lambda at, has=box: {R: {"at": at, "holds": has}, L: {"at": at, "holds": has}}  # noqa: E731
    s.play(P.Act(girl, {1.0: both(box), 1.8: both((0, -.36, 1.3)), 2.6: both((.05, -.40, 1.1), None), 3.4: {R: {"at": "right side"}, L: {"at": "left side"}}}))
    rows = values(s, tmp_path, pld_ir)
    M, r, l = _frames(rows, "box"), spots(rows, girl, R), spots(rows, girl, L)
    has = slice(round(1.3 * FPS), round(2.65 * FPS))
    assert _turns(M)[:, 2, 2].min() > .995 and M[:, 2, 3].max() > 1.28 and np.allclose(M[-1, :3, 3], (.05, -.4, 1.1), atol=5e-3)
    for p in (r, l):  # each stays where it has it
        own = np.einsum("nji,nj->ni", _turns(M)[has], p[has] - M[has, :3, 3])
        assert np.linalg.norm(own - own[-1], axis=1).max() < .012
    assert r[has, 0].max() < -.08 and l[has, 0].min() > .08
    assert np.linalg.norm(l[-1] - M[-1, :3, 3]) > .2


def test_a_hand_that_had_hold_of_a_rail_helps_with_a_box(file):
    s, girl = P.Scene(), P.Figure(file, alive=0)
    rail, box = P.Cylinder(radius=.015, height=1, direction=(1, 0, 0)).move_to((.3, -.35, 1.0)), P.Box(.3, .2, .2).move_to((0, -.42, 1.2))
    s.add(girl, rail, box)
    s.play(P.Act(girl, {.8: {L: {"at": rail, "by": (-.1, 0, 0), "hold": 1}}}))
    both = lambda at: {R: {"at": at, "holds": box}, L: {"at": at, "holds": box}}  # noqa: E731
    s.play(P.Act(girl, {.9: both(box)}))
    was = np.subtract(girl._part_now(L), box.get_center())
    s.play(P.Act(girl, {.8: both((0, -.38, 1.35))}))
    assert np.allclose(np.subtract(girl._part_now(L), box.get_center()), was, atol=.012) and .08 < was[0] < .25


def test_a_thing_received_on_a_palm_leaves_the_other_hand_its_tool(file):
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((0, -.95, 0))
    pen, plate = P.Cylinder(radius=.005, height=.15, direction=(1, 0, 0)).move_to((-.2, -.35, 1.1)), P.Cylinder(radius=.07, height=.015).move_to((.15, -.55, 1.2))
    s.add(girl, boy, pen, plate)
    s.play(P.Act(girl, {.8: {R: {"at": pen, "holds": pen}}}), P.Act(boy, {.8: {R: {"at": plate, "holds": plate}}}))
    nib = tuple(np.add(pen.get_center(), (.075, 0, 0)))
    s.play(P.Act(boy, {.8: {R: {"at": (.15, -.42, 1.25)}}}), P.Act(girl, {1.4: {L: {"at": plate, "holds": plate, "palm": "up", "flat": 1}, R: {"at": (-.15, -.4, 1.2), "with": nib}}}))
    assert np.allclose(pen.get_center(), (-.225, -.4, 1.2), atol=5e-3)


def test_a_cup_is_taken_as_it_will_be_drunk_from(file, monkeypatch):
    """At the mouth the elbow hangs lower and the wrist is straighter than of a hold that is found for the table alone, whichever hand it is."""
    made = {}
    for ahead in (True, False):
        if not ahead:
            monkeypatch.setattr(stage.Figure, "_used", lambda *a: None)
        for hand, x in ((R, -1), (L, 1)):
            s, girl = P.Scene(), P.Figure(file, alive=0)
            cup = P.Cylinder(radius=.03, height=.09).move_to((.2 * x, -.35, 1.05))
            s.add(girl, cup)
            s.play(P.Act(girl, {.8: {hand: {"at": cup, "holds": cup}}, 1.6: {hand: {"at": tuple(np.add(girl["head"].get_center(), (0, -.25, -.1)))}}}))
            F, S, side = girl.plain, girl._state_now(), hand.split(" ")[0]
            shoulder, elbow, wrist = (S.matrix(F.card.side(F.card.body[b], side))[0, :3, 3] for b in ("arm", "forearm", "hand"))
            shape = F.hand(side)
            fingers = S.matrix(F.card.side(F.card.body["hand"], side))[0, :3, :3] @ F.rig.bones[F.card.side(F.card.body["hand"], side)]["rest"][:3, :3].T @ shape.frame[:, 0]
            made[ahead, hand] = np.array((np.degrees(np.arccos((wrist - elbow) @ fingers / np.linalg.norm(wrist - elbow))), 100 * (elbow - shoulder)[2]))
    for hand in (R, L):
        assert made[True, hand].sum() < made[False, hand].sum() - 5, made


def test_a_machines_hand_keeps_upright_what_it_carries(pld_ir, tmp_path):  # noqa: F811
    s, arm = P.Scene(fps=FPS), claw()
    cup = P.Cylinder(radius=.03, height=.08, key="cup").move_to((.25, -.6, .3))
    s.add(arm, cup)
    s.play(P.Act(arm, {1.0: {"claw": {"at": cup, "holds": cup}}, 1.8: {"claw": {"at": (-.2, -.7, .7)}}}))
    s.play(P.Act(arm, {.8: {"claw": {"at": (-.2, -.7, .5), "with": (-.2, -.7, .74), "aims": "forward"}}}))
    assert np.allclose(cup.get_center(), (-.2, -.66, .5), atol=5e-3)
    s.play(P.Act(arm, {.8: {"claw": {"at": (.2, -.65, .3), "holds": None}}}))
    M = _frames(values(s, tmp_path, pld_ir), "cup")
    assert np.allclose(_turns(M)[-1], _turns(M)[0], atol=.02) and np.allclose(M[-1, :3, 3], (.2, -.65, .3), atol=5e-3)  # and puts it down as it stood
    M = M[:round(1.8 * FPS)]
    assert _turns(M)[:, 2, 2].min() > .999 and np.allclose(M[-1, :3, 3], (-.2, -.7, .7), atol=5e-3)


def test_a_shoulder_is_where_the_arm_begins(file):
    girl = P.Figure(file, alive=0).shift((-.42, -.2, 0))
    c = girl.plain.card
    assert np.allclose(girl["left shoulder"].get_center(), girl._stands_at()[1] + girl._state_now().matrix(c.side(c.body["arm"], "left"))[0, :3, 3], atol=1e-6)


def test_a_hand_has_hold_of_a_part_of_another_figure_by_its_skin(file):
    s, girl = P.Scene(), P.Figure(file, alive=0)
    post = P.Figure.made("post", {"post": (0, 0, 0), "knob": ("post", (0, 0, 1.2))}, parts={"post": P.Cylinder(radius=.02, height=1.1).shift((0, 0, .6)), "knob": P.Sphere(radius=.04).shift((0, 0, 1.2))}).shift((-.25, -.35, 0))
    s.add(girl, post)
    s.play(P.Act(girl, {.8: {R: {"at": post["knob"], "hold": 1}}}))
    hand, S, name = girl.plain.hand("right"), girl._state_now(), girl.plain.card.side(girl.plain.card.body["hand"], "right")
    M = S.matrix(name)[0] @ np.linalg.inv(girl.plain.rig.bones[name]["rest"])
    palm = (hand.wrist + hand.inside @ hand.frame.T) @ M[:3, :3].T + M[:3, 3]
    off = np.linalg.norm(palm - post["knob"].get_center(), axis=1) - .04
    assert abs(off.min()) < .012 and girl._starts([])[R, ("fitted",)] == 1


def test_a_machines_hand_holds_out_what_it_gives_until_the_other_has_it(file, pld_ir, tmp_path):  # noqa: F811
    """Its next pose has it elsewhere, a while after the other takes: it sets out for that then, and not at once with the thing."""
    s, it, girl = P.Scene(fps=FPS), claw(), P.Figure(file, alive=0)
    A, b = girl._stands_at()
    ball = P.Sphere(radius=.03, key="ball").move_to((.05, -1.05, 1.0))
    out = np.array((.05, -.95, 1.1))
    girl.shift(out - (A @ np.array((-.2, -.4, 1.1)) + b))
    s.add(it, girl, ball)
    s.play(P.Act(it, {.8: {"claw": {"at": ball, "holds": ball}}, 1.4: {"claw": {"at": tuple(out)}}, 3.0: {"claw": {"at": (.1, -.7, 1.5)}}}),
           P.Act(girl, {2.2: {R: {"at": ball, "holds": ball}}, 3.0: {R: {"at": tuple(out + (0, .03, .1))}}}))
    M = _frames(values(s, tmp_path, pld_ir), "ball")
    given = M[round(1.45 * FPS):round(2.2 * FPS)]
    assert np.allclose(given[:, :3, 3], out, atol=3e-3) and np.allclose(_turns(given), _turns(given[:1]), atol=1e-2)


def test_what_is_aimed_goes_round_so_that_the_arm_has_it_easy_and_it_stands_as_it_did(file):
    """A ring that lies flat is brought to the mouth by an edge of it that has to look the other way for that: it is not turned upside down, nor is the hand between it and the face."""
    s, girl = P.Scene(), P.Figure(file, alive=0)
    at = np.array((-.15, -.38, 1.1))
    ring = P.Torus(.035, .012).move_to(at)
    s.add(girl, ring)
    s.play(P.Act(girl, {.8: {R: {"at": ring, "holds": ring}}, 1.6: {R: {"at": tuple(girl["mouth"].get_center()), "with": tuple(at + (0, -.047, 0)), "aims": "back"}}}))
    turn = np.array([holding.turned(holding.holding(ring).now()[1], v) for v in np.eye(3)]).T
    assert np.allclose(turn @ (0, -1, 0), (0, 1, 0), atol=.03) and turn[2, 2] > .6
    F, S = girl.plain, girl._state_now()
    wrist = S.matrix(F.card.side(F.card.body["hand"], "right"))[0, :3, 3]
    assert wrist[1] < ring.get_center()[1] + .05
    assert skin.round_about(skin.of(P.Cylinder(radius=.005, height=.15)), np.zeros(3), (0, 0, 1)) < .15 < .6 < skin.round_about(skin.of(P.Torus(.035, .012)), np.zeros(3), (0, 1, 0))


def test_a_thing_comes_back_to_ones_other_hand_from_where_another_has_it(file, pld_ir, tmp_path):  # noqa: F811
    """All in one play: her right hand has it, he takes it and brings it elsewhere, her left hand takes it there. The script knows where it is then, as the film has it."""
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -.9, 0))
    ring = P.Torus(.035, .012, key="ring").move_to((-.2, -.35, 1.15))
    s.add(girl, boy, ring)
    s.play(P.Act(girl, {.6: {R: {"at": ring, "holds": ring}}, 1.2: {R: {"at": (-.2, -.45, 1.3)}}, 2.6: {R: {"at": "right side"}}, 3.6: {L: {"at": ring, "holds": ring}}, 4.4: {L: {"at": (.1, -.35, 1.2)}}}),
           P.Act(boy, {1.8: {R: {"at": ring, "holds": ring}}, 2.6: {R: {"at": (-.02, -.45, 1.15), "palm": "up"}}, 4.4: {R: {"at": "right side"}}}))
    s.wait(.1)
    now_ = holding.holding(ring).now()
    turn = np.array([holding.turned(now_[1], v) for v in np.eye(3)]).T
    M = _frames(values(s, tmp_path, pld_ir), "ring")
    assert np.allclose(M[-1, :3, 3], (.1, -.35, 1.2), atol=5e-3) and np.allclose(_turns(M)[-1], turn, atol=.05)


@pytest.mark.parametrize("plays", [1, 2])
def test_who_takes_a_thing_goes_round_the_hand_that_has_it(file, plays, monkeypatch):
    """In the same play and in a later one, the taker finds its hold with the giver's hand beside the thing."""
    s, girl, boy = P.Scene(), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.shift((-.1, 0, 0))  # they stand as one, so that both would have it from the same side
    ring = P.Torus(.05, .015).move_to((-.2, -.35, 1.15))
    s.add(girl, boy, ring)
    seen, find = [], stage._gripped_so
    monkeypatch.setattr(stage, "_gripped_so", lambda *a, **k: (a[0] is boy.plain and seen.append(a[11])) or find(*a, **k))
    gives, takes = P.Act(girl, {.6: {R: {"at": ring, "holds": ring}}, 1.2: {R: {"at": (-.1, -.48, 1.2)}}}), {.8 + 1.2 * (plays == 1): {R: {"at": ring, "holds": ring}}}
    s.play(gives, *([P.Act(boy, takes)] if plays == 1 else []))
    if plays == 2:
        seen.clear()
        s.play(P.Act(boy, takes))
    fingers = girl.plain.hand("right").bones_at(girl._state_now())
    assert seen[-1] is not None and len(seen[-1]) == len(skin.of_bones(fingers))
    near = np.linalg.norm(seen[-1], axis=-1)  # from the ring's middle
    assert near.min() < .06 and near.max() < .4


@pytest.mark.parametrize("ends", ["taker puts it down", "it comes back to the same hand"])
def test_the_script_has_a_thing_where_the_film_has_it_after_two_had_it_in_one_play(file, pld_ir, tmp_path, ends):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0)
    boy.rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((-.2, -.9, 0))
    ring = P.Torus(.035, .012, key="ring").move_to((-.2, -.35, 1.15))
    s.add(girl, boy, ring)
    back = ends == "it comes back to the same hand"
    gives = {.6: {R: {"at": ring, "holds": ring}}, 1.2: {R: {"at": (-.2, -.45, 1.3)}}, 2.6: {R: {"at": "right side"}}} | ({3.6: {R: {"at": ring, "holds": ring}}, 4.4: {R: {"at": (-.1, -.35, 1.2)}}} if back else {})
    takes = {1.8: {R: {"at": ring, "holds": ring}}, 2.6: {R: {"at": (-.12, -.45, 1.15), "palm": "up"}}} | ({4.4: {R: {"at": "right side"}}} if back else {3.4: {R: {"at": (-.15, -.5, 1.0), "holds": None}}, 4.2: {R: {"at": "right side"}}})
    s.play(P.Act(girl, gives), P.Act(boy, takes))
    s.wait(.1)
    now_, at = holding.holding(ring).now(), np.array(ring.get_center())
    M = _frames(values(s, tmp_path, pld_ir), "ring")
    assert np.allclose(M[-1, :3, 3], (-.1, -.35, 1.2) if back else (-.15, -.5, 1.0), atol=5e-3) and np.allclose(at, M[-1, :3, 3], atol=5e-3)
    assert np.allclose(_turns(M)[-1], np.array([holding.turned(now_[1], v) for v in np.eye(3)]).T, atol=.05)


def test_a_things_middle_is_aimed_over_another_thing(file):
    """Its weight is elsewhere than its middle; the place is another thing's, beside that, and the figure stands turned."""
    s, girl = P.Scene(), P.Figure(file, alive=0)
    girl.shift((1, .5, 0)).rotate(.5, axis=(0, 0, 1))
    A, b = girl._stands_at()
    at = lambda *p: tuple(float(v) for v in A @ np.array(p) + b)  # noqa: E731
    club = P.Group(P.Sphere(radius=.03), P.Cylinder(radius=.006, height=.16, direction=(1, 0, 0)).shift((-.08, 0, 0))).shift(at(-.2, -.38, 1.1))
    cup = P.Cylinder(radius=.03, height=.08).move_to(at(-.05, -.4, 1.0))
    s.add(girl, club, cup)
    middle = np.array(club.get_center())
    s.play(P.Act(girl, {.8: {R: {"at": club, "holds": club}}, 1.6: {R: {"at": cup, "by": (0, 0, .15), "with": tuple(middle), "aims": "down"}}}))
    of = holding.holding(club)
    assert np.allclose(club.get_center(), np.add(cup.get_center(), A @ (0, 0, .15)), atol=5e-3)
    way = np.array(holding.turned(of.now()[1], tuple(-stage.Figure._weight_of(of))))
    assert np.allclose(way / np.linalg.norm(way), (0, 0, -1), atol=.03)


def test_a_limb_sets_out_no_sooner_for_having_given_something(file):
    """Told to take half a second for each change, it still does, long after the other has what it held out."""
    s, it, girl = P.Scene(fps=FPS), claw(), P.Figure(file, alive=0)
    ball = P.Sphere(radius=.03).move_to((.05, -1.05, 1.0))
    out = np.array((.05, -.95, 1.1))
    girl.shift(out - (-.2, -.4, 1.1))
    s.add(it, girl, ball)
    F, seen = it.plain, []
    ways = F.ways
    F.ways = lambda *a, **k: seen.append(ways(*a, **k)) or seen[-1]
    s.play(P.Act(it, {.8: {"claw": {"at": ball, "holds": ball}}, 1.4: {"claw": {"at": tuple(out)}}, 5.0: {"claw": {"at": (.1, -.7, 1.5)}}}, within=.5), P.Act(girl, {2.2: {R: {"at": ball, "holds": ball}}}))
    last = [w for c, w in seen[-1].items() if c[0] == "claw" and isinstance(c[1], tuple) and c[1][0] == "on" and w(5.0) > .99]
    assert last and all(w(4.4) < 1e-6 for w in last)


def test_a_tool_is_drawn_back_by_itself_before_it_hits(file, pld_ir, tmp_path):  # noqa: F811
    """Its face looks to the front as it is raised, for a blow that comes down, and up for one to a wall; and as it was told where a pose says it."""
    ways = {"down": (0, 0, -1), "forward": (0, -1, 0)}
    for k, (raised, hit, back) in enumerate(((None, "down", (0, -1, 0)), (None, "forward", (0, 0, 1)), ("down", "down", None))):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        hammer = P.Group(P.Cylinder(radius=.008, height=.16, direction=(1, 0, 0)), P.Box(.03, .03, .06, key="hammer").shift((.08, 0, 0))).move_to((-.2, -.38, 1.1))
        face = tuple(hammer[1].get_center() + (0, 0, .03))
        s.add(girl, hammer)
        s.play(P.Act(girl, {.8: {R: {"at": hammer, "holds": hammer}}, 1.6: {R: {"at": (-.2, -.3, 1.3)} | ({"with": face, "aims": raised} if raised else {})},
                            2.2: {R: {"at": (-.15, -.42, 1.2), "with": face, "aims": hit, "hits": 1}}}))
        (tmp_path / str(k)).mkdir()
        looks = _turns(_frames(values(s, tmp_path / str(k), pld_ir), "hammer"))[:, :, 2]  # its face, up as it lies
        to = np.array(ways[hit], float)
        assert np.allclose(looks[round(2.2 * FPS)], to, atol=.02)
        want = np.cos(stage.WINDS) * to + np.sin(stage.WINDS) * np.array(back, float) if back else to
        assert np.allclose(looks[round(1.75 * FPS)], want, atol=.06), (raised, hit, looks[round(1.75 * FPS)], want)


def test_what_lies_on_a_table_goes_up_into_the_palm_as_it_is_lifted_and_down_again(file, pld_ir, tmp_path):  # noqa: F811
    """A hand comes on it from above with bent fingers; it is at the places that are said all the same, by the script and in the film, and lies down flat, in an act of its own too."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    table, rod = P.Box(.9, .5, .04).move_to((-.1, -.5, .93)), P.Cylinder(radius=.011, height=.24, direction=(1, 0, 0), key="rod").move_to((-.2, -.4, .963))
    s.add(girl, table, rod)
    lay, up, there = (np.array(v) for v in ((-.2, -.4, .963), (-.18, -.36, 1.2), (-.14, -.42, .963)))
    of, slid = holding.holding(rod), lambda: holding.now([of._value(1, holding.SLID, i) for i in range(3)], "how far it is up")
    s.play(P.Act(girl, {1.0: {R: {"at": rod, "holds": rod}}, 2.0: {R: {"at": tuple(up)}}, 2.8: {R: {"at": tuple(up + (.05, 0, 0))}}}))
    assert np.linalg.norm(slid()) > .01 and np.allclose(rod.get_center(), up + (.05, 0, 0), atol=2e-3)
    s.play(P.Act(girl, {1.0: {R: {"at": tuple(there), "holds": None}}, 1.8: {R: {"at": "right side"}}}))
    assert not slid().any() and np.allclose(rod.get_center(), there, atol=2e-3)
    M = _frames(values(s, tmp_path, pld_ir), "rod")
    p, turns = M[:, :3, 3], _turns(M)
    assert np.allclose(p[:round(1.0 * FPS)], lay, atol=1e-6) and np.allclose(p[round(2.0 * FPS) + 1], up, atol=6e-3) and np.allclose(p[-1], there, atol=2e-3) and np.allclose(turns[-1], turns[0], atol=.02)
    assert p[:, 2].min() > lay[2] - 2e-3 and np.linalg.norm(np.diff(p, 2, axis=0), axis=1).max() < .05  # nothing of it is sudden


def test_what_a_hand_has_comes_along_as_the_figure_walks(file):
    """A pose that takes a thing where it lies says nothing of where it is once the figure walks: before the body, as it was, and not behind it in the scene."""
    s, girl, can = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Box(.06, .06, .08).move_to((-.2, -.25, 1.0))
    s.add(girl, can)
    s.play(P.Walk(girl, (1.5, 0, 0)), P.Act(girl, {0: {R: {"at": can, "holds": can}}}))
    A, b = girl._stands_at()
    assert np.allclose(np.linalg.solve(A, can.get_center() - b), (-.2, -.25, 1.0), atol=.03)
    s.play(P.Walk(girl, (1.5, 1.2, 0)))  # and in a play that says nothing of it
    A, b = girl._stands_at()
    assert np.linalg.norm(np.linalg.solve(A, can.get_center() - b) - (-.2, -.25, 1.0)) < .1


def test_any_place_on_a_round_rim_does_at_a_mouth(file):
    """She drinks from the side of a mug that is handy, whichever was named; from a box, by the edge that was; and one that has it already, by which is best as she has it."""
    for round_ in (True, False):
        s, girl = P.Scene(), P.Figure(file, alive=0)
        at = np.array((-.2, -.38, 1.1))
        mug = (P.Cylinder(radius=.03, height=.09) if round_ else P.Box(.06, .06, .09)).move_to(at)
        rim = at + (0, -.03, .045)  # the far side, which comes to her mouth only as the hand goes round behind it
        s.add(girl, mug)
        s.play(P.Act(girl, {.8: {R: {"at": mug, "holds": mug}}, 1.6: {R: {"at": "mouth", "with": tuple(rim), "aims": {"up": 1, "back": .5}}}}))
        off = np.array(holding.moved(holding.back(holding.holding(mug).now()), tuple(float(v) for v in girl["mouth"].get_center())), float) - at
        if not round_:
            assert np.allclose(off, rim - at, atol=4e-3)
            continue
        assert abs(np.hypot(*off[:2]) - .03) < 4e-3 and abs(off[2] - .045) < 4e-3 and off[1] > -.028, off
    s, girl = P.Scene(), P.Figure(file, alive=0)
    mug = P.Cylinder(radius=.03, height=.09).move_to(at)
    s.add(girl, mug)
    s.play(P.Act(girl, {.8: {R: {"at": mug, "holds": mug}}}))
    s.play(P.Act(girl, {.8: {R: {"at": "mouth", "with": tuple(rim), "aims": {"up": 1, "back": .5}}}}))
    off = np.array(holding.moved(holding.back(holding.holding(mug).now()), tuple(float(v) for v in girl["mouth"].get_center())), float) - at
    assert abs(np.hypot(*off[:2]) - .03) < 4e-3, off
    up = lambda: holding.turned(holding.holding(mug).now()[1], (0.0, 0.0, 1.0))[2]  # noqa: E731
    assert up() < .95
    s.play(P.Act(girl, {.8: {R: {"at": (-.15, -.35, 1.15)}}}))
    assert up() > .99 and np.allclose(mug.get_center(), (-.15, -.35, 1.15), atol=4e-3)  # and nobody goes on holding it tipped


def test_the_places_round_a_rim_are_found_whatever_handle_it_has():
    wall, handle = skin.of(P.Cylinder(radius=.03, height=.09)), skin.of(P.Torus(.025, .006).rotate(np.pi / 2, axis=(1, 0, 0)).shift((.04, 0, .02)))
    mug, some = np.concatenate([wall, handle]), None
    for at in ((0, .03, .045), (-.03, 0, .01)):
        some = skin.rim_round(mug, at)
        assert len(some) == 8 and np.allclose(some[0], at) and np.allclose(some.mean(0), (0, 0, at[2]), atol=1e-3)
    assert len(skin.rim_round(skin.of(P.Box(.06, .06, .09)), (0, .03, .045))) == 1  # a square one has no other like it
    assert len(skin.rim_round(skin.of(P.Cylinder(radius=.004, height=.2)), (0, .004, .1))) == 1  # and a pen's point is a point


def heron():
    """A bird with a long neck on two legs, whose bill is on its head."""
    neck = {f"neck {i}": (f"neck {i - 1}" if i else "body", (0, -.12 - .02 * i, .6 + .08 * i)) for i in range(4)}
    legs = {f"{s} {k}": (up and f"{s} {up}" or "body", (x * .06, y, z)) for s, x in (("L", 1), ("R", -1)) for k, up, y, z in (("leg", None, .02, .5), ("shin", "leg", .05, .27), ("foot", "shin", 0, .03))}
    return P.Figure.made("heron", {"body": (0, 0, .55), **neck, "head": ("neck 3", (0, -.2, .92)), **legs}, parts={"head": P.Sphere((0, -.2, .94), .04), **{n: P.Sphere(at, .02) for n, (_, at) in legs.items() if "foot" in n}}, eyes={"left": ("head", .03, -.23, .95), "right": ("head", -.03, -.23, .95)},
                         body={"hips": "body", "neck": [(n, .25) for n in neck], "head": [("head", 1.0)], "leg": "* leg", "shin": "* shin", "foot": "* foot"}, places={"bill": ("head", 0, -.36, .93), "nape": ("neck 1", 0, -.1, .7)}, alive=0)


@pytest.mark.parametrize("who, part, by", [("girl", "mouth", (.1, -.35, -.35)), ("heron", "bill", (.1, -.1, -.80)), ("heron", "bill", (-.35, .15, -.25))])
def test_a_place_of_the_head_goes_to_a_thing_and_the_feet_stay(who, part, by, file, pld_ir, tmp_path):  # noqa: F811
    s, f = P.Scene(fps=FPS), heron() if who == "heron" else P.Figure(file, alive=0)
    f.shift((1, 2, 0)).rotate(.5, axis=(0, 0, 1))
    A, b = f._stands_at()
    F = f.plain
    seed = P.Sphere(tuple(A @ (F.own_places[part](F._at_rest)[0] + by) + b), .004, key="seed")
    s.add(f, seed)
    s.play(P.Act(f, {1.2: {"gaze": seed, "head": {"at": seed, "with": part}}, 1.4: {"head": {"nod": .1}}}))
    got = lambda *what: np.array([np.asarray(f[w].get_center()) for w in what])  # noqa: E731
    assert np.linalg.norm(got(part)[0] - np.asarray(seed.get_center())) < .012  # its near side
    s.play(P.Act(f, {1.0: {"head": None}}))
    assert np.linalg.norm(got(part)[0] - np.asarray(seed.get_center())) > .2
    rows = values(s, tmp_path, pld_ir)
    at = _frames(rows, f"at {part}")[:, :3, 3]
    off = np.linalg.norm(at - np.asarray(seed.get_center()), axis=1)
    assert off[round(1.35 * FPS):round(1.4 * FPS)].max() < .010 and off[-1] > .2 and np.linalg.norm(np.diff(at, axis=0), axis=1).max() * FPS < 3.0  # as the engine has it, and with no jump
    feet = [_frames(rows, n) for n in rows[0] if "foot" in n]
    assert len(feet) == 2 * (who == "heron") and all(np.allclose(m, m[0], atol=2e-3) for m in feet)


def test_a_head_says_what_of_it_goes_there_and_where(file):
    girl, bird, seed = P.Figure(file), heron(), P.Sphere((0, -.5, 1), .01)
    with pytest.raises(ValueError, match="one of its places, bill"):
        bird.pose({"head": {"at": seed, "with": "nape"}})
    assert any("bill" in w[1] for w in bird.pose({"head": {"at": seed}}) if isinstance(w[1], tuple))  # the only one it has
    with pytest.raises(ValueError, match="the hand come to the head"):
        girl.pose({"head": {"at": "left hand"}})
    with pytest.raises(ValueError, match="`with` goes with"):
        girl.pose({"head": {"with": "mouth"}})


@pytest.mark.parametrize("tool", [True, False])
def test_a_tool_springs_back_from_what_it_hit_and_a_fist_stays(tool, file):
    """A moment after the blow it is above the nail, and stays there; a hand that has nothing in it lies where it hit."""
    nail, end, high = (-.2, -.42, 1.02), (-.155, -.4, .99), []
    for hits in (0, 1):
        s, girl = P.Scene(), P.Figure(file, alive=0)
        bar = P.Cylinder(radius=.01, height=.2, direction=(1, 0, 0)).move_to((-.25, -.4, 1.0))
        s.add(girl, bar)
        s.play(P.Act(girl, {**({.8: {R: {"at": bar, "holds": bar}}} if tool else {}), 1.8: {R: {"at": nail, "hits": hits, **({"with": end, "aims": "down"} if tool else {"fist": 1})}}}))
        there = np.asarray((bar if tool else girl[R]).get_center())
        s.play(P.Act(girl, {.5: {"head": {"nod": .1}}}))
        now = np.asarray((bar if tool else girl[R]).get_center())
        assert np.allclose(now, there, atol=.01), (hits, now, there)
        high.append(there[2])
    rises = high[1] - high[0]
    assert .02 < rises < .10 if tool else abs(rises) < .005, high


def test_a_hammer_that_springs_back_stays_level(file, pld_ir, tmp_path):  # noqa: F811
    """Its head goes up from the nail a little farther than the hand with the handle, which doesn't sink."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    hammer = P.Group(P.Cylinder(radius=.008, height=.16, direction=(1, 0, 0)), P.Box(.03, .03, .06, key="hammer").shift((.08, 0, 0))).move_to((-.2, -.38, 1.1))
    s.add(girl, hammer)
    s.play(P.Act(girl, {.8: {R: {"at": hammer, "holds": hammer}}, 2.0: {R: {"at": (-.15, -.42, 1.2), "with": tuple(hammer[1].get_center() + (0, 0, .03)), "aims": "down", "hits": 1}}, 3.4: {"head": {"nod": .1}}}))
    rows = values(s, tmp_path, pld_ir)
    k, hand = round(2.0 * FPS), spots(rows, girl, R)
    looks = _turns(_frames(rows, "hammer"))[:, :, 2]
    assert looks[k, 2] < -.99 and (looks[k + 8:k + 30, 2] < -.95).all() and (hand[k + 6:k + 30, 2] > hand[k, 2] - .002).all(), (looks[k:k + 30, 2], hand[k:k + 30, 2] - hand[k, 2])


def test_a_hand_that_is_told_again_to_have_hold_of_a_thing_stays_on_it(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    block = P.Box(.14, .14, .07).move_to((.12, -.38, 1.0))
    s.add(girl, block)
    girl[L]
    so = {L: {"at": block, "hold": 1}}
    s.play(P.Act(girl, {.6: so, 1.8: {"head": {"nod": .1}}, 2.4: so, 3.2: {"head": {"nod": 0}}}))
    at = spots(values(s, tmp_path, pld_ir), girl, L)[round(1.5 * FPS):]
    assert np.ptp(at, 0).max() < .01, np.ptp(at, 0)


def test_a_second_hand_that_joins_in_the_same_act_bears_the_thing_too(file, monkeypatch):
    """It has the thing with the other's hand and doesn't lean on it, as it would on what stays."""
    seen, was = [], stage.grasp.found
    monkeypatch.setattr(stage, "_kept", lambda what, by, make, texts=(): make())
    monkeypatch.setattr(stage.grasp, "found", lambda *a, **k: seen.append((a[15], a[14])) or was(*a, **k))
    s, girl = P.Scene(), P.Figure(file, alive=0)
    cup = P.Cylinder(radius=.035, height=.09).move_to((-.1, -.38, 1.0))
    s.add(girl, cup)
    s.play(P.Act(girl, {.6: {R: {"at": cup, "holds": cup}}, 1.4: {L: {"at": cup, "hold": 1}}}))
    assert not seen[-1][0] and seen[-1][1] is not None  # and where the arm has it easily counts
    seen.clear()
    s.play(P.Act(girl, {.6: {R: {"at": (-.1, -.38, 1.0), "holds": None}, L: None}, 1.6: {L: {"at": cup, "hold": 1}}}))
    assert seen[-1][0]


def test_a_second_hand_goes_along_to_the_mouth_with_its_arm_out_of_the_body(file, pld_ir, tmp_path):  # noqa: F811
    """Its elbow is told anew wherever the other hand brings what both have: neither at the belly nor at the mouth nor between does the arm go through the trunk."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    cup = P.Cylinder(radius=.035, height=.09).move_to((-.1, -.38, 1.0))
    s.add(girl, cup)
    act = P.Act(girl, {.6: {R: {"at": cup, "holds": cup}}, 1.4: {L: {"at": cup, "hold": 1}}, 2.4: {R: {"at": "mouth", "with": (-.1, -.345, 1.045), "aims": {"up": 1, "back": .5}}}, 3.4: {R: {"at": (-.05, -.35, 1.0)}}})
    said = []
    was = stage.Figure._elbow_goes
    with pytest.MonkeyPatch.context() as m:
        m.setattr(stage.Figure, "_elbow_goes", lambda self, hand, shape, S, wrist, turn, t: said.append((hand, t, self._arm_there(hand, shape, S, wrist + turn @ (.65 * stage.grasp._long(shape), 0, 0)), wrist, was(self, hand, shape, S, wrist, turn, t))) or said[-1][-1])
        s.play(act)
    left = {t: rest for hand, t, *rest in said if hand == L}
    assert {2.4, 3.4} <= {round(t, 3) for t in left}
    for t, ((shoulder, out, long, balls, *_), wrist, says) in left.items():
        way = np.array([says[f"left elbow", k] for k in "xyz"]) * (1, -1, 1)
        d, far = (wrist - shoulder) / np.linalg.norm(wrist - shoulder), min(np.linalg.norm(wrist - shoulder), .999 * sum(long))
        way = way if way.any() else out
        way = way - way @ d * d
        lean = np.arccos((long[0] ** 2 + far ** 2 - long[1] ** 2) / (2 * long[0] * far))
        elbow = shoulder + long[0] * (d * np.cos(lean) + way / np.linalg.norm(way) * np.sin(lean))
        assert all(np.linalg.norm(elbow - p) > .9 * r for *p, r in balls), (t, elbow)


def test_a_thing_is_taken_for_where_it_goes_until_another_has_it(file, monkeypatch):
    """What the giver's hand does later, at its neck, counts nothing of how it takes what it gives."""
    seen = []
    monkeypatch.setattr(stage, "_kept", lambda what, by, make, texts=(): make())
    was = stage.Figure._used
    monkeypatch.setattr(stage.Figure, "_used", lambda self, hand, thing, shape, t, until, *a, **k: seen.append((hand, t, until)) or was(self, hand, thing, shape, t, until, *a, **k))
    s, boy, girl = P.Scene(), P.Figure(file, alive=0, key="boy").rotate(.7, axis=P.OUT).shift((-.4, 0, 0)), P.Figure(file, alive=0, key="girl").rotate(-.7, axis=P.OUT).shift((.4, 0, 0))
    cup = P.Cylinder(radius=.035, height=.09).move_to((-.2, -.4, 1.0))
    s.add(boy, girl, cup)
    s.play(P.Act(girl, {2.2: {R: {"at": cup, "holds": cup}}}), P.Act(boy, {.8: {R: {"at": cup, "holds": cup}}, 1.6: {R: {"gives": girl}}, 3.2: {R: {"at": "forehead"}}}))
    gave = [until for hand, t, until in seen if t == .8]
    assert gave and 2.0 < min(gave) < 3.0, seen


def test_a_hammer_goes_up_all_the_way_from_one_blow_to_the_next(file, pld_ir, tmp_path):  # noqa: F811
    """It springs back and goes on up from there; it doesn't wait over the nail."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    hammer = P.Group(P.Cylinder(radius=.008, height=.16, direction=(1, 0, 0)), P.Box(.03, .03, .06, key="hammer").shift((.08, 0, 0))).move_to((-.2, -.38, 1.1))
    s.add(girl, hammer)
    hit = {R: {"at": (-.15, -.42, 1.05), "with": tuple(hammer[1].get_center() + (0, 0, .03)), "aims": "down", "hits": 1}}
    s.play(P.Act(girl, {.8: {R: {"at": hammer, "holds": hammer}}, 2.0: hit, 3.3: hit}))
    high = spots(values(s, tmp_path, pld_ir), girl, R)[round(2.0 * FPS):round(3.25 * FPS), 2]
    top = int(np.argmax(high))
    rises = np.diff(high[round(.25 * FPS):top - round(.1 * FPS)])
    assert high[top] > high[0] + .1 and (rises > 1e-4).all(), rises


def test_the_head_stays_over_the_work_as_a_hammer_goes_up_and_down(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    head = P.Box(.036, .085, .032, key="head").shift((-.18, -.45, 1.0))
    hammer = P.Group(P.Cylinder(radius=.011, height=.25, direction=(1, 0, 0)).shift((-.31, -.45, 1.0)), head)
    s.add(girl, hammer)
    peg = (-.03, -.44, 1.08)
    hit = {R: {"at": peg, "with": (-.18, -.49, 1.0), "aims": "down", "hits": 1}}
    s.play(P.Act(girl, {.2: {"gaze": {"at": peg, "head": .3}}, .8: {R: {"at": hammer, "holds": hammer}}, 2.0: hit, 2.9: hit}))
    girl["head"]
    girl[R]
    r = values(s, tmp_path, pld_ir)
    high = spots(r, girl, "head")[round(2.0 * FPS):round(2.95 * FPS), 2]
    hand = spots(r, girl, R)[round(2.0 * FPS):round(2.95 * FPS), 2]
    assert np.ptp(high) < .025 < .1 < np.ptp(hand), (np.ptp(high), np.ptp(hand))
