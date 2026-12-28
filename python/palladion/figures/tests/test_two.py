"""Two figures who do something together: hand in hand, and one who goes along with another's walk."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import clear, hand_in_hand, stage
from palladion.rig.tests.test_figure import values

from .test_stage import FPS, file  # noqa: F401  (a fixture)


def pair(file, small=.7, apart=.45):  # noqa: F811
    mom, girl = P.Figure(file, alive=0), P.Figure(file, alive=0).scale(small, about_point=(0, 0, 0)).shift((apart, 0, 0))
    s = P.Scene(fps=FPS)
    s.add(mom, girl)
    return s, mom, girl


def joined(mom, girl, one="left hand", other="right hand"):
    return {one: {"joins": girl[other]}}, {other: {"joins": mom[one]}}


def watched(**parts) -> dict:
    """Balls that go with parts of figures."""
    out = {name: P.Sphere(radius=.01, key=name) for name in parts}
    for name, part in parts.items():
        part.add(out[name])
    return out


def palm(f, hand):
    """Where the middle of a palm is and which way it looks, in the scene, at this line of the script."""
    F, S, (A, b) = f.plain, f._state_now(), f._stands_at()
    shape = F.hand(hand.split(" ")[0])
    M = S.matrix(shape.bone)[0]
    R = M[:3, :3] / np.linalg.norm(M[:3, 0]) @ np.asarray(F.rig.bones[shape.bone]["rest"], float)[:3, :3].T @ shape.frame
    return A @ (M[:3, 3] + R @ shape.grip("palm", None)) + b, A @ R[:, 2] / np.linalg.norm(A[:, 0]), A @ R[:, 0] / np.linalg.norm(A[:, 0])


@pytest.mark.parametrize("how", ["side by side", "a handshake"])
def test_two_hands_lie_palm_to_palm_where_both_arms_reach(file, how):  # noqa: F811
    s, mom, girl = pair(file)
    hands = ("left hand", "right hand") if how == "side by side" else ("right hand", "right hand")
    if how == "a handshake":
        girl.shift((-.45, 0, 0)).rotate(math.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((0, -.6, 0))
    a, b = joined(mom, girl, *hands)
    s.play(P.Act(mom, {1: a}), P.Act(girl, {1: b}))
    (p, n, along), (q, m, across) = palm(mom, hands[0]), palm(girl, hands[1])
    long = float(np.linalg.norm(mom.plain.hand("left").knuckles - mom.plain.hand("left").wrist))
    assert np.linalg.norm(p - q) < .4 * long and n @ m < -.98  # palm to palm
    assert abs(along @ across) < .75  # and across each other, so that fingers come round edges
    if how == "side by side":
        assert n @ (0, 1, 0) > .8  # the taller one's looks back
    at_rest = hand_in_hand.of(mom, hands[0], girl[hands[1]])
    assert at_rest is hand_in_hand.of(girl, hands[1], mom[hands[0]])


def test_they_stay_joined_as_both_walk_and_let_go(file, pld_ir, tmp_path):  # noqa: F811
    s, mom, girl = pair(file)
    a, b = joined(mom, girl)
    parts = watched(one=mom["left hand"], other=girl["right hand"])
    s.play(P.Act(mom, {1: a}), P.Act(girl, {1: b}))
    go = P.Walk(mom, to=(.6, -2, 0))
    s.play(go, P.Walk(girl, along=go))
    s.play(P.Act(mom, {.7: {"left hand": {"at": None}}}), P.Act(girl, {.7: {"right hand": {"at": None}}}))
    s.wait(.5)
    rows = values(s, tmp_path, pld_ir)
    far = np.linalg.norm(np.subtract(*(np.array([[float.fromhex(v) for v in r[k]["world"][12:15]] for r in rows]) for k in parts)), axis=1)
    held = far[int(1.4 * FPS):int((1.4 + go.seconds) * FPS)]
    assert np.ptp(held) < .012, (held.min(), held.max())
    assert far[-1] > 1.5 * held.max()


def test_it_goes_beside_another_a_little_after_it(file):  # noqa: F811
    s, mom, girl = pair(file)
    go = P.Walk(mom, to=(0, -2.5, 0))
    with_ = P.Walk(girl, along=go)
    off = girl._stands_at()[1] - mom._stands_at()[1]
    t = np.linspace(0, go.seconds + 1, 200)
    behind = np.array([with_.stands(x)[1][1] - go.stands(x)[1][1] for x in t])
    fast = np.ptp([go.stands(x)[1][1] for x in t]) / go.seconds
    assert .1 * fast < behind.max() < .5 * fast and behind.min() > -.01
    assert np.allclose(with_.after[1] - go.after[1], off, atol=1e-6)
    assert with_.steps > go.steps  # its legs are the shorter ones
    s.play(go, with_)
    assert np.allclose(girl._stands_at()[1] - mom._stands_at()[1], off, atol=1e-6)


@pytest.mark.parametrize("first", ["the one who leads", "the one who comes along"])
def test_a_walk_beside_another_is_worked_out_anew_with_it(file, first):  # noqa: F811
    s, mom, girl = pair(file)
    go = P.Walk(mom, to=(0, -2.5, 0))
    with_ = P.Walk(girl, along=go)
    s.play(P.Walk(mom, by=.5), P.Walk(girl, by=.5))  # both stand elsewhere than when those were made
    off = girl._stands_at()[1] - mom._stands_at()[1]
    s.play(*((go, with_) if first == "the one who leads" else (with_, go)))
    assert np.allclose(mom._stands_at()[1], (0, -2.5, 0), atol=1e-6)
    assert np.allclose(girl._stands_at()[1] - mom._stands_at()[1], off, atol=1e-6)


def test_it_is_turned_as_the_one_it_goes_with_and_goes_back_with_it(file):  # noqa: F811
    s, mom, girl = pair(file)
    go = P.Walk(mom, to=(2, -1, 0))
    with_ = P.Walk(girl, along=go)
    assert np.allclose(with_.after[0] / .7, go.after[0], atol=1e-6)
    assert np.allclose(np.linalg.solve(go.after[0], with_.after[1] - go.after[1]), np.linalg.solve(go.stood[0], with_.stood[1] - go.stood[1]), atol=.01)
    _, mom, girl = pair(file)
    back = P.Walk(mom, by=-1)
    with_ = P.Walk(girl, along=back)
    assert np.allclose(with_.after[1] - with_.stood[1], (0, 1, 0), atol=.01) and np.allclose(with_.after[0], with_.stood[0], atol=1e-6)


def test_what_two_refuse(file):  # noqa: F811
    s, mom, girl = pair(file)
    go = P.Walk(mom, by=1)
    with pytest.raises(ValueError, match="where that one does"):
        P.Walk(girl, along=go, to=(1, 1, 0))
    with pytest.raises(TypeError, match="of another figure"):
        P.Walk(mom, along=go)
    with pytest.raises(ValueError, match="nowhere to go"):
        P.Walk(P.Figure(file), along=P.Walk(P.Figure(file), facing=2.0))
    with pytest.raises(ValueError, match="hand of another figure"):
        girl.pose({"right hand": {"joins": P.Dot()}})
    with pytest.raises(ValueError, match="`palm` beside it"):
        girl.pose({"right hand": {"joins": mom["left hand"], "palm": "up"}})
    with pytest.raises(ValueError, match="say `at`"):
        girl.pose({"right hand": {"joins": mom["left shoulder"]}})


def test_one_who_stands_inside_a_turn_steps_backward_round_it(file):  # noqa: F811
    _, mom, girl = pair(file, small=1.0, apart=.55)
    go = P.Walk(mom, facing=math.pi / 2)  # the one beside its left hand goes backward as it turns to its left
    with_ = P.Walk(girl, along=go)
    for t in np.linspace(0, with_.seconds, 40):
        assert abs(np.linalg.norm(with_.stands(t)[1][:2]) - .55) < .03
    assert np.allclose(with_.after[1], (0, .55, 0), atol=.01) and np.allclose(with_.after[0], go.after[0], atol=1e-3)


def test_it_goes_over_the_ground_that_the_other_goes_over(file):  # noqa: F811
    _, mom, girl = pair(file)
    go = P.Walk(mom, by=2, ground=lambda x, y: -.2 * y)
    assert P.Walk(girl, along=go).after[1][2] == pytest.approx(.4, abs=.01)
    _, mom, girl = pair(file)
    go = P.Walk(mom, by=2, ground=lambda x, y: -.2 * y)
    assert P.Walk(girl, along=go, ground=lambda x, y: 0.0).after[1][2] == pytest.approx(0, abs=1e-6)


@pytest.mark.parametrize("kind", ["hops", "rolls"])
def test_what_has_no_legs_goes_along_as_the_other_does(file, kind):  # noqa: F811
    def made():
        if kind == "hops":
            f = P.Figure.made(kind, {"body": (0, 0, 0)}, parts={"body": P.Box(.2, .2, .3).shift((0, 0, .15))}, goes={"hops": {}})
        else:
            f = P.Figure.made(kind, {"body": (0, 0, .2)}, parts={"body": P.Cylinder(.2, .1, direction=P.RIGHT).move_to((0, 0, .2))}, goes={"rolls": ["body"]})
        return P.Figure(file, alive=0), f.shift((.5, 0, 0))
    mom, other = made()
    go = P.Walk(mom, by=3)
    with_ = P.Walk(other, along=go)
    at = lambda w, t: w.stood[1][1] - w.stands(t)[1][1]  # noqa: E731
    t = np.linspace(0, go.seconds, 120)
    lead, late = (np.array([at(w, x + more) for x in t]) for w, more in ((go, 0.0), (with_, .25)))
    assert np.abs(lead - late).max() < (.25 if kind == "hops" else .05)
    assert with_.after[1][1] == pytest.approx(go.after[1][1], abs=1e-6)
    mom, other = made()
    back = P.Walk(mom, by=-1)
    assert np.allclose(P.Walk(other, along=back).after[1], (.5, 1, 0), atol=.01)


def test_hands_join_of_a_figure_that_has_no_bone_for_its_shoulders(file, monkeypatch):  # noqa: F811
    s, mom, girl = pair(file)
    for f in (mom, girl):
        if "shoulder" in f.plain.card.body:
            monkeypatch.delitem(f.plain.card.body, "shoulder")
    a, b = joined(mom, girl)
    s.play(P.Act(mom, {1: a}), P.Act(girl, {1: b}))
    assert np.linalg.norm(palm(mom, "left hand")[0] - palm(girl, "right hand")[0]) < .05


def round_it(who, whose):
    """How far a right palm is from a left forearm's middle line, in hands, how far toward its hand, and how its fingers go along that."""
    at, _, fingers = palm(who, "right hand")
    F, S, (A, b) = whose.plain, whose._state_now(), whose._stands_at()
    wrist, elbow = whose._part_now("left hand"), F.elbow_at(S, "left") @ A.T + b
    way = (wrist - elbow) / np.linalg.norm(wrist - elbow)
    long = float(np.linalg.norm(who.plain.hand("right").knuckles - who.plain.hand("right").wrist))
    return np.linalg.norm(at - wrist - ((at - wrist) @ way) * way) / long, (at - wrist) @ way / long, abs(fingers @ way)


