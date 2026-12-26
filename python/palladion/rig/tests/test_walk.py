"""Walks: feet that stay where they are put, hips that the legs can carry, from standing to standing."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import rate
from palladion.core import Scene, Tracker
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.paces import mix
from palladion.rig.skeleton import Skeleton
from palladion.rig.stance import EASY, Stance, answer, leaned
from palladion.rig.tests.test_drawings import evaluated, number
from palladion.rig.walk import GAITS, LONGEST, NATURAL, Gait, Sole, Walk, farthest

SOLE = Sole(.09, .06, .13)


def side_on(at: float = 0.0) -> Skeleton:
    joints = {"hips": (0, .92), "chest": (0, 1.24), "neck": (0, 1.50), "head": (.02, 1.62), "shoulder": (.012, 1.42), "elbow": (0, 1.13),
              "hand": (.03, .87), "hip": (.01, .90), "knee": (.02, .50), "foot": (0, .09)}
    return Skeleton({n: (x + at, y) for n, (x, y) in joints.items()},
                    {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))


def front() -> Skeleton:
    return Skeleton({"hips": (0, .95), "chest": (0, 1.25), "neck": (0, 1.5), "head": (0, 1.62), "shoulder": (.17, 1.43), "elbow": (.27, 1.15), "hand": (.30, .88),
                     "hip": (.09, .90), "knee": (.10, .50), "foot": (.10, .09)},
                    {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))


def solved(w: Walk, q: float):
    return w.of.placed(w.moves(q, m=np), np)


def sole(p, s: Sole, side: str) -> np.ndarray:
    """Heel and ball in a pose, the foot drawn as it stands at rest."""
    a = p[f"{side} foot"].turn
    return np.array([(p[f"{side} foot"].x + math.cos(a) * x + math.sin(a) * s.ankle, p[f"{side} foot"].y + math.sin(a) * x - math.cos(a) * s.ankle)
                     for x in (-s.heel, s.ball)])


@pytest.mark.parametrize("name", GAITS)
@pytest.mark.parametrize("by", [5.0, -5.0])
def test_a_foot_on_the_ground_does_not_slide_and_none_goes_under_it(name: str, by: float) -> None:
    s = side_on()
    w = Walk(s, by, name, sole=SOLE)
    flip = SOLE if by > 0 else Sole(SOLE.ankle, SOLE.ball, SOLE.heel)  # a figure drawn the other way round
    stood = {"left": [], "right": []}
    for q in np.arange(0, w.end, 1 / 48):
        p = solved(w, q)
        for side in stood:
            at = sole(p, flip, side)
            assert at[:, 1].min() > -.004, (q, side)
            stood[side].append(at)
    for side, at in stood.items():
        at = np.array(at)
        for point in (0, 1):  # whatever of heel and ball is down at two moments, one after the other, is on one place
            down = np.abs(at[:, point, 1]) < 1e-4
            both = down[1:] & down[:-1]
            assert both.sum() > 20 and np.abs(np.diff(at[:, point, 0]))[both].max() < 2e-3, (name, side)
    # It arrives, whole, as it stood.
    p = solved(w, w.end)
    for j, (x, y) in s.rest.items():
        assert np.allclose((p[j].x, p[j].y, p[j].turn), (x + by, y, 0), atol=1e-6), j
    assert all(np.allclose((p.x, p.y, p.turn), (*s.rest[j], 0), atol=1e-6) for j, p in solved(w, 0).items())


@pytest.mark.parametrize("name", GAITS)
def test_nothing_jumps(name: str) -> None:
    w = Walk(side_on(), 4.0, name, sole=SOLE)
    q = np.linspace(0, w.end, round(w.end * 960) + 1)
    for what, v in w.rows(q).items():
        # A step's worth of any motion takes a good part of a step: from one 960th to the next there is little of it.
        assert np.abs(np.diff(v)).max() < (.05 if what in ("slack", "left knee", "right knee") else .02), what


def test_the_legs_carry_the_hips_and_a_runner_leaves_the_ground() -> None:
    s = side_on()
    for name in GAITS:
        w = Walk(s, 5.0, name, sole=SOLE)
        up = max(min(sole(p, SOLE, side)[:, 1].min() for side in ("left", "right"))
                 for p in (solved(w, q) for q in np.linspace(1, w.steps, 200)))
        assert up > .03 if GAITS[name].double < 0 else up < 2e-3, name
    # A longer step lets the hips down further; a gait of any figure is a gait of its double.
    low = [Walk(s, 5.0, NATURAL.but(stride=x, bounce=0), sole=SOLE).rows(np.linspace(1.5, 3.5, 200))["y"].min() for x in (.5, .7, .9)]
    assert low[0] > low[1] > low[2]
    big = Skeleton({n: (2 * x, 2 * y) for n, (x, y) in {j.removeprefix("left "): p for j, p in s.rest.items() if not j.startswith("right ")}.items()},
                   {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))
    a, b = Walk(s, 5.0, sole=SOLE).rows([2.3]), Walk(big, 10.0, sole=Sole(.18, .12, .26)).rows([2.3])
    for k in a:
        assert math.isclose(float(b[k][0]), float(a[k][0]) * (2 if k in ("x", "y") or k.endswith((" x", " y")) else 1), abs_tol=1e-9), k


def slides(w: Walk, s: Sole = SOLE, step: float = 1 / 48) -> float:
    """How far whatever of heel and ball is on the level ground at two moments, one after the other, goes between them."""
    most, p = 0.0, [solved(w, q) for q in np.arange(0, w.end, step)]
    for side in ("left", "right"):
        at = np.array([sole(x, s, side) for x in p])
        assert at[:, :, 1].min() > -.004, side
        down = np.abs(at[:, :, 1]) < 1e-4
        most = max(most, np.abs(np.diff(at[:, :, 0], axis=0))[down[1:] & down[:-1]].max())
    return most


def strays(w: Walk, step: float = 1 / 96) -> float:
    """How far a foot goes in all while it stands, from its landing to its next leaving."""
    most = 0.0
    for part, begin in zip(w.parts, w.stops):
        for side in (0, 1):
            swings = part.swings[side]
            stands = zip([0.0, *(x.on + .21 for x in swings)], [*(x.off - x.took for x in swings), part.end])
            for a, b in stands:
                if b > a:
                    at = np.array([solved(w, begin + q)[f"{('left', 'right')[side]} foot"][:2] for q in np.arange(a, b, step)])
                    most = max(most, np.ptp(at, axis=0).max())
    return most


def ahead(p, side: str) -> float:
    """How far the knee stands before the line from hip to foot."""
    h, k, f = (np.array([p[f"{side} {j}"].x, p[f"{side} {j}"].y]) for j in ("hip", "knee", "foot"))
    v = (f - h) / np.linalg.norm(f - h)
    return float((k - h) @ (-v[1], v[0]))


def test_over_a_hill_and_up_stairs() -> None:
    s = side_on()
    hill = lambda x: .5 * (1 - math.cos(x))  # noqa: E731
    w = Walk(s, 2.0, sole=SOLE, ground=hill)  # it stops on the slope
    for q in np.arange(0, w.end, 1 / 24):
        p = solved(w, q)
        for side in ("left", "right"):
            assert all(y > hill(x) - .012 for x, y in sole(p, SOLE, side)), q
    for side in ("left", "right"):  # and stands on it, heel and ball
        assert all(abs(y - hill(x)) < .012 for x, y in sole(p, SOLE, side)) and p[f"{side} foot"].turn > .3
    # Stairs whose risers are under the feet: a foot is level on the step it reaches, and is lifted no more than it takes.
    for stairs in (lambda x: .17 * min(max(math.floor((x + .1) / .3), 0), 6), lambda x: .17 * min(max(math.floor(x / .3 + 1e-9), 0), 7)):
        w = Walk(s, falls=[.3 * k for k in range(1, 8)], sole=SOLE, ground=stairs)
        for part in w.parts:
            assert all(d.slope == 0 for swings in part.swings for x in swings for d in (x.a, x.b))
            assert all(x.over is None or x.over[1].max() < .15 for swings in part.swings for x in swings)
        for q in np.arange(0, w.end, 1 / 24):
            p = solved(w, q)
            assert all(sole(p, SOLE, side)[1, 1] > stairs(sole(p, SOLE, side)[1, 0]) - .03 for side in ("left", "right")), q
        up = stairs(2.1 + .13) - stairs(.13)
        assert math.isclose(solved(w, w.end)["hips"].y, s.rest["hips"][1] + up, abs_tol=1e-6)


def test_what_a_walk_is_at_a_moment_is_the_same_whatever_else_is_asked() -> None:
    bumps = lambda x: .09 * math.sin(7 * x) * (x > .4) + (.12 if 1.1 < x < 1.25 else 0)  # noqa: E731
    w = Walk(side_on(), 3.0, "tired", sole=SOLE, ground=bumps)
    grid = w.rows(w._grid())
    for i in (0, 77, 200, 311, len(w._grid()) - 1):
        assert all(np.allclose(v[0], grid[n][i], atol=1e-12) for n, v in w.rows(w._grid()[i]).items())


@pytest.mark.parametrize("stand", [None, EASY])
def test_walks_follow_one_another(stand) -> None:
    s = side_on()
    w = Walk(s, 2.0, stand=stand, sole=SOLE).then(3.0, "run").then(-1.5, "sneaky")
    assert len(w.stops) == 4 and slides(w) < 2.5e-3
    for a, b in zip(w.stops, w.stops[1:]):
        middle, way = (a + b) / 2, 1 if b < w.end else -1
        assert min(way * ahead(solved(w, q), side) for q in np.linspace(middle - 1, middle + 1, 20) for side in ("left", "right")) > -1e-6
    q = np.linspace(0, w.end, round(w.end * 960) + 1)
    for what, v in w.rows(q).items():
        assert np.abs(np.diff(v)).max() < (.05 if what in ("slack", "left knee", "right knee") else .025), what
    assert math.isclose(w.rows(w.end)["x"][0] - w.rows(0)["x"][0], 3.5, abs_tol=.07 if stand else 1e-9)  # the weight is on the other leg
    alone = Walk(s, 3.0, "run", first=w.parts[1].first, sole=SOLE, stand=stand)
    a, b = w.rows(w.stops[1] + 2.3), alone.rows(2.3)
    assert all(math.isclose(a[n][0], b[n][0] + 2.0 * n.endswith(("x", " x")), abs_tol=1e-9) for n in a)


def test_a_figure_stands_on_one_leg_and_the_weight_goes_to_the_other() -> None:
    s = front()
    w = Walk(s, 1.0, stand=EASY, sole=SOLE).stand(EASY.on("left")).stand(EASY.on("right"))
    for end, side, other in ((w.stops[2], "left", "right"), (w.stops[3], "right", "left")):
        p = solved(w, end)
        assert p[f"{side} hip"].y > p[f"{other} hip"].y + .02 and p[f"{side} shoulder"].y < p[f"{other} shoulder"].y - .01
        straight = {k: math.dist(p[f"{k} hip"][:2], p[f"{k} foot"][:2]) / w._long(0) for k in (side, other)}
        assert straight[side] > .99 > straight[other]
        assert abs(p["hips"].x - p[f"{side} foot"].x) < abs(p["hips"].x - p[f"{other} foot"].x) - .05
    assert not w.parts[2].swings[0] and not w.parts[2].swings[1]  # the feet stay
    assert slides(w) < 2.5e-3
    # Alive, it moves over feet that don't.
    a, b = (s.placed(w.moves(w.stops[2], np, alive=t), np) for t in (.3, 1.9))
    assert 1e-3 < math.dist(a["left hand"][:2], b["left hand"][:2]) < .03
    assert all(np.allclose(a[f"{x} foot"], b[f"{x} foot"], atol=1e-4) for x in ("left", "right"))


@pytest.mark.parametrize("of", [side_on, front])
def test_a_foot_that_stands_stays_to_the_very_end(of) -> None:
    for w in (Walk(of(), 1.8, sole=SOLE), Walk(of(), 1.0, "strut", stand=EASY, sole=SOLE).stand(None), Walk(of(), .6, begins=EASY, sole=SOLE)):
        assert strays(w) < 1e-4


def test_a_walk_grows_into_a_run_step_by_step() -> None:
    w = Walk(side_on(), gait=["natural"] * 3 + ["happy", "run", "run", "run"], falls=[.6, 1.2, 1.8, 2.5, 3.6, 4.8, 6.0], sole=SOLE)
    assert slides(w) < 2.5e-3
    lean = w.rows([1.5, 6.5])["lean"]
    assert lean[1] < 1.8 * lean[0] < 0
    q = w.taken([-1.0, 0.0, w.seconds(), 1.5 + w.seconds()], [0.0])
    assert np.allclose(q, [0, 0, w.end, w.end]) and w.seconds() < Walk(side_on(), 6.0, "natural").seconds()
    two = Walk(side_on(), 2.0).then(2.0)
    with pytest.raises(ValueError, match="part 2 of the walk begins at 1 s, before part 1, begun at 0 s"):
        two.taken([0.0], [0.0, 1.0])
    for given, words in (({"facing": 1}, "facing"), ({"stand": "easy"}, "stand"), ({"gait": []}, "gait"), ({"by": math.nan}, "a number"),
                         ({"by": None, "falls": [1.6]}, "step 1 goes 1.6 far")):
        with pytest.raises(ValueError, match=words):
            Walk(side_on(), **{"by": 2.0, **given})
    with pytest.raises(ValueError, match="2 gaits for 3 steps"):
        Walk(side_on(), gait=["run", "run"], falls=[1, 2, 3])


@pytest.mark.parametrize("name", [n for n, g in GAITS.items() if g.double >= 0])
def test_a_step_is_as_long_as_the_gait_lets_the_legs_reach(name) -> None:
    s = side_on()
    for by in (1.0, 1.5, 2.0):
        g = GAITS[name].pushed(by)
        w = Walk(s, 4.0, g, sole=SOLE)  # its own stride is no question
        far = farthest(g, w.leg, w.sole)
        assert g.stride * w.leg < .8 * far
        if by != 1.5:
            for falls in ([.99 * far * k for k in range(1, 4)], [.99 * far]):
                assert strays(Walk(s, falls=falls, gait=g, sole=SOLE), 1 / 48) < .012 * w.leg, by
        with pytest.raises(ValueError, match="step 2 goes .* more steps, a smaller `double`, or a run"):
            Walk(s, falls=[.5, .5 + 1.02 * far, .6 + 1.02 * far], gait=g, sole=SOLE)
    Walk(s, falls=[1.9], gait="run", sole=SOLE)


@pytest.mark.parametrize("name", GAITS)
def test_a_short_walk_takes_steps_as_long_as_a_long_one_does(name) -> None:
    s, g = side_on(), GAITS[name]
    stride = g.stride * Walk(s, 1.0, name, sole=SOLE).leg
    low = Walk(s, 9 * stride, name, sole=SOLE).rows(np.linspace(0, 11.5, 1200))["y"].min()
    for far in np.linspace(.2, 9, 60):
        w = Walk(s, far * stride, name, sole=SOLE)
        assert far / w.steps < LONGEST + 1e-6 and (w.steps == max(round(far), 1) or far / round(far) > LONGEST), far
        assert w.rows(w._grid())["y"].min() > 2.2 * low, far  # no lunge, for which the hips would have to drop
        assert g.double < 0 or far * stride / w.steps < .8 * farthest(g, w.leg, w.sole)  # so nobody is told of a step he did not say
    with pytest.raises(ValueError, match="a shorter `stride`"):
        Walk(s, 5.0, NATURAL.but(stride=1.9), sole=SOLE)


def test_steps_that_would_drag_a_foot_along_are_refused() -> None:
    s = side_on()
    for name, legs in (("old", 1.2), ("shy", 1.3), ("natural", 1.6)):
        with pytest.raises(ValueError, match="step 1 goes .* these legs reach .* more steps"):
            Walk(s, falls=[legs * .81, 2 * legs * .81], gait=name, sole=SOLE)


def test_an_arm_leads_with_its_elbow_and_no_forearm_lies_level() -> None:
    """In a usual walk and in a happy one the hand comes to about the waist or the lower chest, the forearm lies along the swing, and the arm goes farther
    back than forwards; the happy one is the livelier by how high it swings."""
    s = side_on()
    high = {}
    for name in ("usual", "natural", "happy", "proud", "strut"):
        w = Walk(s, 6.0, name, sole=SOLE)
        poses = [solved(w, q) for q in np.linspace(1.5, w.steps - 1.5, 200)]
        rise, fore, before = [], [], []
        for p in poses:
            for side in ("left", "right"):
                a, e, h = (p[f"{side} {n}"] for n in ("shoulder", "elbow", "hand"))
                fore.append(math.atan2(h.x - e.x, e.y - h.y))
                rise.append(h.y - p["hips"].y)
                before.append(math.atan2(e.x - a.x, a.y - e.y) - (p["chest"].turn))
        assert max(fore) < math.radians(74), name  # from hanging: level is 90
        assert -min(before) > max(before) > .1, name
        high[name] = max(rise)
        assert high[name] < s.rest["chest"][1] + .06 - s.rest["hips"][1], name
    assert high["happy"] > high["usual"] + .04 > high["natural"]


def test_the_middle_of_one_who_faces_us_goes_round_with_the_shoulders() -> None:
    s = front()
    for by in (4.0, -4.0):
        w = Walk(s, by, "happy", sole=SOLE)
        qs = np.linspace(1.5, w.steps - 1.5, 60)
        turned = np.array([s.twisted(w.moves(q, np), "left shoulder") for q in qs])
        ahead = np.array([(p["left foot"].x - p["right foot"].x) * np.sign(by) for p in (solved(w, q) for q in qs)])
        assert np.ptp(turned) > .4 and np.corrcoef(turned, ahead)[0, 1] < -.7  # its left side comes to us as its left foot is behind


def test_limbs_longer_than_three_joints_and_shorter_ones() -> None:
    joints = {j.removeprefix("left "): p for j, p in front().rest.items() if not j.startswith("right ")}
    s = Skeleton({**joints, "tip": (.32, .80), "toe": (.10, .02)}, {"body": "hips chest neck head", "arm": "chest shoulder elbow hand tip",
                                                                    "leg": "hips hip knee foot toe"}, sides=("arm", "leg"))
    a, b = Walk(front(), 2.0, sole=SOLE), Walk(s, 2.0, sole=SOLE)
    p, o = solved(a, 2.4), solved(b, 2.4)
    assert all(np.allclose(p[j], o[j]) for j in p)
    short = Skeleton({n: p for n, p in joints.items() if n not in ("shoulder", "hip")}, {"body": "hips chest neck head", "arm": "chest elbow hand",
                                                                                       "leg": "hips knee foot"}, sides=("arm", "leg"))
    w = Walk(short, 2.0, "happy", sole=SOLE)
    assert "chest" not in w.moves(2.0, np).turn and slides(w) < 2.5e-3 and abs(solved(w, 2.0)["left hand"].x - solved(w, 3.0)["left hand"].x) > .1


def test_gaits_mix_and_a_mistake_is_named() -> None:
    assert mix(NATURAL, GAITS["tired"], 0) == NATURAL and mix(NATURAL, GAITS["tired"], 1).crouch == GAITS["tired"].crouch
    assert NATURAL.pushed(1) == NATURAL and NATURAL.pushed(1.5).swing > NATURAL.swing
    s = side_on()
    with pytest.raises(ValueError, match="'tried'.*'tired'"):
        Walk(s, 3, "tried")
    with pytest.raises(ValueError, match="distance"):
        Walk(s)
    with pytest.raises(ValueError, match="no such pair.*'wing'.*'leg'"):
        Walk(s, 3, legs="wing")
    with pytest.raises(ValueError, match="two legs"):
        Walk(Skeleton({"a": (0, 0), "b": (1, 0)}, {"arm": "a b"}), 3)
    assert isinstance(NATURAL, Gait)


def test_the_body_answers_its_arms() -> None:
    s, arms = front(), ("left arm", "right arm")
    assert abs(leaned(s, {"left shoulder": 1.0, "right shoulder": 1.0}, arms, np)) < 1e-12 < .5 < leaned(s, {"left shoulder": 1.5}, arms, np) < 1.3
    up = {"left shoulder": 2.6, "left elbow": .4}
    p = s.placed(answer(s, up, back="body", arms=arms, m=np), np)
    assert p["head"].x < -.01 and p["left shoulder"].y - s.rest["left shoulder"][1] > .03
    told = {}
    answer(s, up, back="body", arms=arms, late=lambda key, v: told.setdefault(key, v), m=np)
    assert set(told) == {"lean", "head"}
    with pytest.raises(ValueError, match="'left' leg|\"left\" leg"):
        Stance(weight="middle")


def test_in_a_scene_a_walk_goes_by_any_ease(pld_ir, tmp_path) -> None:  # noqa: F811
    s, w = Scene(fps=24), Walk(side_on(), 3.0, sole=SOLE)
    b = s.beat(2.0)
    s.timeline = s.seq(b)
    q = Tracker(key="q")
    q.value = (0, 0)
    q.tween("value", to=(w.end, 0), during=b, rate=rate.ease_in_out_sine)
    p = w.of.placed(w.moves(q.read("value", 0)))
    out = {}
    for j in ("left foot", "right hand", "head"):
        out[j] = Tracker(key=j)
        out[j].value = (p[j].x, p[j].y)
    s.add(q, *out.values())
    for f, frame in enumerate(evaluated(s, tmp_path, pld_ir, "0:48")):
        n = solved(w, w.end * (1 - math.cos(math.pi * f / 48)) / 2)
        for j in out:
            assert np.allclose([number(frame[j], "value", i) for i in (0, 1)], (n[j].x, n[j].y), atol=5e-4), (f, j)


def test_ways_of_walking_in_turn_take_steps_the_legs_can() -> None:
    from palladion.rig import acting
    from palladion.rig.tests.test_steady import girl

    g = girl(profile="right")
    for first in ("run", "jog", "hurried", "sneaky"):
        for then in GAITS:
            for by in (.7, 2.86, 3.2, 4.09, 6.5):
                g._walks.clear()
                assert acting.Walk(g, by=by, mood=[first, then]).steps >= 1
    with pytest.raises(ValueError, match="names one at least"):
        acting.Walk(g, by=1.0, mood=[])
