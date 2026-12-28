"""Things held as people usually hold them, by an arm that has it easy, and held out to somebody."""

import numpy as np
import pytest

import palladion as P
from palladion.figures import arms, grasp, skin, usual, vrm

from . import test_figures
from .test_grasp import _has, _task, claw

R, L = "right hand", "left hand"


@pytest.fixture(scope="module")
def file(tmp_path_factory):
    """The small one, with thumbs."""
    d = tmp_path_factory.mktemp("usual")
    thumbs = {f"{s}Thumb{k}": (f"{s}{up}", (by[0] * x, *by[1:])) for s, x in (("left", 1), ("right", -1))
              for k, up, by in (("Metacarpal", "Hand", (.02, -.005, .02)), ("Proximal", "ThumbMetacarpal", (.03, -.005, .025)), ("Distal", "ThumbProximal", (.03, 0, .01)))}
    with pytest.MonkeyPatch.context() as m:
        m.setattr(test_figures, "BONES", test_figures.BONES | thumbs)
        vrm.Source(test_figures.small(d / "small.vrm")).write(d / "small")
    return str(d / "small")


@pytest.fixture(scope="module")
def hand(file):
    return P.Figure(file, alive=0).plain.hand("right")


def cup(up=(1, 0, 0)):
    """A cup by a hand's lengths, that opens to a side."""
    wall = P.SolidOfRevolution(P.Polygon((0, -.5, 0), (.45, -.5, 0), (.45, .5, 0), (.40, .5, 0), (.40, -.45, 0), (0, -.45, 0)), axis=P.UP)
    way = np.array(up, float)
    return wall if way[1] > .9 else wall.rotate(P.PI / 2, axis=tuple(np.cross((0, 1, 0), way)), about_point=P.ORIGIN)


def test_a_hand_of_another_build_has_every_usual_hold_as_its_own(hand):
    kinds = usual.kinds(hand)
    assert len(kinds) == len(usual.table()) == 40
    for k in kinds:
        assert set(k.angles) == set(hand.bones) and k.spots.shape == (len(k.thick), 3) and all(o.shape == k.spots.shape for o in k.opened)
        assert k.each[-1] == len(k.own) and np.linalg.det(k.ways) == pytest.approx(1, abs=.01)
    assert np.allclose(np.sum([k.share for k in kinds], 0), 1, atol=.2)
    assert usual.kinds(claw().plain.hand("claw")) == []  # these are of hands with a thumb and fingers beside each other


def test_a_stick_is_held_by_fingers_that_meet_it_and_a_thumb(hand):
    task, long = _task(P.Cylinder(radius=.11, height=1.6, direction=(1, 1, 0)), hand, (0, 0, 1))
    task.what = usual.what(uses=True)
    got = grasp._as_usual(task, hand, grasp.WAYS, 1.0)
    _, _, spots = _has(task, hand, (got[1].at[0], got[2], got[3]))
    far = {f: float(task.field(p).min()) - hand.flesh[f][1] for f, p in spots.items()}
    assert min(far.values()) > -.1 * long, far
    assert sum(d < .08 * long for d in far.values()) >= 3 and far["thumb"] < .15 * long, far


def test_no_hand_is_over_what_a_cup_has_in_it_nor_a_finger_in_that(hand):
    task, long = _task(cup(), hand, (-1, 0, 0))
    task.what = usual.what(uses=True)
    got = grasp._as_usual(task, hand, grasp.WAYS, 1.0)
    one, _, spots = _has(task, hand, (got[1].at[0], got[2], got[3]))
    every = np.concatenate([one.of_thing(hand.inside[None])[0], *spots.values()])
    assert grasp._over_opening(task, every, long) < .12
    within = {f: float(np.where((off := task.field(p)) > 0, task.field.within(p), 0.0).max()) for f, p in spots.items()}
    assert max(within.values()) < .15 * long, within


