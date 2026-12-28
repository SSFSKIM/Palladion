"""Drawings that read an acting figure, without a second animation."""
import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401
from palladion.rig.tests.test_figure import values

from .test_made import arm
from .test_stage import file  # noqa: F401


def marker(key, xyz):
    mark = P.Box(.01, .01, .01, key=key)
    mark.node.translation = tuple(xyz)
    return mark


def positions(rows, key):
    return np.array([[float.fromhex(v) for v in row[key]["world"][12:15]] for row in rows])


def test_live_even_before_the_first_act():
    f = arm()[0]
    frame = P.frame_of(f["boom"])
    assert all(isinstance(v, X.Expr) for v in (*frame.origin, *frame.x, *frame.y, *frame.z))
    assert isinstance(f.control("swing"), X.Expr)
    with pytest.raises(KeyError, match="swung"):
        f.control("swung")


def test_named_control_is_a_number_not_a_pose(file):  # noqa: F811
    f = P.Figure(file)
    assert isinstance(f.control("blink"), X.Expr)
    assert isinstance(f.control("left eye", "narrow"), X.Expr)
    with pytest.raises(KeyError, match="eye"):
        f.control("eyeSquint")  # a pair, which may act separately
    with pytest.raises(KeyError, match="typo"):
        f.control("left eye", "typo")


def test_frame_follows_the_solved_part_and_its_ancestors(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=20)
    f = arm(alive=0)[0]
    part = f["stick"]
    a = P.frame_of(part)
    offset = (.07, -.08, .13)
    parent = P.Group(f).scale(1.2, about_point=P.ORIGIN).rotate(.55, axis=P.OUT).shift((1, 2, .3))
    s.add(parent, marker("point", a.point(offset)), marker("vector", a.vector(offset)), marker("drive", (f.control("swing"), 0, 0)))
    s.play(P.Act(f, {(.1, .7): {"swing": .8, "hook": {"at": (.7, 1.3, 1.)}}}))
    s.play(P.Act(f, {.5: {"swing": -.4}}))
    s.wait(.15)
    rows = values(s, tmp_path, pld_ir)
    matrices = np.array([[float.fromhex(v) for v in row["at stick"]["world"]] for row in rows]).reshape(-1, 4, 4)
    for name, w in (("point", 1.), ("vector", 0.)):
        expected = np.array([*offset, w]) @ matrices[:, :, :3]
        assert np.ptp(expected, axis=0).max() > .01
        assert np.allclose(positions(rows, name), expected, atol=2e-6)
    swing = positions(rows, "drive")[:, 0]
    assert swing.max() > .7 and swing[-1] == pytest.approx(-.4)


def test_scripted_blink_joins_a_later_act_without_changing_the_other_side(file, pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=40)
    f = P.Figure(file, alive=0)
    lids = f.control("blink")
    left = f.control("left eye", "narrow")
    right = f.control("right eye", "narrow")
    s.add(f, marker("lids", (lids, left, right)))
    s.play(P.Act(f, {.3: {"blink": .25}, 1.: {"left eye": {"narrow": .6}}}, blinks=(.65,)))
    s.wait(.25)
    blink, l, r = positions(values(s, tmp_path, pld_ir), "lids").T
    assert blink.max() > .94 and blink[-1] == pytest.approx(.25)
    assert l[-1] == pytest.approx(.6)
    assert np.allclose(r, 0)


def test_copy_does_not_listen_to_the_original(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=20)
    f = arm(alive=0)[0]
    x = f.control("swing")
    other = f.copy()
    s.add(f, other, marker("both", (x, other.control("swing"), 0)))
    s.play(P.Act(f, {.4: {"swing": .6}}), P.Act(other, {.4: {"swing": -.3}}))
    s.wait(.2)
    assert np.allclose(positions(values(s, tmp_path, pld_ir), "both")[-1], (.6, -.3, 0))


@pytest.mark.parametrize("group", [P.Group, P.VGroup])
def test_a_selection_has_no_frame_of_its_own(group):
    with pytest.raises(TypeError, match="member|owner"):
        P.frame_of(group())


def test_a_plain_read_freezes_the_drive_at_this_line_not_its_start(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=20)
    f = arm(alive=0)[0]
    moving = marker("moving", (f.control("swing"), 0, 0))
    s.add(f, moving)
    s.play(P.Act(f, {.4: {"swing": .7}}))
    here = moving.get_center()
    s.add(marker("held", here))
    s.play(P.Act(f, {.4: {"swing": -.2}}))
    s.wait(.1)
    rows = values(s, tmp_path, pld_ir)
    assert np.allclose(here, (.7, 0, 0))
    assert np.allclose(positions(rows, "held")[-1], here)
    assert positions(rows, "moving")[-1, 0] == pytest.approx(-.2)


def test_a_drive_can_be_all_that_reaches_the_scene(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=20)
    f = arm(alive=0)[0]
    x = f.control("swing")
    f.set_pose({"swing": .6})
    other = f.copy().set_pose({"swing": -.3})
    s.add(marker("both", (x, other.control("swing"), 0)))
    s.wait(.1)
    rows = values(s, tmp_path, pld_ir)
    assert np.allclose(positions(rows, "both"), (.6, -.3, 0))
    assert "rig" not in rows[0]


