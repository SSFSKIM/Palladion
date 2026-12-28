"""A hand that closes on a thing's own skin, and the thing where that hand has it."""

import numpy as np
import pytest

import palladion as P
from palladion.figures import grasp, record, skin, vrm
from palladion.figures import turns as T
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


def test_what_is_mirrored_has_its_inside_inside_and_threads_are_skin_too():
    ball = lambda: P.Sphere(radius=.05).shift((.1, 0, 0))  # noqa: E731
    for thing in (P.Group(ball()).stretch(-1, 0, about_point=P.ORIGIN), ball().stretch(-1, 0, about_point=P.ORIGIN)):
        assert _field(thing)(np.array([-.1, 0, 0])) < -.04
    bucket = P.Group(P.Cylinder(radius=.05, height=.1), P.Line((0, 0, .05), (0, 0, .2)))
    assert skin.of(bucket)[..., 2].max() == pytest.approx(.2, abs=.002) and _field(bucket)(np.array([0, 0, .15])) < .002
    assert skin.of(P.Group(bucket).shift((1, 0, 0)))[..., 0].min() == pytest.approx(.95, abs=.002)


def test_a_skin_of_very_many_pieces_is_taken_as_it_is():
    ball = _field(P.Sphere(radius=.05, resolution=(384, 384)))
    assert ball(np.zeros(3)) < -.04


def test_the_nearest_place_of_a_piece():
    tri = np.array([[[0, 0, 0], [1.0, 0, 0], [0, 1.0, 0]]])
    for p, q in (((.2, .2, .5), (.2, .2, 0)), ((-1, -1, 0), (0, 0, 0)), ((1, 1, 1), (.5, .5, 0)), ((.5, -1, 0), (.5, 0, 0))):
        assert np.allclose(skin.nearest(tri, np.array(p, float)), q)


def test_a_hoop_larger_than_the_hand_is_taken_by_its_rim(file):
    s, girl = P.Scene(), P.Figure(file, alive=0)
    hoop = P.Torus(.3, .008).move_to((-.12, -.35, 1.1))
    s.add(girl, hoop)
    s.play(P.Act(girl, {1.0: {"right hand": {"at": hoop, "holds": hoop}}}))
    hand, S = girl.plain.hand("right"), girl._state_now()
    M = S.matrix(girl.plain.card.side(girl.plain.card.body["hand"], "right"))[0] @ np.linalg.inv(girl.plain.rig.bones[girl.plain.card.side(girl.plain.card.body["hand"], "right")]["rest"])
    palm = (M @ np.r_[hand.wrist + hand.frame @ hand.grip("palm", None), 1])[:3]
    assert float(skin.Field(skin.of(hoop), palm, .4)(palm)) < .05


def test_a_hand_is_on_a_member_and_goes_on_being_on_it(file):
    s, girl, boy = P.Scene(), P.Figure(file, alive=0), P.Figure(file, alive=0).shift((0, 1, 0))
    lamp = P.Group(P.Cylinder(radius=.05, height=.1), P.Torus(.03, .005).rotate(P.PI / 2, axis=P.RIGHT).shift((0, 0, .09))).move_to((-.2, -.35, 1.1))
    s.add(girl, boy, lamp)
    where = lambda: np.subtract(lamp[1].get_center(), girl._part_now("right hand"))  # noqa: E731
    s.play(P.Act(girl, {.8: {"right hand": {"at": lamp[1], "holds": lamp, "with": "pinch"}}}))
    took = where()
    assert np.linalg.norm(took) < .2
    s.play(P.Act(girl, {.5: {"left hand": {"at": lamp[1]}}}))
    assert np.linalg.norm(where()) == pytest.approx(np.linalg.norm(took), abs=.004)  # she leans, and it with her
    assert np.linalg.norm(np.subtract(lamp[1].get_center(), girl._part_now("left hand"))) < np.linalg.norm(np.subtract(lamp[0].get_center(), girl._part_now("left hand")))


def _bend(arm, bone):
    M = arm._state_now().matrix(bone)[0] @ np.linalg.inv(arm.plain.rig.bones[bone]["rest"])
    return M[:3, :3]


def test_a_pose_that_is_set_closes_a_claw_as_an_act_does():
    got = []
    for plays in (True, False):
        s, arm, ring = P.Scene(), claw(), P.Torus(.05, .012).move_to((.3, -.5, .3))
        s.add(arm, ring)
        takes = {"claw": {"at": ring, "holds": ring}}
        s.play(P.Act(arm, {1.0: takes})) if plays else arm.set_pose(takes)
        got.append(_bend(arm, "claw").T @ _bend(arm, "f 3"))
    assert np.allclose(*got, atol=.02) and np.trace(got[0]) < 2.9