def test_a_hand_stays_off_the_places_of_a_thing_that_are_for_something_else(hand):
    task, long = _task(P.Cylinder(radius=.12, height=3.0, direction=(0, 1, 0)), hand, (0, 0, 1))
    task.away = .01
    middle = lambda got: float(got[1].of_thing(np.array([[[1.3 * long, 0, .4 * long]]]))[0, 0] @ (0, 1, 0)) / long  # noqa: E731
    ends = []
    for side in (1, -1):
        task.leaves = np.array([[0, side * .4 * long, 0]])
        ends.append(middle(grasp._as_usual(task, hand, grasp.WAYS, 1.0)))
    assert ends[0] < 0 < ends[1], ends


def _places(shoulder, balls=(), lines=(), toward=(0, 0, 0), back=(0, 0, 0)):
    return arms.Places.of([(np.array(shoulder, float), np.array((0, 0, -1.0)), np.array((0, 0, 1.0)), (2.5, 2.5), 0.0, 0.0, np.array(balls, float).reshape(-1, 4), np.array(lines, float).reshape(-1, 7), toward, back)], 1.0)


@pytest.mark.parametrize("away", (0.0, 3.0))
def test_a_handle_slides_through_the_hand_to_its_end(away, hand):
    """A hammer whose end is out of reach where it lies is taken nearer to its head, and is had by the end where it hits."""
    task, long = _task(P.Group(P.Cylinder(radius=.09, height=2.2, direction=(0, 1, 0)), P.Box(.7, .3, .3).shift((0, 1.1, 0))), hand, (0, 0, 1))
    task.tips, task.what, task.slides = np.array([[.35, 1.1, 0]]) * long, usual.what(uses=True), True
    row = lambda which, y: (np.array((-1.6, y, .5)) * long, np.array((0, 0, -1.0)), np.array((0, 0, 1.0)), (1.5 * long, 1.5 * long), 0.0, which, np.zeros((0, 4)), np.zeros((0, 7)), (0, 0, 0), (0, 0, 0))  # noqa: E731
    task.later = arms.Places.of([row(0.0, away), row(1.0, 0.0)], 1.0)
    *_, slid = grasp._as_usual(task, hand, grasp.WAYS, 1.0)
    assert (slid is not None and np.linalg.norm(slid) > .3 * long) if away else (slid is None or np.linalg.norm(slid) < .3 * long)


def test_an_arm_keeps_out_of_a_body_and_from_between_a_face_and_the_camera():
    """By the hand's own ways: the fingers along x, the palm to z; the shoulder is behind it and higher."""
    zero, one = np.zeros((1, 3)), np.eye(3)[None]
    plain = _places((-3.5, 0, 1.2))
    cost, by = arms.ease(plain, 1.0, zero, one)
    d = np.array([3.5, 0, -1.2]) / np.linalg.norm((3.5, 0, -1.2))
    out = np.array((0, 0, -1.0)) - np.array((0, 0, -1.0)) @ d * d
    out /= np.linalg.norm(out)
    side = lambda by: out * np.cos(by) + np.cross(d, out) * np.sin(by)  # noqa: E731
    elbow = np.array([-1.75, 0, .6]) + 1.7 * side(by[0, 0])
    for in_way in ({"balls": [(*elbow, .5)]}, {"lines": [(*(elbow - (0, 3, 0)), 0, 1, 0, .5)]}):
        dearer, other = arms.ease(_places((-3.5, 0, 1.2), **in_way), 1.0, zero, one)
        assert dearer[0, 0] > cost[0, 0] + .02 and abs(other[0, 0] - by[0, 0]) > .2, in_way
    assert arms.ease(_places((-6.0, 0, 1.2)), 1.0, zero, one)[0][0, 0] > cost[0, 0] + 3  # it doesn't get there
    bent = np.array([[[0, 0, 1.0], [0, 1, 0], [-1.0, 0, 0]]])
    assert arms.ease(plain, 1.0, zero, bent.transpose(0, 2, 1))[0].min() > cost[0, 0] + .5
    assert arms.ease(plain, 1.0, zero, one, was=1.5)[1][0, 0] >= by[0, 0]  # it stays nearer to where it was