def test_a_walk_adds_to_the_authored_drive(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=40)
    f = P.Figure.made("spring", {"foot": (0, 0, 0), "top": ("foot", (0, 0, .3))},
                      parts={"foot": P.Box(.2, .2, .1)}, own={"folds": ["top move.z -.15"]},
                      goes={"hops": {"each": .4, "high": .2, "with": "folds"}}, alive=0)
    f.set_pose({"folds": .2})
    s.add(f, marker("drive", (f.control("folds"), 0, 0)))
    f["top"], f["foot"]  # compare the drive to the solved distance between the bones
    s.play(P.Walk(f, to=(0, -1.2), before=0))
    s.wait(.6)  # in which its foot unfolds again
    rows = values(s, tmp_path, pld_ir)
    folds = positions(rows, "drive")[:, 0]
    height = (positions(rows, "at top") - positions(rows, "at foot"))[:, 2]
    assert np.ptp(height) > .06
    assert np.allclose(height, .3 - .15 * folds, atol=2e-6)
    assert folds[-1] == pytest.approx(.2)


def test_blink_on_a_figure_without_eyes_ignores_gaze_closure(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=40)
    f = P.Figure.made("switch", {"button": (0, 0, 0)}, parts={"button": P.Box()},
                      face={"eyeBlink": ["button move.x 1"]}, alive=0)
    f.set_pose({"blink": .1})
    s.add(f, marker("drive", (f.control("blink"), 0, 0)))
    s.play(P.Act(f, {1.: {"blink": .1}}, blinks=(.5,)))
    rows = values(s, tmp_path, pld_ir)
    button = positions(rows, "at button, as built")[:, 0]
    assert np.allclose(button, .1)
    assert np.allclose(positions(rows, "drive")[:, 0], button)


def test_a_solved_frame_needs_the_rig_on_the_scene():
    s = P.Scene(fps=20)
    f = arm(alive=0)[0]
    boom = P.frame_of(f["boom"])
    f.set_pose({"swing": .6})
    s.add(marker("axis", boom.x))
    s.wait(.1)
    with pytest.raises(ValueError, match="add.*figure"):
        s.to_wire()


def test_a_copy_after_a_play_can_have_its_own_later_act(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=20)
    f = arm(alive=0)[0]
    x = f.control("swing")
    s.add(f)
    s.play(P.Act(f, {.4: {"swing": .6}}))
    other = f.copy()
    s.add(other, marker("both", (x, other.control("swing"), 0)))
    s.play(P.Act(other, {.4: {"swing": -.3}}))
    s.wait(.1)
    both = positions(values(s, tmp_path, pld_ir), "both")
    assert np.allclose(both[-1], (.6, -.3, 0))
    assert np.allclose(both[8], (.6, .6, 0))


@pytest.mark.parametrize("late_part", [False, True])
def test_a_copy_after_a_play_solves_its_own_frame_and_drive(late_part, pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=20)
    f = P.Figure.made("switch", {"button": (0, 0, 0)}, parts={"button": P.Box()},
                      own={"swing": ["button move.x 1", "button turn.z 1"]}, alive=0)
    s.add(f)
    if not late_part:
        f["button"]
    s.play(P.Act(f, {.4: {"swing": .6}}))
    if late_part:
        f["button"]  # declared after the first play took its account of the figure
    other = f.copy()
    frame = P.frame_of(other["button"])
    s.add(other, marker("origin", frame.origin), marker("axis", frame.x),
          marker("drives", (f.control("swing"), other.control("swing"), 0)))
    s.play(P.Act(other, {.4: {"swing": -.5}}))
    s.wait(.1)
    rows = values(s, tmp_path, pld_ir)[8:]
    original, copy, _ = positions(rows, "drives").T
    assert np.allclose(original, .6)
    assert np.allclose(copy[[0, -1]], (.6, -.5))
    assert np.allclose(positions(rows, "origin")[:, 0], copy, atol=2e-6)
    assert np.allclose(positions(rows, "axis")[:, :2].T, [np.cos(copy), np.sin(copy)], atol=2e-6)


def test_a_line_cannot_change_an_offstage_drive_in_earlier_frames(pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=20)
    f = arm(alive=0)[0]
    s.add(marker("drive", (f.control("swing"), 0, 0)))
    s.wait(.5)
    f.set_pose({"swing": .8})
    s.wait(.5)
    rows = values(s, tmp_path, pld_ir)
    assert "rig" not in rows[0]
    swing = positions(rows, "drive")[:, 0]
    assert np.allclose(swing[:10], 0)
    assert np.allclose(swing[10:], .8)


@pytest.mark.parametrize("animated", [False, True])
def test_a_plain_read_sees_the_pose_edit_at_this_line(animated, pld_ir, tmp_path):  # noqa: F811
    s = P.Scene(fps=20)
    f = arm(alive=0)[0]
    moving = marker("drive", (f.control("swing"), 0, 0))
    s.add(f, moving)
    if animated:
        s.play(f.animate.set_pose({"swing": .6}))
    else:
        s.wait(.5)
        f.set_pose({"swing": .6})
    here = moving.get_center()
    s.wait(.1)
    assert np.allclose(here, (.6, 0, 0))
    assert np.allclose(positions(values(s, tmp_path, pld_ir), "drive")[-1], here)