@pytest.mark.parametrize("fingers", [{"thumb": 1, "index": 1}, {"thumb": 2, "index": 4}, {"b": 2, "a": 3, "c": 2}, {"thumb": 1, "index": 2, "middle": 2}])
def test_grabbers_of_any_number_of_joints_close(fingers):
    def made(names, arm=("boom", "stick", "wrist")):
        at = {"boom": (0, 0, .6), "stick": (0, -.45, 1.0), "wrist": (0, -.9, .8)}
        bones, parts, up = {}, {}, None
        for b in arm:
            bones[b], up = at[b] if up is None else (up, at[b]), b
        for i, f in enumerate(sorted(fingers)):
            way = np.array([.05 * np.cos(2.1 * i), 0, .05 * np.sin(2.1 * i)]) if f != "thumb" else np.array([.05, 0, 0])
            way = -way if f == "index" and "middle" not in fingers else way if f == "thumb" else way - np.array([.1, 0, 0]) * ("middle" in fingers)
            up, p = "wrist", np.array([0, -.95, .8]) + way
            for k in range(fingers[f]):
                q = p + (0, -.12 / fingers[f], 0)
                bones[f"{f} {k}"], up = (up, tuple(p)), f"{f} {k}"
                parts[up] = P.Line3D(p, q, thickness=.014)
                p = q
        limb = {"bones": arm, "to": (0, -1.03, .8), "fingers": {f: [f"{f} {k}" for k in range(fingers[f])] for f in names}}
        return P.Figure.made("grabber", bones, parts=parts, limbs={"grab": limb})

    ways = [made(names).plain.hand("grab") for names in (list(fingers), list(fingers)[::-1])]
    assert np.allclose(ways[0].palm, ways[1].palm)
    for arm in (("boom", "stick", "wrist"), ("wrist",)):
        s, grab = P.Scene(), made(list(fingers), arm)
        ball = P.Sphere(radius=.02).move_to((.1, -1.0, .7) if len(arm) == 1 else (.2, -.6, .5))
        s.add(grab, ball)
        s.play(P.Act(grab, {1.0: {"grab": {"at": ball, "holds": ball}}}))
        assert max(3 - np.trace(_bend(grab, "wrist").T @ _bend(grab, f"{f} {n - 1}")) for f, n in fingers.items()) > .02


def test_a_book_that_was_turned_on_its_way_is_taken_as_it_then_is(file):
    s, girl = P.Scene(), P.Figure(file, alive=0)
    book = P.Box(.12, .2, .02).move_to((.1, -.35, 1.1))
    s.add(girl, book)
    s.play(P.Act(girl, {.6: {"left hand": {"at": book, "holds": book, "palm": "up", "fingers": "forward"}}, 1.2: {"left hand": {"at": (0, -.35, 1.2), "palm": "in", "fingers": "forward"}},
                        2.0: {"right hand": {"at": book, "holds": book, "palm": "in", "fingers": "forward"}}}))
    F, S = girl.plain, girl._state_now()
    hand, where = F.hand("right"), skin.Field(skin.of(book), book.get_center(), .4)
    M = S.matrix(F.card.side(F.card.body["hand"], "right"))[0] @ np.linalg.inv(F.rig.bones[F.card.side(F.card.body["hand"], "right")]["rest"])
    palm = (hand.wrist + hand.inside @ hand.frame.T) @ M[:3, :3].T + M[:3, 3]
    assert float(where(palm).min()) == pytest.approx(0, abs=.022)


def claw():
    """An arm of a machine whose end is a thumb and a finger."""
    bones = {"post": (0, 0, 0), "boom": ("post", (0, 0, .6)), "stick": ("boom", (0, -.45, 1.0)), "claw": ("stick", (0, -.9, .8)),
             "t 1": ("claw", (.03, -.96, .8)), "t 2": ("t 1", (.055, -.99, .8)), "t 3": ("t 2", (.06, -1.03, .8)), "f 1": ("claw", (-.03, -.97, .8)), "f 2": ("f 1", (-.035, -1.02, .8)), "f 3": ("f 2", (-.035, -1.06, .8))}
    rod = lambda a, b: P.Line3D(a, b, thickness=.016)  # noqa: E731
    at = {b: v if not isinstance(v[0], str) else v[1] for b, v in bones.items()}
    parts = {b: rod(at[b], at[c]) for b, c in (("t 1", "t 2"), ("t 2", "t 3"), ("f 1", "f 2"), ("f 2", "f 3"))} | {"t 3": rod(at["t 3"], (.06, -1.06, .8)), "f 3": rod(at["f 3"], (-.035, -1.09, .8)), "claw": P.Sphere(radius=.03).move_to(at["claw"])}
    return P.Figure.made("claw", bones, parts=parts, limbs={"claw": {"bones": ("boom", "stick", "claw"), "to": (0, -1.03, .8), "fingers": {"thumb": ("t 1", "t 2", "t 3"), "index": ("f 1", "f 2", "f 3")}}})