def test_an_upper_arm_goes_neither_behind_its_shoulder_nor_through_the_neck_to_the_other_one():
    """A left arm that goes to its right (x), its elbow to either side of that."""
    more = lambda back, by: np.subtract(*(arms.ease(_places((-3.5, 0, 0), back=b), 1.0, np.zeros((1, 3)), np.eye(3)[None], some=[by])[0][0, 0] for b in (back, (0, 0, 0))))  # noqa: E731
    assert more((0, -1, 0), np.pi / 2) > 3 and more((0, -1, 0), -np.pi / 2) < .2 or more((0, -1, 0), -np.pi / 2) > 3 and more((0, -1, 0), np.pi / 2) < .2
    assert abs(more((0, 1, 0), np.pi / 2)) < 1  # to its own side it goes behind it a little


def test_a_lower_arm_that_lies_across_before_its_own_body_costs():
    """A left arm whose upper one hangs, its hand level with the elbow: on its right, or on its left."""
    more = lambda x: np.subtract(*(arms.ease(_places((x, 0, 2.5), back=b), 1.0, np.zeros((1, 3)), np.eye(3)[None], some=[0.0])[0][0, 0] for b in ((0, 1, 0), (0, 0, 0))))  # noqa: E731
    assert more(2.5) > 1 and abs(more(-2.5)) < 1e-6


def test_a_limb_without_an_elbow_has_the_same_reasons():
    row = (np.array((-3.5, 0, 0)), np.zeros(3), np.array((0, 0, 1.0)), (0.0, 0.0), 0.0, 0.0, np.array([(-.9, 0, 0, .4)]), np.array([(.5, -3, 0, 0, 1, 0, .5)]), (0, 0, 0), (0, 0, 0))
    places = arms.Places.of([row, row], 0.0)
    cost, by = arms.ease(places, 1.0, np.zeros((3, 3)), np.repeat(np.eye(3)[None], 3, 0))
    free, _ = arms.ease(arms.Places.of([(*row[:6], row[6][:0], row[7][:0], *row[8:])], 0.0), 1.0, np.zeros((1, 3)), np.eye(3)[None])
    assert cost.shape == (3, 2) and np.all(by == 0) and np.all(cost > free[0, 0] + .5)


def test_a_thing_before_a_face_costs_as_an_arm_does():
    sheet, line = np.random.default_rng(0).uniform(-1, 1, (24, 3)) * (1, .01, 1), np.array([(0, 2.0, 0, 0, -1.0, 0, .5)])
    none = np.zeros((0, 4))
    assert arms.thing_in_way(sheet, none, line, 1.0) > .5
    assert arms.thing_in_way(sheet + (4, 0, 0), none, line, 1.0) == arms.thing_in_way(sheet + (0, 5, 0), none, line, 1.0) == 0


def test_the_side_of_a_thing_that_a_place_is_on():
    head = skin.of(P.Group(P.Box(.04, .09, .04, bevel=.004), P.Cylinder(radius=.011, height=.25, direction=(1, 0, 0)).shift((-.14, 0, 0))))
    assert np.allclose(np.abs(skin.side_of(head, np.array((0, -.045, 0)))), (0, 1, 0), atol=.02)
    pen = skin.of(P.Group(P.Cylinder(radius=.005, height=.12), P.Cone(base_radius=.005, height=.02).shift((0, 0, .06))))
    assert skin.side_of(pen, np.array((0, 0, .08))) is None and skin.side_of(pen, np.array((.005, 0, 0))) is None
    small_cup = skin.of(cup((0, 1, 0)).scale(.09, about_point=P.ORIGIN))
    assert skin.side_of(small_cup, np.array((.038, .045, 0))) is None
    assert np.allclose(np.abs(skin.side_of(skin.of(P.Box(.15, .02, .22)), np.array((.03, -.01, .05)))), (0, 1, 0), atol=.02)


def test_a_hammer_strikes_with_its_face_level(file):
    """The way from its weight to its face is aslant: what looks down is the face."""
    from palladion.rig import holding

    s, girl = P.Scene(), P.Figure(file, alive=0)
    at = np.array((-.2, -.38, 1.1))
    hammer = P.Group(P.Box(.036, .09, .036, bevel=.004), P.Cylinder(radius=.011, height=.22, direction=(1, 0, 0)).shift((-.125, 0, 0))).shift(at)
    s.add(girl, hammer)
    s.play(P.Act(girl, {.8: {R: {"at": hammer, "holds": hammer}}, 1.6: {R: {"at": (-.1, -.42, 1.15), "with": tuple(at - (0, .045, 0)), "aims": "down"}}}))
    way = np.array(holding.turned(holding.holding(hammer).now()[1], (0.0, -1.0, 0.0)))
    assert np.allclose(way, (0, 0, -1), atol=.02)


