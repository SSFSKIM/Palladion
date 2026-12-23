"""Walks: feet that stay where they are put, hips that the legs can carry, from standing to standing."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import rate
from palladion.core import Scene, Tracker
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.skeleton import Skeleton
from palladion.rig.tests.test_drawings import evaluated, number
from palladion.rig.walk import GAITS, NATURAL, Gait, Sole, Walk, mix

SOLE = Sole(.09, .06, .13)


def side_on(at: float = 0.0) -> Skeleton:
    joints = {"hips": (0, .92), "chest": (0, 1.24), "neck": (0, 1.50), "head": (.02, 1.62), "shoulder": (.012, 1.42), "elbow": (0, 1.13),
              "hand": (.03, .87), "hip": (.01, .90), "knee": (.02, .50), "foot": (0, .09)}
    return Skeleton({n: (x + at, y) for n, (x, y) in joints.items()},
                    {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))


def solved(w: Walk, q: float):
    m = w.moves(q, m=np)
    return w.of.solve(m.turn, swing=m.swing, shift=m.shift, reaches=m.reaches, at=m.at, m=np)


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
        assert np.allclose((p[j].x, p[j].y, p[j].turn), (x + by, y, 0), atol=1e-9), j
    assert all(np.allclose((p.x, p.y, p.turn), (*s.rest[j], 0), atol=1e-9) for j, p in solved(w, 0).items())


@pytest.mark.parametrize("name", GAITS)
def test_nothing_jumps(name: str) -> None:
    w = Walk(side_on(), 4.0, name, sole=SOLE)
    q = np.linspace(0, w.end, round(w.end * 960) + 1)
    for what, v in w.rows(q).items():
        # A step's worth of any motion takes a good part of a step: from one 960th to the next there is little of it.
        assert np.abs(np.diff(v)).max() < (.05 if what in ("held", "left knee", "right knee") else .02), what


def test_the_legs_carry_the_hips_and_a_runner_leaves_the_ground() -> None:
    s = side_on()
    for name in GAITS:
        w = Walk(s, 5.0, name, sole=SOLE)
        up = max(min(sole(p, SOLE, side)[:, 1].min() for side in ("left", "right"))
                 for p in (solved(w, q) for q in np.linspace(1, w.steps, 200)))
        assert up > .03 if name == "run" else up < 2e-3, name
    # A longer step lets the hips down further; a gait of any figure is a gait of its double.
    low = [Walk(s, 5.0, NATURAL.but(stride=x, bounce=0), sole=SOLE).rows(np.linspace(1.5, 3.5, 200))["y"].min() for x in (.5, .7, .9)]
    assert low[0] > low[1] > low[2]
    big = Skeleton({n: (2 * x, 2 * y) for n, (x, y) in {j.removeprefix("left "): p for j, p in s.rest.items() if not j.startswith("right ")}.items()},
                   {"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))
    a, b = Walk(s, 5.0, sole=SOLE).rows([2.3]), Walk(big, 10.0, sole=Sole(.18, .12, .26)).rows([2.3])
    for k in a:
        assert math.isclose(float(b[k][0]), float(a[k][0]) * (2 if k in ("x", "y") or k.endswith((" x", " y")) else 1), abs_tol=1e-9), k


def test_over_a_hill_and_up_stairs() -> None:
    s = side_on()
    hill = lambda x: .5 * (1 - math.cos(x))  # noqa: E731
    w = Walk(s, 2 * math.pi, sole=SOLE, ground=hill)
    x = np.array([p["left foot"].x for p in (solved(w, q) for q in np.arange(0, w.end, .1))])
    assert np.all(np.diff(x) >= -.02)
    for q in np.arange(0, w.end, 1 / 24):
        p = solved(w, q)
        for side in ("left", "right"):
            assert all(y > hill(x) - .03 for x, y in sole(p, SOLE, side)), q  # a flat sole on a round hill
    stairs = lambda x: .17 * min(max(math.floor((x + .1) / .3), 0), 6)  # noqa: E731
    w = Walk(s, falls=[.3 * k for k in range(1, 8)], sole=SOLE, ground=stairs)
    for q in np.arange(0, w.end, 1 / 24):
        p = solved(w, q)
        assert all(sole(p, SOLE, side)[1, 1] > stairs(sole(p, SOLE, side)[1, 0]) - .02 for side in ("left", "right")), q
    assert math.isclose(solved(w, w.end)["hips"].y, s.rest["hips"][1] + 6 * .17, abs_tol=1e-9)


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


def test_in_a_scene_a_walk_goes_by_any_ease(pld_ir, tmp_path) -> None:  # noqa: F811
    s, w = Scene(fps=24), Walk(side_on(), 3.0, sole=SOLE)
    b = s.beat(2.0)
    s.timeline = s.seq(b)
    q = Tracker(key="q")
    q.value = (0, 0)
    q.tween("value", to=(w.end, 0), during=b, rate=rate.ease_in_out_sine)
    m = w.moves(q.read("value", 0))
    p = w.of.solve(m.turn, swing=m.swing, shift=m.shift, reaches=m.reaches, at=m.at)
    out = {}
    for j in ("left foot", "right hand", "head"):
        out[j] = Tracker(key=j)
        out[j].value = (p[j].x, p[j].y)
    s.add(q, *out.values())
    for f, frame in enumerate(evaluated(s, tmp_path, pld_ir, "0:48")):
        n = solved(w, w.end * (1 - math.cos(math.pi * f / 48)) / 2)
        for j in out:
            assert np.allclose([number(frame[j], "value", i) for i in (0, 1)], (n[j].x, n[j].y), atol=5e-4), (f, j)