def test_a_limbs_hand_is_looked_at_before_its_program_is_recorded():
    act = claw().plain.act({0: {}, 1.0: {"claw": {"at": (.2, -.7, .6), "palm": "down", "fingers": "forward"}}}, seconds=2)
    F = act.figure
    type(F).hand.cache_clear()
    record.Recording(F, {k: float(np.ravel(v)[0]) for k, v in act.inputs(np.array([1.0])).items()}, lambda told: F.rig(F.said(told, 1), 1), [])
    assert isinstance(F.hand("claw").frame, np.ndarray)


def test_a_claw_takes_a_ring_by_its_side_and_not_by_its_hole():
    s, arm = P.Scene(), claw()
    ring = P.Torus(.05, .012).move_to((.3, -.5, .3))
    s.add(arm, ring)
    s.play(P.Act(arm, {1.0: {"claw": {"at": ring, "holds": ring}}, 1.8: {"claw": {"at": (.2, -.7, .6)}}}))
    S, F = arm._state_now(), arm.plain
    hand, where = F.hand("claw"), skin.Field(skin.of(ring), ring.get_center(), .3)
    at = lambda b, p: (S.matrix(b)[0] @ np.linalg.inv(F.rig.bones[b]["rest"]) @ np.r_[p, 1])[:3]  # noqa: E731
    assert ring.get_center()[2] > .5
    near = []
    for f, b in (("thumb", "t"), ("index", "f")):  # the skin of each is on its skin
        ends = [at(f"{b} {k}", F.rig.bones[f"{b} {k}"]["rest"][:3, 3]) for k in (1, 2, 3)] + [at(f"{b} 3", hand.flesh[f][0])]
        some = np.concatenate([np.linspace(p, q, 9) for p, q in zip(ends, ends[1:])])
        near.append(some[np.argmin([where(p) for p in some])])
        assert -.002 < where(near[-1]) < .011
    assert min(where(p) for p in np.linspace(*near, 9)) < .003  # and it is between them


def _task(thing, hand, down, beside=None):
    """What a hand is to hold whose palm looks along z, all by its own lengths, about the place in its palm."""
    long = float(np.linalg.norm(hand.knuckles - hand.wrist))
    tris = skin.of(thing.scale(long, about_point=P.ORIGIN))
    weight, room = skin.weight(tris)
    beside = None if beside is None else _field(beside.scale(long, about_point=P.ORIGIN), 3 * long)
    return grasp.Task(skin.Field(tris, (0.0, 0.0, 0.0), 3.2 * long), hand.grip("palm", None), weight, np.array(down, float), beside=beside, heavy=float(np.clip(.6 * room / long ** 3, .15, 1.5))), long


def _has(task, hand, got):
    """The row and the turn of a hold that was found, and the spots of each finger from the thing's own place."""
    at, angles, v, *_ = got
    L = T.from_axis(np.asarray(v, float)[None] / max(np.linalg.norm(v), 1e-12), np.array([np.linalg.norm(v)]))[0] if np.any(v) else np.eye(3)
    one = grasp.Rows(at[None], L[None])
    return one, L, {f: one.of_thing(np.concatenate(grasp._spots(grasp.places(hand, f, np.asarray(a, float)[None])), 1))[0] for f, a in angles.items()}


@pytest.fixture(scope="module")
def hand(file):
    return P.Figure(file, alive=0).plain.hand("right")


def test_a_fist_goes_round_a_stick_and_no_finger_through_it(hand):
    task, long = _task(P.Cylinder(radius=.14, height=8, direction=(0, 1, 0)), hand, (0, 1, 0))
    one, _, spots = _has(task, hand, grasp.solved(task, hand, ("palm",)))
    far = {f: float(task.field(p).min()) - hand.flesh[f][1] for f, p in spots.items()}
    assert min(far.values()) > -.08 * long, far
    assert sum(d < .05 * long for f, d in far.items() if f != "thumb") >= 3
    assert float(one.far(task.field, hand.inside).min()) == pytest.approx(0, abs=.03 * long)  # it lies in the palm