def test_a_place_far_out_on_a_cover_looks_straight_out(file):
    from palladion.rig import holding

    s, girl, at = P.Scene(), P.Figure(file, alive=0), np.array((-.2, -.38, 1.1))
    book = P.Box(.16, .02, .22).move_to(at)
    s.add(girl, book)
    s.play(P.Act(girl, {.8: {R: {"at": book, "holds": book}}, 1.6: {R: {"at": (-.1, -.42, 1.2), "with": tuple(at + (.06, -.01, .09)), "aims": "up"}}}))
    assert np.allclose(holding.turned(holding.holding(book).now()[1], (0.0, -1.0, 0.0)), (0, 0, 1), atol=.03)


def test_an_elbow_that_went_out_by_itself_comes_home_and_one_that_was_told_stays(file):
    names = [("right elbow", k) for k in "xyz"]
    for told in (False, True):
        s, girl = P.Scene(), P.Figure(file, alive=0)
        ball = P.Sphere(radius=.03).move_to((.1, -.25, 1.35))
        s.add(girl, ball)
        s.play(P.Act(girl, {.8: {R: {"at": ball, "holds": ball}, **({"right elbow": "out"} if told else {})}, 1.6: {R: {"at": (.1, -.2, 1.45), "holds": None}}}))
        went = girl._starts([])
        s.play(P.Act(girl, {.8: {R: {"at": (-.2, -.4, 1.2)}}}))
        now = girl._starts([])
        assert now.get((R, ("eased",)), 0) == 0
        if told:
            assert [went.get(n, 0) for n in names] == [now.get(n, 0) for n in names] and any(now.get(n) for n in names)
        else:
            assert went.get((R, ("eased",)), 0) == 1 and not any(now.get(n) for n in names)


def _two(file):
    s, boy, girl = P.Scene(), P.Figure(file, alive=0, key="boy").shift((-.45, 0, 0)), P.Figure(file, alive=0, key="girl").shift((.45, 0, 0))
    mug = P.Cylinder(radius=.032, height=.09).move_to((-.35, -.36, 1.05))
    s.add(boy, girl, mug)
    return s, boy, girl, mug


def test_what_is_given_is_held_out_between_the_two_below_their_faces(file):
    s, boy, girl, mug = _two(file)
    s.play(P.Act(boy, {.8: {L: {"at": mug, "holds": mug}}, 1.6: {L: {"gives": girl}}}))
    x, y, z = mug.get_center()
    face = float(girl.get_top()[2]) if hasattr(girl, "get_top") else 1.6
    assert -.2 < x < .25 and y < -.1 and .8 < z < face - .25, (x, y, z)
    s.play(P.Act(girl, {.7: {R: {"at": mug, "holds": mug}}, 1.6: {R: {"at": (.3, -.3, 1.2)}}}), P.Act(boy, {1.2: {L: None}}))
    assert np.allclose(mug.get_center(), (.3, -.3, 1.2), atol=5e-3)


