"""An arm keeps out of what stands about its figure (`figures/clear.py`)."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import clear, skin
from palladion.rig.tests.test_figure import values

from .test_stage import spots
from .test_uses import file  # noqa: F401  (a fixture)

FPS, R = 20, "right hand"


def _through(rows, girl, side, middle, size, thick=.0) -> float:
    """How deep the lower arm of a side is in a box at most, over a film."""
    e, w = (spots(rows, girl, f"{side} {p}") for p in ("elbow", "hand"))
    p = e[:, None] + (w - e)[:, None] * np.linspace(0, 1, 15)[None, :, None]
    return float((np.asarray(size) / 2 + thick - np.abs(p - middle)).min(-1).max())


def test_pieces_and_boxes():
    top, leg = skin.of_box((1, .5, .02)), skin.of_box((.03, .03, .4)) + (.9, .4, -.45)
    assert len(clear.pieces(np.concatenate([top, leg]))) == 2 and len(clear.pieces(top)) == 1
    two = clear.boxes(np.concatenate([top, leg]), np.eye(3))
    assert np.allclose(two[0][2], (1, .5, .02), atol=1e-3) and np.allclose(two[1][0], (.9, .4, -.45), atol=1e-3)
    assert clear.depth(np.array([(0, 0, -.4)]), two[0])[0] < 0  # the space between the legs of a table is free
    c, s = np.cos(.5), np.sin(.5)
    turn = np.array([(c, -s, 0), (s, c, 0), (0, 0, 1)])
    (middle, _, half), = clear.boxes(top @ turn.T + 1, turn)
    assert np.allclose(half, (1, .5, .02), atol=1e-3) and np.allclose(middle, 1, atol=1e-6)  # in its own ways, not the scene's


def test_an_elbow_goes_round_only_as_far_as_it_has_to():
    shoulder, wrist = np.array((0, 0, 1.3)), np.array((0, -.42, 1.0))
    elbow = np.array((0, -.12, 1.0))  # it hangs
    board = np.array((0, -.3, .98)), np.eye(3), np.array((.6, .25, .02))
    by, at, left = clear.goes_round(shoulder, elbow, wrist, [board], .03, .09, np.array((0, 0, 1.)), np.array((1., 0, 0)))
    assert .1 < abs(by) < clear.ROUND[0] and left < clear.GIVES * .09 and at[0] < .02  # out to its own side
    assert abs(np.linalg.norm(at - shoulder) - np.linalg.norm(elbow - shoulder)) < 1e-9
    free = clear.goes_round(shoulder, elbow, wrist, [(np.array((0, 3, 0)), np.eye(3), np.ones(3))], .03, .09, np.array((0, 0, 1.)), np.array((1., 0, 0)))
    assert abs(free[0]) < 1e-9


def test_a_hand_that_goes_down_beside_a_table_goes_over_its_edge(file, pld_ir, tmp_path):  # noqa: F811
    """What it does by itself; a ghost's goes through."""
    deep = []
    for ghost in (False, True):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        middle, size = np.array((0, -.42, .78)), (1.2, .5, .04)
        s.add(girl, P.Box(*size).move_to(middle))
        girl[R], girl["right elbow"]
        if ghost:
            girl.keep_off(None)
        s.play(P.Act(girl, {0: {R: {"at": (-.2, -.42, .95)}}, 1.0: {R: {"at": (-.2, -.30, .55)}}}))
        rows = values(s, tmp_path, pld_ir)
        deep.append(_through(rows, girl, "right", middle, size))
        assert np.linalg.norm(spots(rows, girl, R)[-1] - (-.2, -.30, .55)) < .12
    assert deep[0] < .008 and deep[1] > .012


def test_nothing_that_it_is_in_and_nothing_small_is_in_its_way(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    room, cup, table, far = P.Box(6, 6, 3).move_to((0, 0, 1.4)), P.Cylinder(radius=.03, height=.1).move_to((0, -.4, 1)), P.Box(1, .4, .04).move_to((0, -.5, .8)), P.Box(1, 1, 1).move_to((9, 0, 0))
    s.add(girl, room, cup, table, far)
    about = girl._stands_about(np.array([(0, 0, 1.2)]), 1.0)
    assert [m for m, _ in about] == [table]
    girl.keep_off(cup)
    assert [m for m, _ in girl._stands_about(np.array([(0, 0, 1.2)]), 1.0)] == [cup, table]


def test_a_hand_told_to_be_in_a_wall_is_said(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, P.Box(2, .6, 2).move_to((0, -.62, 1)))
    with pytest.warns(clear.InTheWayWarning, match="right arm is .* deep in") as told:
        s.play(P.Act(girl, {1.0: {R: {"at": (-.15, -.5, 1.0)}}}))
    assert len(told) == 1 and told[0].filename == __file__
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, P.Box(2, .6, 2).move_to((0, -.62, 1)))
    with warnings.catch_warnings():
        warnings.simplefilter("error", clear.InTheWayWarning)
        s.play(P.Act(girl, {1.0: {"head": {"nod": .1}}}))
