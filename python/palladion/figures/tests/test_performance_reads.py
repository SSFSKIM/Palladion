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