def test_a_hand_gives_way_under_what_it_takes_over_and_the_other_comes_up(file):
    """Not under what lies on a table; and both are where they were told to be a moment later."""
    sinks, t = lambda act, hand: act._ways.get((hand, ("sinks",))), np.arange(0, 2.4, 1 / 60)  # noqa: E731
    s, boy, girl, mug = _two(file)
    takes = P.Act(boy, {.8: {L: {"at": mug, "holds": mug}}, 1.6: {L: {"gives": girl}}})
    s.play(takes)
    assert sinks(takes, L) is None
    gets, lets = P.Act(girl, {.7: {R: {"at": mug, "holds": mug}}, 1.6: {R: {"at": (.3, -.3, 1.2)}}}), P.Act(boy, {1.2: {L: None}})
    s.play(gets, lets)
    down, up = sinks(gets, R)(t), sinks(lets, L)(t)
    assert -.08 < down.min() < -.01 and down.max() < 1e-9 and .005 < up.max() < -down.min() and up.min() > -1e-9
    assert .7 < t[down.argmin()] < t[up.argmax()] < 1.3 and abs(down[t > 1.5]).max() < 1e-9 > abs(up[t > 1.7]).max()
    s, girl, mug = P.Scene(), P.Figure(file, alive=0), P.Cylinder(radius=.032, height=.09).move_to((-.2, -.36, 1.05))  # and from one of its own to the other
    s.add(girl, mug)
    act = P.Act(girl, {.7: {R: {"at": mug, "holds": mug}}, 1.4: {R: {"at": (0, -.36, 1.05)}}, 2.0: {L: {"at": mug, "holds": mug}}})
    s.play(act)
    assert sinks(act, L)(t).min() < -.01 < .005 < sinks(act, R)(np.arange(0, 3, 1 / 60)).max()


def test_no_two_blows_are_alike_and_the_hand_that_steadies_the_thing_is_shaken(file):
    s, girl, box = P.Scene(), P.Figure(file, alive=0), P.Box(.12, .1, .06).move_to((.05, -.36, .95))
    s.add(girl, box)
    at = (1.2, 2.2, 3.2)
    s.play(act := P.Act(girl, {.4: {L: {"at": box, "hold": 1}}, **{t: {R: {"at": (-.05, -.36, 1.0), "hits": 1}} for t in at}, 4.0: {}}))
    t, shaken = np.arange(0, 4, 1 / 60), act._ways[L, ("sinks",)]
    assert all(shaken(np.array([u + .03]))[0] > .004 for u in at) and abs(shaken(t)[(t < 1.2) | (t > 3.4)]).max() < 1e-9 and (R, ("sinks",)) not in act._ways
    S = girl.act({t: {R: {"at": (-.05, -.36, 1.0), "hits": 1}} for t in at}, alive=0).state(np.arange(0, 3.5, 1 / 60))
    high = S.matrix(girl.plain.card.side(girl.plain.card.body["hand"], "right"))[:, 2, 3]
    tops = [high[int((u - .6) * 60):int(u * 60)].max() for u in at]
    assert tops[1] + .01 < tops[0] < tops[2] - .03


def test_what_is_given_is_moved_by_the_givers_own_ways_and_where_they_stand_then(file):
    ends = []
    for by in ((0, 0, 0), (.1, 0, 0)):
        s, boy, girl, mug = _two(file)
        group = P.Group(boy, girl, mug).rotate(P.PI / 2, axis=(0, 0, 1), about_point=P.ORIGIN)
        s.add(group)
        s.play(P.Act(boy, {.8: {L: {"at": mug, "holds": mug}}, 1.6: {L: {"gives": girl, "by": by}}}))
        ends.append(np.array(mug.get_center()))
    assert np.allclose(ends[1] - ends[0], (0, .1, 0), atol=.004)


def test_giving_needs_a_thing_and_somebody(file):
    s, boy, girl, mug = _two(file)
    with pytest.raises(Exception, match="gives, and it has nothing"):
        s.play(P.Act(boy, {.8: {L: {"gives": girl}}}))
    with pytest.raises(Exception, match="to whom"):
        P.Act(boy, {.8: {L: {"gives": "girl"}}})


def test_a_field_leaves_no_part_out(hand):
    """Bodies far from a place are not asked: it says the same as all of them would."""
    parts = [P.Sphere(radius=.05).shift((.1, 0, 0)), P.Box(.04, .3, .04).shift((-.05, .1, .02)), P.Torus(.06, .01).shift((0, -.1, .05))]
    whole, *each = (skin.Field(skin.of(t), (0.0, 0.0, 0.0), .3) for t in (P.Group(*(p.copy() for p in parts)), *parts))
    q = np.random.default_rng(1).uniform(-.17, .17, (400, 3))
    far = np.min([f(q) for f in each], 0)
    near = far < .05  # further out a field only says about how far
    assert near.sum() > 50 and np.allclose(whole(q)[near], far[near], atol=.012)