def test_what_is_wide_and_heavy_lies_on_a_palm_that_is_turned_up_for_it(hand):
    plate = lambda heavy: _task(P.Cylinder(radius=1.0, height=.12 if heavy else .01), hand, (0, 0, 1))[0]  # noqa: E731  over it is its palm as it is
    task = plate(True)
    one, L, _ = _has(task, hand, got := grasp.solved(task, hand, free=1.0))
    held, hangs = grasp.effort(task, one, hand, got[1])
    assert not hangs and held < .5
    clamped = grasp.solved(task, hand)
    assert got[3] < clamped[3] and held < grasp.effort(task, _has(task, hand, clamped)[0], hand, clamped[1])[0]  # and with less force than as it was
    assert np.linalg.norm(got[2]) > .2


def test_what_has_a_ring_over_its_weight_hangs(hand):
    lantern = P.Group(P.Cylinder(radius=1.1, height=1.8).shift((0, 0, -1.4)), P.Torus(.45, .05).rotate(P.PI / 2, axis=P.RIGHT)).rotate(P.PI / 2, axis=(0, -1, 0))
    task, long = _task(lantern, hand, (1, 0, 0))
    one, *_ = _has(task, hand, got := grasp.solved(task, hand, free=1.0))
    much, hangs = grasp.effort(task, one, hand, got[1])
    assert hangs and much < .4


def test_no_finger_goes_into_a_hole_by_itself(hand):
    task, long = _task(P.Torus(.45, .22), hand, (1, 0, 0))
    _, _, spots = _has(task, hand, grasp.solved(task, hand, free=1.0))
    deep = {f: float(np.where((off := task.field(p)) > 0, task.field.within(p), 0.0).max()) for f, p in spots.items()}
    assert max(deep.values()) < .12 * long, deep
    assert float(task.field.within(np.zeros((1, 3)))[0]) > .1 * long and float(task.field.within(np.array([[long, 0, 0]]))[0]) <= 0  # that is its hole


def test_a_hand_with_a_thing_on_a_table_has_its_fingers_on_the_table(hand):
    ball, table = P.Sphere(radius=.4), P.Box(8, 8, .2).shift((0, 0, .5))
    task, long = _task(ball, hand, (0, 0, 1), table)
    got = grasp.solved(task, hand, free=1.0)
    one, _, spots = _has(task, hand, got)
    lies = _has(task, hand, (got[0], got[4], got[2]))[2]
    deep = lambda spots: max(float((hand.flesh[f][1] - task.beside(p)).max()) for f, p in spots.items() if f != "thumb")  # noqa: E731
    assert deep(lies) < .5 * hand.flesh["index"][1] and deep(lies) <= deep(spots) + 1e-9
    assert float(one.far(task.beside, hand.inside).min()) > -.02 * long
    out, wide, _ = grasp.cleared(task, one, hand, {f: np.asarray(a, float)[None] for f, a in got[1].items()})
    assert all(np.allclose(out[f][0], got[4][f]) for f in out) and all(0 <= w[0] <= 1 for w in wide.values())


def test_a_hand_takes_no_hold_that_its_arm_does_not_come_to(hand):
    task, long = _task(P.Cylinder(radius=.14, height=1.5, direction=(0, 1, 0)), hand, (1, 0, 0))
    for reach in (None, (*(np.array([-3.0, 0, 0]) * long), 2.7 * long)):
        task.reach = reach
        one, L, _ = _has(task, hand, grasp.solved(task, hand, free=1.0))
        far = float(np.linalg.norm(task.at - one.at[0] @ L.T - np.array([-3.0, 0, 0]) * long)) / long
        if reach is not None:
            assert far < 2.85 or far < free - .1
        free = far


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


def test_how_much_of_a_thing_a_hand_hides(file):
    """Of a disc, a watch, a coin: half by a hand that lies over it, little by one that has it by its edge; for this a pinch pays."""
    hand = P.Figure(file).plain.hand("right")
    long, one = grasp._long(hand), np.eye(3)[None]
    task = grasp.Task(_field(P.Cylinder(radius=.35 * long, height=.08 * long), 3.2 * long), np.zeros(3), np.zeros(3), np.array((0, 0, -1.0)))
    flat = {f: grasp.row("flat", f, hand) for f in hand.bones}
    tips = max(float(grasp.places(hand, f, a[None])[0, -1, 0]) for f, a in flat.items())
    over, edge = (grasp._hidden(task, grasp.Rows(np.array([(x, 0.0, .1 * long)]), one), hand, flat) for x in (.9 * long, tips + .3 * long))
    assert over > .15 and edge < .3 * over
