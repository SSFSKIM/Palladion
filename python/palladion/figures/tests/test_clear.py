"""An arm keeps out of what stands about its figure (`figures/clear.py`)."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import clear, skin, stage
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
    two = [box for box, _ in clear.boxes(clear.pieces(np.concatenate([top, leg])), np.eye(3))]
    assert np.allclose(two[0][2], (1, .5, .02), atol=1e-3) and np.allclose(two[1][0], (.9, .4, -.45), atol=1e-3)
    assert clear.depth(np.array([(0, 0, -.4)]), two[0])[0] < 0  # the space between the legs of a table is free
    c, s = np.cos(.5), np.sin(.5)
    turn = np.array([(c, -s, 0), (s, c, 0), (0, 0, 1)])
    ((middle, _, half), of), = clear.boxes([top @ turn.T + 1], turn)
    assert len(of) == 1
    assert np.allclose(half, (1, .5, .02), atol=1e-3) and np.allclose(middle, 1, atol=1e-6)  # in its own ways, not the scene's


def _bent(way, wide=.05):
    """A pipe along a way, in one piece."""
    way = np.asarray(way, float)
    along = np.gradient(way, axis=0)
    side = np.array((0, 1.0, 0))
    up = np.cross(along, side)
    up /= np.linalg.norm(up, axis=1)[:, None]
    rings = np.stack([way + wide * (np.cos(a) * side + np.sin(a) * up) for a in np.linspace(0, 2 * np.pi, 9)], 1)
    a, b, c, d = rings[:-1, :-1], rings[:-1, 1:], rings[1:, 1:], rings[1:, :-1]
    return np.concatenate([np.stack([a, b, c], 2).reshape(-1, 3, 3), np.stack([a, c, d], 2).reshape(-1, 3, 3)])


def test_boxes_that_hang_together():
    I = np.eye(3)
    box = lambda x, z, *half: (np.array((x, 0, z)), I, np.array(half))  # noqa: E731
    post, more, rail, far = box(0, .5, .02, .02, .5), box(0, 1.5, .02, .02, .5), box(1, 1, .02, .02, .5), box(1, 1, .02, .02, .5)
    runs = [{id(b) for b in run} for run in clear.joined([(1, post), (1, rail), (1, more), (2, far)], .01)]
    assert {frozenset(r) for r in runs} == {frozenset({id(rail)}), frozenset({id(far)}), frozenset({id(post), id(more)})}


def test_what_is_bent_is_several_boxes():
    turn = np.linspace(0, np.pi, 40)
    arch = _bent(np.stack([np.cos(turn), 0 * turn, 2 * np.sin(turn)], 1))
    (whole, of), = clear.boxes([arch], np.eye(3))
    under, skin_ = np.array([(0, 0, .8), (.3, 0, .5), (0, 0, 1.4)]), arch.mean(1)
    assert (clear.depth(under, whole)[0] > 0).all() and len(of) > 2  # it is free under it, and all of it is in them
    assert max(clear.depth(under, box)[0].max() for box in of) < 0 and np.max([clear.depth(skin_, box)[0] for box in of], 0).min() > -1e-6
    rail = _bent(np.stack([np.linspace(0, 3, 9), np.linspace(0, 1, 9), np.linspace(0, 2, 9)], 1))  # one that goes up a stair is a box that does
    (whole, of), = clear.boxes([rail], np.eye(3))
    assert np.sort(whole[2])[1] < .07 and len(of) == 1
    for solid in (skin.of_box((1, 1, 1)), _bent([(0, 0, 0), (0, 0, 1)], .5)):  # what is full stays one, a post too
        assert len(clear.boxes([solid], np.eye(3))[0][1]) == 1
    whole, open_ = skin.of_box((1, 1, 1)), clear.slices(skin.of_box((1, 1, 1)))
    below, above = clear.cut(whole, 0, .3)
    assert np.isclose(below[..., 0].max(), .3) and np.isclose(above[..., 0].min(), .3) and len(open_) == 1
    area = lambda t: np.linalg.norm(np.cross(t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]), axis=1).sum() / 2  # noqa: E731
    assert np.isclose(area(below) + area(above), area(whole))


def test_of_copies_those_that_are_near_are_there(monkeypatch):
    P.Scene(fps=FPS)
    posts = P.Copies(P.Box(.1, .1, 1.0), P.Rows(place=[(x, 0, .5) for x in range(200)], size=[1.0 + (x == 7) for x in range(200)])).shift((0, 2, 0))
    tris = skin.of(posts)
    assert len(clear.pieces(tris)) == 200 and np.allclose(np.ptp(tris.reshape(-1, 3), axis=0), (199.1, .2, 2)) and np.isclose(tris[..., 1].mean(), 2)
    near = clear.Solid(tris, np.eye(3)).near(np.array([(100, 1.5, 1)]), .8, .3)
    assert len(near) == 1 and np.allclose(near[0][0][0], (100, 2, .5)) and not clear.Solid(tris, np.eye(3)).near(np.array([(100.5, 1, 1)]), .5, .3)
    assert skin.of(P.Copies(P.Sphere(), P.Rows(late=[0.0, 1.0], place=lambda r: (P.expr.time() + r.late, 0, 0)))) is None  # flakes that fall, no ball of a metre where nothing is
    beside = P.Group(P.Box(1, 1, 1), P.Copies(P.Sphere(), P.Rows(late=[0.0, 1.0], place=lambda r: (P.expr.time() + r.late, 0, 0))))
    assert len(skin.of(beside)) == 12
    monkeypatch.setattr(skin, "COPIES", 200 * 12 + 100)  # of all that is copied together
    assert len(skin.of(posts)) == 200 * 12 and skin.of(P.Copies([P.Group(P.Box(.1, .1, 1), P.Box(.2, .2, .2))], P.Rows(place=[(x, 0, .5) for x in range(200)]))) is None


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


def test_other_figures_are_in_its_way_but_not_one_whom_it_rests_on(file):  # noqa: F811
    s, girl, boy, far = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((.55, -.1, 0)), P.Figure(file, alive=0).shift((4, 0, 0))
    s.add(girl, boy, far)
    boy.plain.__dict__["_room"] = girl.plain.__dict__["_room"] = "head", np.array((0, -.02, 1.55)), np.array((.09, .11, .13))
    boy.plain.__dict__["trunk"] = [("hips", np.array((0, 0, .95)), .12), ("chest", np.array((0, 0, 1.2)), .13), ("chest", np.zeros(3), .1), ("chest", np.zeros(3), .1)]
    chest = np.array([(0, 0, 1.2)])
    (who, (trunk, head)), = girl._who_stands_about(chest, .7, 1.0, [])
    assert who is boy and np.allclose(trunk[0], (.55, -.1, 1.08), atol=.02) and abs(head[0][0] - .55) < .01
    says = lambda name, w: [((name, (w, stage.Goal(boy["left hand"]))), 1.0)]  # noqa: E731
    assert not girl._who_stands_about(chest, .7, 1.0, says("chest", "against"))  # on whom one rests
    assert girl._who_stands_about(chest, .7, 1.0, says("gaze", "eyes")) and girl._who_stands_about(chest, .7, 1.0, says(R, "on"))  # and not at whom one looks
    assert not girl._who_stands_about(chest, .2, 1.0, [])


def test_a_hand_told_to_be_in_a_wall_is_said(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, P.Box(2, .6, 2).move_to((0, -.62, 1)))
    with pytest.warns(clear.InTheWayWarning, match="right arm goes through .* deep in it") as told:
        s.play(P.Act(girl, {1.0: {R: {"at": (-.15, -.5, 1.0)}}}))
    assert len(told) == 1 and told[0].filename == __file__
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, P.Box(2, .6, 2).move_to((0, -.62, 1)))
    with warnings.catch_warnings():
        warnings.simplefilter("error", clear.InTheWayWarning)
        s.play(P.Act(girl, {1.0: {"head": {"nod": .1}}}))


def test_it_goes_by_where_things_are_as_it_is_played(file, pld_ir, tmp_path):  # noqa: F811
    """An act that is made before the table comes, and a table that another play has brought."""
    middle, size, poses = np.array((0, -.42, .78)), (1.2, .5, .04), {0: {R: {"at": (-.2, -.42, .95)}}, 1.0: {R: {"at": (-.2, -.30, .55)}}}
    for n in range(2):
        s, girl, table = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Box(*size).move_to(middle if n else middle + (3, 0, 0))
        s.add(girl)
        girl[R], girl["right elbow"]
        act = P.Act(girl, poses)
        s.add(table)
        if not n:
            s.play(table.animate(run_time=.5).move_to(tuple(middle)))
        s.play(act)
        rows = values(s, tmp_path, pld_ir)
        assert _through(rows[0 if n else round(.5 * FPS):], girl, "right", middle, size) < .008, n


def test_a_hand_that_its_body_brings_into_something_hangs_again_after_that(file, pld_ir, tmp_path):  # noqa: F811
    bows, last = {1.0: {"chest": {"nod": .8}}, 2.0: {"chest": {"nod": 0}}, 3.2: {"head": {"nod": .05}}}, []
    for board in (None, P.Box(1.0, .5, .04)):
        s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
        s.add(girl)
        girl[R], girl["right elbow"]
        hangs = np.array(girl._part_now(R))
        if board is not None:
            s.add(board.move_to((0, hangs[1] + .35, hangs[2] - .04)))
        s.play(P.Act(girl, bows))
        rows = values(s, tmp_path, pld_ir)
        last.append(spots(rows, girl, R))
    assert np.linalg.norm(last[0][-1] - last[1][-1]) < .02 and np.linalg.norm(last[0] - last[1], axis=1).max() > .02
    assert _through(rows, girl, "right", np.array(board.get_center()), (1.0, .5, .04)) < .012


def test_an_arm_doesnt_go_out_for_the_bar_that_its_hand_is_on(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    rail, board = P.Cylinder(radius=.02, height=.5, direction=(1, 0, 0)).move_to((-.2, -.35, 1.0)), P.Box(.6, .3, .03).move_to((-.2, -.35, .9))
    s.add(girl, rail, board)
    clears = []
    was = stage._Clears.elbows
    with pytest.MonkeyPatch.context() as m:
        m.setattr(stage._Clears, "elbows", lambda self: clears.append(self) or was(self))
        s.play(P.Act(girl, {1.0: {R: {"at": (-.2, -.33, 1.0)}}, 2.0: {R: {"at": "right side"}}}))
    c = clears[-1]
    _, _, wrist, tip, _ = c._looks(R)
    held = c._held_bars(c.about, wrist, tip)
    thin = lambda box: np.sort(box[2])[1] < .03  # noqa: E731
    bar, = [box for _, box in c.about if thin(box)]
    at = lambda t: held[id(bar)][c._row(t)]  # noqa: E731
    assert at(1.1) and not at(0.0) and not at(2.4)
    assert len(c.about) > 1 and all(id(box) not in held for _, box in c.about if not thin(box))


def test_another_post_of_what_it_holds_is_in_its_way(file):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl, fence := P.Group(*(P.Cylinder(radius=.02, height=.5, direction=(1, 0, 0)).move_to((-.2, -.35, z)) for z in (1.0, 1.4))))
    clears = []
    was = stage._Clears.elbows
    with pytest.MonkeyPatch.context() as m:
        m.setattr(stage._Clears, "elbows", lambda self: clears.append(self) or was(self))
        s.play(P.Act(girl, {1.0: {R: {"at": (-.2, -.33, 1.0)}}}))
    c = clears[-1]
    _, _, wrist, tip, _ = c._looks(R)
    held = c._held_bars([(fence, box) for _, box in c.about], wrist, tip)
    by = {round(float(box[0][2]), 1): held[id(box)][c._row(1.1)] for _, box in c.about}
    assert by == {1.0: True, 1.4: False}


@pytest.mark.parametrize("to", [(.6, -.75, -.13), (.3, -.9, -.2), (.7, -.6, -.4)])
def test_an_elbow_comes_out_as_an_arm_leaves_its_full_length(file, to):  # noqa: F811
    """And not at once, whichever way its trunk has it go: a hand across the chest comes in from where its arm can't reach any more."""
    F = P.Figure(file, alive=0).plain
    F.__dict__["_girth"] = np.array((0, 0, 1.2)), (-.2, .3), np.array((.16, .11, 0.)), np.zeros(3)
    shoulder, (L1, L2) = np.asarray(F.rig.bones[F.card.side(F.card.body["arm"], "right")]["rest"], float)[None, :3, 3], F._arm_long("right")
    r = np.linspace(1.06, .85, 2101)[:, None] * (L1 + L2)
    d = r * to / np.linalg.norm(to)

    def fastest(d):
        way = F._out_of_its_trunk(np.tile((-.2, .3, -.9), (len(d), 1)), np.tile(shoulder, (len(d), 1)), d, "right", F.rig({}, len(d)))
        far = np.minimum(np.linalg.norm(d, axis=1), (L1 + L2) * (1 - 1e-7))[:, None]
        ahead, on = d / np.linalg.norm(d, axis=1, keepdims=True), (L1 ** 2 + far ** 2 - L2 ** 2) / (2 * far)
        out = way - (way * ahead).sum(1, keepdims=True) * ahead
        elbow = on * ahead + np.sqrt(L1 ** 2 - on ** 2) * out / np.linalg.norm(out, axis=1, keepdims=True)
        return np.linalg.norm(np.diff(elbow, axis=0), axis=1).max() / (r[0, 0] - r[1, 0])

    assert fastest(d) > 25 and fastest(F._no_longer(d, "right")) < 6