def test_a_thin_part_does_not_hide_how_deep_a_place_is_in_a_thick_one():
    both = skin.Field(skin.of(P.Group(P.Box(.3, .3, .01), P.Box(.08, .08, .08))), (0.0, 0.0, 0.0), .3)
    assert both(np.array([0, 0, .001])) < -.03


def test_two_hands_bow_a_body_no_further_than_one(file):
    F = P.Figure(file, alive=0).plain
    A = {L: {"at": (.15, -.45, .85)}}
    B = {R: {"at": (-.15, -.45, .85)}}
    head = lambda pose: F.state(pose).matrix("head")[0, 2, 3]  # noqa: E731
    rest, one, both = head({}), head(A), head(A | B)
    assert one < rest and both > one - .02


def _fingers_lie(F, says):
    """Which way each bone of a right hand's fingers goes in the hand's own frame: along it, to the thumb's side, to where its palm looks."""
    S, hand = F.state({R: says}), F.hand("right")
    M = S.matrix(hand.bone)[0, :3, :3] @ F.rig.bones[hand.bone]["rest"][:3, :3].T
    return {f: np.diff([p for p, _ in [hand.bones_at(S)[i]]][0][1:], axis=0) @ M @ hand.frame * (1, hand.x, 1) for i, f in enumerate(hand.bones)}


def test_a_word_for_a_hand_means_the_same_of_all_however_they_were_made(file):
    F = P.Figure(file, alive=0).plain
    up = {"at": (-.3, -.3, 1.3), "palm": (0, 1, 0), "fingers": (0, 0, 1)}
    four = lambda says: {f: v / np.linalg.norm(v, axis=1, keepdims=True) for f, v in _fingers_lie(F, {**up, **says}).items() if f != "thumb"}  # noqa: E731
    assert all(np.allclose(v, (1, 0, 0), atol=.02) for v in four({"flat": 1}).values())  # its own were a little apart and bent
    aside = [v[-1, 1] for v in four({"open": 1}).values()]
    assert aside == sorted(aside, reverse=True) and aside[0] > .1 > -.1 > aside[-1]  # apart, the first to the thumb and the last away from it
    bends = lambda v: float(np.arccos(np.clip(v[-1, 0], -1, 1)))  # noqa: E731
    shown, hangs = (np.array([bends(v) for v in four(how).values()]) for how in ({"relaxed": 1}, {"relaxed": 1, "fingers": (0, 0, -1)}))
    assert (shown > .2).all() and (shown < .8 * hangs).all() and (np.diff(hangs) > 0).all(), (shown, hangs)  # loose, and more so where it hangs, from the first to the last


def test_a_hand_that_hits_is_there_at_that_very_second_and_fastest_then(file):
    F, D = P.Figure(file, alive=0).plain, .02
    up, down = {"at": (-.3, -.25, 1.4)}, {"at": (-.2, -.35, 1.0)}
    poses = lambda **how: {.5: {R: up}, 1.0: {R: {**down, **how}}, 1.8: {R: up}, 2.2: {R: {**down, **how}}}  # noqa: E731
    times = np.arange(0, 3.2, D)
    name = F.hand("right").bone
    for how in ({"hits": 1}, {}):
        act = F.act(poses(**how), alive=0)
        way = act.state(times).matrix(name)[:, :3, 3]
        pace = np.linalg.norm(np.diff(way, axis=0), axis=1) / D
        for t in (1.0, 2.2):
            k = round(t / D)
            last, most = pace[k - 1], pace[k - 25:k + 5].max()
            assert (last > .75 * most and pace[k + 1:k + 5].max() < .05 * most) if how else last < .5 * most, (how, t, last, most)