def test_a_hand_goes_round_anothers_wrist_and_with_it(file):  # noqa: F811
    s, mom, girl = pair(file, small=1.0, apart=0.0)
    girl.rotate(math.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((0, -.8, 0))
    s.play(P.Act(girl, {1: {"left hand": {"at": (.05, -.4, 1.0)}}}))
    s.play(P.Act(mom, {1: {"right hand": {"at": girl["left wrist"], "hold": 1}}}))
    off, on, across = round_it(mom, girl)
    assert off < .8 and -1.2 < on < .5 and across < .4
    s.play(P.Act(girl, {1: {"left hand": {"at": (.05, -.4, 1.15)}}}))
    assert np.allclose(round_it(mom, girl), (off, on, across), atol=.4)  # the girl's own wrist bends a little as it goes up


def test_a_hand_goes_round_the_other_wrist_of_its_own(file):  # noqa: F811
    s, girl, _ = pair(file)
    head = girl["head"].get_center()
    s.play(P.Act(girl, {1: {"left hand": {"at": (.05, -.3, 1.0)}}, 1.6: {"right hand": {"at": girl["left wrist"], "hold": 1}}}))
    off, on, across = round_it(girl, girl)
    assert off < .8 and -1.2 < on < .5 and across < .4
    assert np.linalg.norm(girl["head"].get_center() - head) < .125  # nobody bends for that
    s.play(P.Act(girl, {1: {"left hand": {"at": (.05, -.3, 1.15)}}}))
    assert np.allclose(round_it(girl, girl), (off, on, across), atol=.35)  # it goes with the hand, whose wrist bends
    with pytest.raises(ValueError, match="not its own"):
        s.play(P.Act(girl, {1: {"left hand": {"at": girl["left wrist"], "hold": 1}}}))


def test_two_hands_hold_each_others_wrist_one_after_the_other(file):  # noqa: F811
    def last(before):
        s, girl, _ = pair(file)
        side = lambda h: {"at": f"{h} side"}  # noqa: E731
        if before:
            s.play(P.Act(girl, {1: {"right hand": {"at": (-.05, -.3, 1.0)}, "left hand": {"at": girl["right wrist"], "hold": 1}}, 2: {"left hand": side("left"), "right hand": side("right")}}))
        s.play(P.Act(girl, {1: {"left hand": {"at": (.05, -.3, 1.0)}, "right hand": {"at": girl["left wrist"], "hold": 1}}}))
        return round_it(girl, girl)
    assert np.allclose(last(True), last(False), atol=.2)


def test_what_hops_beside_one_who_turns_goes_over_the_ground_there_and_looks_where_it_is_told(file):  # noqa: F811
    def made(**how):
        mom = P.Figure(file, alive=0)
        other = P.Figure.made("hops", {"body": (0, 0, 0)}, parts={"body": P.Box(.2, .2, .3).shift((0, 0, .15))}, goes={"hops": {}}).shift((.5, 0, 0))
        go = P.Walk(mom, facing=math.pi / 2) if not how else P.Walk(mom, by=-1)
        return P.Walk(other, along=go, **(how or {"ground": lambda x, y: .2 * x}))
    way = made()
    assert np.allclose(way.after[1], (0, .5, -.1), atol=.01)
    A = made(facing=1.57).after[0]
    assert math.atan2(A[1, 0], A[0, 0]) == pytest.approx(1.57, abs=1e-3)


def _broad(figure):
    """Gives a figure of nearly no skin a trunk and a head that others go round."""
    figure.plain.__dict__["_room"] = "head", np.array((0, -.02, 1.55)), np.array((.09, .11, .13))
    figure.plain.__dict__["trunk"] = [("hips", np.array((0, 0, .95)), .12), ("chest", np.array((0, 0, 1.2)), .14), ("chest", np.zeros(3), .1), ("chest", np.zeros(3), .1)]


@pytest.mark.parametrize("first", ["the one who moves", "the other"])
def test_who_acts_beside_another_knows_where_that_one_is_by_then(file, pld_ir, tmp_path, first):  # noqa: F811
    """Whichever of the two acts is said first, and an act of it later in the play too."""
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((.6, 0, 0))
    s.add(girl, boy)
    boy["head"]
    moves, looks = P.Act(boy, {1.0: {"chest": {"nod": .6, "tilt": .3}}, 2.0: {"chest": {"nod": -.2}}}), P.Act(girl, {1.0: {"right hand": {"at": (-.2, -.35, 1.1)}}, 2.4: {"gaze": boy["head"]}})
    s.play(*((moves, looks) if first == "the one who moves" else (looks, moves)))
    then = {}
    for t in (.7, 1.0, 1.5, 2.0):
        with girl._others_as_at(t):
            then[t] = boy["head"].get_center()
        assert np.allclose(boy["head"].get_center(), boy._part_now("head"))
    there = np.array([[float.fromhex(v) for v in r["at head"]["properties"]["translation"]] for r in values(s, tmp_path, pld_ir)]) + (.6, 0, 0)
    for t, p in then.items():
        k = round(t * stage.LOOKS_AT_OTHERS) / stage.LOOKS_AT_OTHERS * FPS
        assert np.linalg.norm(p - [np.interp(k, np.arange(len(there)), v) for v in there.T]) < .02
    assert np.linalg.norm(then[1.0] - then[2.0]) > .1


def test_who_walks_up_is_where_the_walk_has_them(file):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((3, 0, 0))
    _broad(boy)
    s.add(girl, boy)
    s.play(P.Walk(boy, to=(.6, 0)), P.Act(girl, {1.0: {"right hand": {"at": (-.2, -.35, 1.1)}}, 4.0: {"left hand": {"at": (.3, -.35, 1.1)}}}))
    (who, (trunk, _)), = girl._who_stands_about(np.array([(0, 0, 1.2)]), .7, 6.0, [])
    x = trunk.rows[0][:, 0]
    assert who is boy and x[0] == pytest.approx(3, abs=.05) and x[-1] == pytest.approx(.6, abs=.05)


def _in_the_film(s, tmp_path, pld_ir, name) -> np.ndarray:
    return np.array([[float.fromhex(v) for v in r[name]["world"][12:15]] for r in values(s, tmp_path, pld_ir) if name in r])


@pytest.mark.parametrize("does", ["walks", "turns, late and then fast"])
def test_a_part_of_another_is_where_the_film_will_have_it(file, pld_ir, tmp_path, does):  # noqa: F811
    """A hand that swings on a walk with no act beside, and a shoulder in an act that goes by a clock of its own; how a hanging arm swings after its body isn't foreseen."""
    part, near = ("left hand", .045) if does == "walks" else ("left shoulder", .01)
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((3 if does == "walks" else .6, 0, 0))
    s.add(girl, boy)
    watched(his=boy[part])
    his = P.Walk(boy, to=(.6, 0)) if does == "walks" else P.Act(boy, {1.0: {"chest": {"turn": .9}}, 2.0: {"chest": {"turn": 0}}}, run_time=2.4, rate_func=lambda t: t ** 3)
    s.play(his, P.Act(girl, {1.0: {"right hand": {"at": (-.2, -.35, 1.1)}}}))
    then = {}
    for k in (2, 4, 6, 8, 10, 12, 14, 16):
        with girl._others_as_at(k / stage.LOOKS_AT_OTHERS):
            then[k] = boy._part_now(part)
    p = _in_the_film(s, tmp_path, pld_ir, "his")
    off = [float(np.linalg.norm(q - [np.interp(k / stage.LOOKS_AT_OTHERS * FPS, np.arange(len(p)), v) for v in p.T])) for k, q in then.items()]
    assert max(off) < near, off


def test_who_comes_from_far_is_in_the_way_by_the_time_he_is_there(file):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((20, 0, 0))
    _broad(boy)
    s.add(girl, boy)
    seen, was = [], stage.Figure._who_stands_about
    with pytest.MonkeyPatch.context() as m:
        m.setattr(stage.Figure, "_who_stands_about", lambda self, *a: seen.append(was(self, *a)) or seen[-1])
        s.play(P.Walk(boy, to=(.6, 0)), P.Act(girl, {1.0: {"right hand": {"at": (-.2, -.35, 1.1)}}, 30.0: {"left hand": {"at": (.3, -.35, 1.1)}}}))
    assert [who for who, _ in seen[-1]] == [boy]


def test_an_arm_on_one_who_turns_is_foreseen_as_it_is_played(file, pld_ir, tmp_path):  # noqa: F811
    s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((.42, -.05, 0))
    _broad(boy)
    s.add(girl, boy)
    watched(hers=girl["left hand"])
    goal, seen = {"at": boy["right shoulder"], "hold": 1}, []
    was = stage._Clears.left
    with pytest.MonkeyPatch.context() as m:
        m.setattr(stage._Clears, "left", lambda self: seen.append((self.fine, self._looks("left hand")[2])) or was(self))
        s.play(P.Act(boy, {1.0: {}, 2.0: {"chest": {"turn": .7}}}), P.Act(girl, {.9: {"left hand": goal}, 2.4: {"left hand": goal}}))
    p = _in_the_film(s, tmp_path, pld_ir, "hers")
    fine, wrist = seen[-1]
    at = np.stack([np.interp(fine * FPS, np.arange(len(p)), v) for v in p.T], 1)
    on = (fine > 1.0) & (fine < 2.4)
    assert np.linalg.norm(p[int(2.4 * FPS)] - p[FPS]) > .04
    off = np.linalg.norm(at - wrist, axis=1)[on].max()
    assert off < .03, off


def test_a_short_change_of_what_another_does_is_noticed():
    """However long that one's act is."""
    from palladion.rig import holding

    class Way:
        def __init__(self, bump):
            self.bump = bump

        def __call__(self, t):
            return np.where(np.abs(t - 5.4) < .3, self.bump, 0.0)

    class Does:
        seconds = _whole = 16.0
        _going = {("chest", "nod"): Way(0.0)}

        def _told_at(self, share):
            return share * self.seconds

    does, one, other = Does(), holding.When(holding.Held), holding.When(holding.Held)
    other.act = lambda: does
    one.goes_by(other, "all", stage.LOOKS_AT_OTHERS)
    assert not one.stale()
    does._going = {("chest", "nod"): Way(.2)}
    assert one.stale()
    does._whole = 20.0
    assert one.stale()
    one.anew()
    one.goes_by(other, "all", stage.LOOKS_AT_OTHERS)
    does._going = {("chest", "tilt"): Way(.2)}
    assert one.stale()


def test_a_hand_comes_to_a_far_shoulder_round_the_back(file, pld_ir, tmp_path):  # noqa: F811
    """And not through the one whom it is laid on, neither as it comes nor as it goes."""
    deep = {}
    for ghost in (False, True):
        s, girl, boy = P.Scene(fps=FPS), P.Figure(file, alive=0), P.Figure(file, alive=0).scale(.9, about_point=(0, 0, 0)).shift((.42, -.05, 0))
        _broad(boy)
        s.add(girl, boy)
        middle, W, half = girl._who_stands_about(np.array([(0, 0, 1.2)]), .7, 1.0, [])[0][1][0]
        if ghost:
            girl.keep_off(None)
        watched(wrist=girl["left hand"])
        goal = {"at": boy["left shoulder"], "by": (.06, .1, 0)}
        s.play(P.Act(girl, {1.4: {"left hand": goal}, 2.0: {"left hand": goal}, 3.4: {"left hand": {"at": (.2, -.45, 1.0)}}}))
        p = np.array([[float.fromhex(v) for v in r["wrist"]["world"][12:15]] for r in values(s, tmp_path, pld_ir) if "wrist" in r])
        deep[ghost] = float(clear.depth(p, (middle, W, half))[0].max())
    assert deep[False] < deep[True] - .04
