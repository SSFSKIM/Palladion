"""Nothing of a figure jumps: not as a pose is taken up under a walk, as a walk begins or ends, as a control is first spoken of."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.acting import Act, Walk
from palladion.rig.figure import Rig
from palladion.rig.tests.test_figure import D, place, values, watched
from palladion.rig.tests.test_paces import CHAINS, DOG

RATE = 240
LOW = {"hips": {"shift": (0, -.5)}}


def dog(**kw) -> Rig:
    return Rig(joints=DOG, chains=CHAINS, sides=("hindleg", "foreleg"), profile="right", **kw)


def girl(**kw) -> Rig:
    return Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8), "shoulder": (.4, 3.0), "elbow": (.8, 2.4), "hand": (.95, 1.7),
                       "hip": (.2, 1.8), "knee": (.24, 1.0), "foot": (.22, .12)},
               chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"), **kw)


def two(**kw) -> Rig:
    """A figure whose two legs hang from one joint."""
    return Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "head": (0, 3.8), "shoulder": (.4, 3.0), "elbow": (.8, 2.4), "hand": (.95, 1.7), "knee": (.12, 1.0), "foot": (.2, .12)},
               chains={"body": "hips chest head", "arm": "chest shoulder elbow hand", "leg": "hips knee foot"}, sides=("arm", "leg"), **kw)


hill = lambda x: .25 * max(x - 3, 0)  # noqa: E731
side_on = lambda **kw: girl(profile="right", **kw)  # noqa: E731
FILMS = {
    "a crouch, a walk in it, and up": (girl, lambda g: (Act(g, {.4: LOW}), Walk(g, by=1.5), Act(g, {.4: g.rest}))),
    "the same from the side": (side_on, lambda g: (Act(g, {.4: LOW}), Walk(g, by=1.5), Act(g, {.4: g.rest}))),
    "a lean aside and a walk": (girl, lambda g: (Act(g, {.4: {"hips": {"shift": (.5, 0)}}}), Walk(g, by=1.5))),
    "a kneel out of a crouch": (side_on, lambda g: (Act(g, {.4: LOW}), Act(g, {.5: {"left knee": -60 * D}, 1.0: {"left knee": 0}}), Act(g, {.4: g.rest}))),
    "a crouch and a kneel at once": (side_on, lambda g: (Act(g, {.5: LOW | {"left knee": -60 * D}, 1.0: g.rest}),)),
    "a kick and a walk": (girl, lambda g: (Act(g, {.4: {"left hip": 40 * D}}), Walk(g, by=1.5), Act(g, {.4: g.rest}))),
    "a turn of the hips under a crouch": (girl, lambda g: (Act(g, {.4: {"hips": 20 * D}}), Act(g, {.4: LOW}), Act(g, {.5: g.rest}))),
    "legs from one joint": (two, lambda g: (Act(g, {.4: LOW}), Walk(g, by=1.2), Act(g, {.4: g.rest}))),
    "to stand at ease and crouch": (girl, lambda g: (Walk(g, by=1.5, stand="easy"), Act(g, {.4: LOW}), Act(g, {.4: g.rest}))),
    "four legs crouch and go": (dog, lambda g: (Act(g, {.4: {"hips": {"shift": (-.2, -.4)}, "back": -8 * D}}), Walk(g, by=5, mood=["walk", "gallop"]), Act(g, {.4: g.rest}))),
    "four legs lean aside": (dog, lambda g: (Act(g, {.4: {"hips": {"shift": (.4, 0)}}}), Walk(g, by=3), Act(g, {.4: g.rest}))),
    "four legs up a slope": (dog, lambda g: (Walk(g, by=5, mood="trot", ground=hill), Act(g, {.4: {"back": -10 * D}}), Walk(g, by=2))),
    "a gallop slows to a walk": (dog, lambda g: (Walk(g, by=6, mood=["gallop", "walk"]), Walk(g, by=4.19, mood="gallop"))),
}


@pytest.mark.parametrize("name, alive", [*((n, 0) for n in FILMS), ("a crouch, a walk in it, and up", 1), ("four legs crouch and go", 1)])
def test_no_joint_jumps(name, alive, pld_ir, tmp_path) -> None:  # noqa: F811
    make, plays = FILMS[name]
    g, s = make(alive=alive), P.Scene(fps=RATE)
    s.add(g)
    joints = [j for j in g.skeleton.order if j != g.skeleton.root]
    dots = watched(s, *(g[j] for j in joints))
    for one in plays(g):
        s.play(one)
    f = values(s, tmp_path, pld_ir)
    at = np.array([[place(x, d) for d in dots] for x in f])
    step = np.linalg.norm(np.diff(at, axis=0), axis=2)
    jumps = np.linalg.norm(np.diff(at, 2, axis=0), axis=2)  # a move is about as large as the one before it
    worst = np.unravel_index(jumps.argmax(), jumps.shape)
    most = .09 if make is dog else .045  # an elbow folds fast as a galloping foot leaves; four times the rate has a fifth of it
    assert jumps.max() < most, f"{joints[worst[1]]} jumps by {jumps.max():.3f} at {worst[0] / RATE:.3f} s, as it moves by {step[worst]:.3f} a frame"


@pytest.mark.parametrize("make", [girl, side_on, two, dog])
@pytest.mark.parametrize("before", [{}, {"hips": 20 * D}, {"left leg": -30 * D, "left hindleg": -30 * D}, {"back": 15 * D, "body": 15 * D}, LOW])
def test_nothing_moves_as_a_control_is_first_spoken_of(make, before) -> None:
    g = make()
    g.set_pose({n: v for n, v in before.items() if n in g.skeleton.chains or n in g.skeleton.rest})
    seen = lambda: np.array([g[j].get_center() for j in g.skeleton.order])  # noqa: E731
    was = seen()
    knees = [j for leg in g.limbs.legs for j in leg[1:]]
    straight = before is not LOW  # a foot that reaches, on a leg as good as straight, stops a little short, as a hand does
    for say in (lambda: g.set_pose({"hips": {"shift": (0, before.get("hips", {}).get("shift", (0, 0))[1] - 1e-6) if isinstance(before.get("hips"), dict) else (0, -1e-6)}}),
                lambda: g.set_pose({knees[0]: 1e-7}), lambda: straight or g[knees[1]].reach(g[knees[1]].get_center()), lambda: straight or g[knees[1]].release(),
                lambda: setattr(g[knees[0]], "bend", None)):
        say()
        assert np.abs(seen() - was).max() < 2e-3, (before, g.skeleton.order[np.abs(seen() - was).max(1).argmax()])