def test_the_body_gives_to_a_blow_and_what_a_pose_says_of_it_goes_on(file):
    F = P.Figure(file, alive=0).plain
    up, down = {"at": (-.3, -.25, 1.4)}, {"at": (-.2, -.35, 1.0)}
    chest, rest = F.card.body["chest"], None
    looks = lambda S: S.matrix(chest)[:, :3, :3] @ np.asarray(F.rig.bones[chest]["rest"], float)[:3, :3].T @ (0, -1.0, 0)  # noqa: E731
    for says in ({}, {"chest": {"nod": -.3}}):
        poses = lambda hits: {.4: dict(says), .7: {R: up}, 1.0: {R: {**down, **({"hits": 1} if hits else {})}}, 1.9: {R: up}}  # noqa: B023, E731
        with_, rest = (F.act(poses(hits), alive=0) for hits in (True, False))
        t = np.array([.1, .76, 1.0, 1.8])
        by = np.arcsin(looks(with_.state(t))[:, 2]) - np.arcsin(looks(rest.state(t))[:, 2])
        assert abs(by[0]) < 1e-6 and by[1] > .02 and by[2] < -.03 and abs(by[3]) < 1e-3, by


def test_a_wrist_gives_more_to_the_little_finger_and_what_no_hold_can_help_hides_nothing(hand):
    side = 1.0 if hand.side == "left" else -1.0
    long = grasp._long(hand)
    ahead = lambda a: (np.cos(a), side * np.sin(a), 0.0)  # noqa: E731  the lower arm's way, from the hand
    def bent(a, dear=0.0, which=0):
        far = np.array(ahead(a)) * 2.5 * long  # an arm that is straight
        return (-far, np.array([0.0, -side, 0.0]), np.array([0, 0, 1.0]), (1.25 * long, 1.25 * long), dear, which, [], [], np.zeros(3), np.zeros(3))
    of = lambda *rows: float(arms.cost(arms.Places.of(rows, side), long, np.zeros((1, 3)), np.eye(3)[None])[0])  # noqa: E731
    assert of(bent(.38)) < of(bent(-.38)) - .05  # as a hammer comes down, not as it is drawn back
    assert of(bent(.1, 5.0, 0), bent(-.6, 0.0, 1)) == pytest.approx(of(bent(.1, 0.0, 0), bent(-.6, 0.0, 1)))


def test_a_hand_is_drawn_back_beside_its_shoulder_for_a_blow(file):
    """By itself, where no pose before has it back; less for a tap; and a clap comes from where the hands are."""
    F = P.Figure(file, alive=0).plain
    name, long = F.hand("right").bone, float(np.linalg.norm(np.subtract(*(F.rig.bones[F.card.side(F.card.body[k], "right")]["rest"][:3, 3] for k in ("hand", "arm")))))
    shoulder = F.rig.bones[F.card.side(F.card.body["arm"], "right")]["rest"][:3, 3]
    down = {"at": (-.2, -.35, 1.0)}
    where = lambda act, t: act.state(np.atleast_1d(np.asarray(t, float))).matrix(name)[:, :3, 3]  # noqa: E731
    top = lambda **how: where(F.act({1.0: {R: {**down, **how}}, 1.8: {R: {**down, **how}}}, alive=0), [.72, 1.52])  # noqa: E731
    full, tap, none = top(hits=1), top(hits=.3), top()
    assert (full[:, 2] > shoulder[2]).all() and (np.linalg.norm(full - shoulder, axis=1) < 1.05 * long).all() and (full[:, 0] < -.1).all()
    knock = where(F.act({1.0: {R: {**down, "hits": .3}}, 1.8: {R: {**down, "hits": .3}}}, alive=0), np.linspace(1.3, 1.8, 26))  # and that out of the elbow alone: back by the way it came
    assert .08 * long < np.ptp(knock[:, 2]) < .5 * (full[1, 2] - none[1, 2]) and np.ptp(knock[:, 0]) < .35 * np.ptp(knock[:, 2]) + .01
    own = {.7: {R: {"at": (-.3, -.3, 1.25)}}, 1.0: {R: {**down, "hits": 1}}}  # as the author has it raised
    assert set(F._raised_for({t: F._controls.pose(p) for t, p in own.items()}, {}, F._place_now, F._to_scene)) == set(own)
    clap = {1.0: {h: {"at": (0, -.35, 1.2), "hits": 1} for h in (R, "left hand")}}
    assert set(F._raised_for({t: F._controls.pose(p) for t, p in clap.items()}, {}, F._place_now, F._to_scene)) == set(clap)


def test_a_hand_goes_to_the_back_of_the_neck_past_its_shoulder(file):
    """And back from there: out to its side and before it, never up behind the back."""
    F = P.Figure(file, alive=0).plain
    name, chest = F.hand("right").bone, F.rig.bones[F.card.body["chest"]]["rest"][:3, 3]
    act = F.act({1.0: {R: {"at": "nape", "with": "fingers"}}, 2.4: {R: {"at": "right side"}}}, alive=0)
    at = act.state(np.linspace(0, 2.6, 80)).matrix(name)[:, :3, 3]
    low = at[:, 2] < chest[2] + .05
    assert low.any() and (~low).any() and at[low, 1].max() < .10, at[low, 1].max()
    assert act.state(np.array([1.2])).matrix(name)[0, 2, 3] > chest[2] + .1
    assert at[:, 0].min() < at[0, 0] - .02


def test_a_hand_is_drawn_back_from_a_blow_out_to_its_side_first(file):
    """So that what it has doesn't pass before the face on its way up."""
    F = P.Figure(file, alive=0).plain
    down = {R: {"at": (-.02, -.35, 1.0), "hits": 1}}
    at = F.act({1.0: down, 2.2: down}, alive=0).state(np.linspace(1.2, 1.85, 40)).matrix(F.hand("right").bone)[:, :3, 3]
    out, up = ((at[:, i] - at[0, i]) / (at[-1, i] - at[0, i]) for i in (0, 2))
    assert out[up > .5][0] > .75, (out, up)


def test_a_body_goes_behind_what_its_hands_do(file):
    """Who pushes goes ahead over one foot that is set back, who pulls sits back into it; both until the hand goes elsewhere, and with nothing said of it nobody does."""
    F = P.Figure(file, alive=0).plain
    hips = lambda A, t: A.state(np.array([t])).matrix(F.card.body["hips"])[0, :3, 3]  # noqa: E731
    feet = lambda A, t: np.array([A.state(np.array([t])).matrix(F.card.side(F.card.body["foot"], s))[0, :3, 3] for s in ("left", "right")])  # noqa: E731
    rail = {R: {"at": (-.15, -.38, 1.1)}, L: {"at": (.15, -.38, 1.1)}}
    of = lambda **how: F.act({.5: rail, 1.3: {R: how, L: how}, 2.6: {R: None, L: None}}, alive=0)  # noqa: E731
    still, push, pull, press = of(turn=0), of(pushes=.8), of(pulls=.8), of(pushes={"down": .8})
    at = [hips(A, 2.0) - hips(still, 2.0) for A in (push, pull, press)]
    assert at[0][1] < -.03 and at[1][1] > .04 and at[1][2] < -.03 and abs(at[2][1]) < .03 and at[2][2] < -.01
    set_ = [np.abs(feet(A, 2.0) - feet(still, 2.0)).max(1) for A in (push, pull, press)]
    assert min(set_[0]) < .02 < .15 < max(set_[0]) and min(set_[1]) < .02 < .12 < max(set_[1]) and max(set_[2]) < .02
    assert all(np.abs(hips(A, 4.0) - hips(still, 4.0)).max() < 1e-3 for A in (push, pull, press))
    with pytest.raises(ValueError, match="a way is one of"):
        F.pose({R: {"pushes": {"over": 1}}})


def test_a_hand_from_over_the_head_goes_round_the_face(file):
    F = P.Figure(file, alive=0).plain
    head = F.card.body["head"][-1][0]
    F.__dict__["_room"] = head, np.asarray(F.rig.bones[head]["rest"], float)[:3, 3] + (0, 0, .1), np.array([.10, .12, .14])
    A = F.act({.6: {R: {"at": (-.12, -.02, 2.1)}}, 1.6: {R: {"at": "chest"}}}, alive=0)
    S = A.state(np.linspace(.6, 1.7, 40))
    last, middle, half = F._room
    hand, elbow = (S.matrix(F.card.side(F.card.body[k], "right"))[:, :3, 3] for k in ("hand", "forearm"))
    head = F._goes(S, last, middle)
    for k in (0.0, .5):  # neither the hand nor the lower arm
        off = (hand + k * (elbow - hand) - head) / np.asarray(half)
        assert np.linalg.norm(off, axis=1).min() > .95
