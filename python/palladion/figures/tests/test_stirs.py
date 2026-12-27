"""Nobody is still who does nothing: hips, chest, head and arms go on by a little, as recordings of people show it, and what a hand touches stays touched."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.figures import standing
from palladion.figures import turns as T
from palladion.figures.figure import Figure

from .test_stage import file  # noqa: F401  (a fixture)

AT = np.arange(0.0, 20.0, 1 / 30)


def moved(f, says, alive=1.0, at=AT):
    """Where hips, feet and hands are at each moment, the hands from their shoulders and as the chest is turned, and how the chest is turned."""
    c, S = f.card, f.act(says, alive=alive).state(at)
    where = lambda k, s="left": S.matrix(b if k == "hips" else c.side(b, s))[:, :3, 3] if (b := c.body[k]) else None  # noqa: E731
    chest = T.unit(np.swapaxes(S.matrix(c.body["chest"])[:, :3, :3], 1, 2))
    hands = {s: np.einsum("nij,nj->ni", chest, where("hand", s) - where("arm", s)) for s in ("left", "right")}
    return {"hips": where("hips"), "left foot": where("foot"), "right foot": where("foot", "right"), **hands}, chest


def quick(x):
    """How much something goes to and fro within a second or so, but for where it goes to slowly."""
    k = np.ones(45) / 45
    slow = np.stack([np.convolve(v, k, "same") for v in x.reshape(len(x), -1).T], 1)
    return float(np.sqrt(((x.reshape(len(x), -1) - slow)[30:-30] ** 2).sum(1).mean()))


def test_who_does_nothing_is_never_still_and_stands_where_it_stood(file):  # noqa: F811
    f = Figure(file)
    (its, chest), (none, straight) = moved(f, {0: {}}), moved(f, {0: {}}, alive=0.0)
    leg, arm = f._leg, float(np.linalg.norm(none["left"][0]))
    assert .001 * leg < quick(its["hips"]) < .02 * leg
    assert all(.003 * arm < quick(its[s]) < .05 * arm for s in ("left", "right"))
    assert .003 < quick(chest) < .05
    assert max(quick(v) for v in none.values()) < 1e-9 and quick(straight) < 1e-9
    still = np.linalg.norm(np.diff(its["left foot"], axis=0), axis=1) < 1e-3 * leg
    assert still.mean() > .75  # but for the steps from one leg to the other, its feet are put


def test_it_comes_round_without_a_seam_and_no_two_stir_alike():
    for part, ways in standing.STIRS.items():
        a, b = standing.stirs(np.array([0.0]), 3, part), standing.stirs(np.array([standing.STIRRED]), 3, part)
        assert len(a) == len(ways) and np.allclose(a, b, atol=1e-9)
        assert not np.allclose(a, standing.stirs(np.array([0.0]), 4, part))


def test_a_hand_in_the_air_drifts_and_fingers_on_a_place_stay_there(file):  # noqa: F811
    f = Figure(file)
    c, top = f.card, f.rig.bones[f.card.side(f.card.body["arm"], "right")]["rest"][:3, 3]
    place = tuple(float(v) for v in f._to_scene(top + [0.0, -.6 * np.linalg.norm(top - f.rig.bones[c.side(c.body["hand"], "right")]["rest"][:3, 3]), -.05]))
    far = {}
    for how in (None, "fingers"):
        S = f.act({0: {"right hand": {"at": place} | ({"with": how} if how else {})}}).state(AT[60:])
        far[how] = quick(S.matrix(c.side(c.body["hand"], "right"))[:, :3, 3])
    assert far[None] > 1.5 * far["fingers"]


def test_fingers_half_close_as_a_hand_hangs(file):  # noqa: F811
    f = Figure(file)
    if f.hand("right") is None:
        pytest.skip("no fingers")
    bone = f.hand("right").bones["middle"][1]
    up = tuple(float(v) for v in f._to_scene(f.rig.bones[f.card.side(f.card.body["arm"], "right")]["rest"][:3, 3] + [0.0, -.3, 0.0]))
    turn = lambda says: T.angle(f.act({0: says}, alive=0.0).state(0.0).local(bone)[0]) if hasattr(T, "angle") else np.arccos(np.clip((np.trace(f.act({0: says}, alive=0.0).state(0.0).local(bone)[0][:3, :3]) - 1) / 2, -1, 1))  # noqa: E731
    assert turn({}) > turn({"right hand": {"at": up}}) + .15


def test_who_gives_reaches_out_and_who_takes_has_the_elbow_bent(file):  # noqa: F811
    s = P.Scene()
    girl, boy = P.Figure(file, alive=0, key="girl").rotate(np.pi, axis=(0, 0, 1), about_point=(0, 0, 0)).shift((0, -1.1, 0)), P.Figure(file, alive=0, key="boy")
    mug = P.Cylinder(radius=.03, height=.09).move_to((-.2, -.36, 1.05))
    s.add(boy, girl, mug)
    s.play(P.Act(boy, {.8: {"right hand": {"at": mug, "holds": mug}}, 1.8: {"right hand": {"gives": girl}}}))
    F, S = boy.plain, boy._state_now()
    c = F.card
    hand, arm = (S.matrix(c.side(c.body[k], "right"))[0, :3, 3] for k in ("hand", "arm"))
    long = np.linalg.norm(np.subtract(*(F.rig.bones[c.side(c.body[k], "right")]["rest"][:3, 3] for k in ("arm", "hand"))))
    assert np.linalg.norm(hand - arm) > .75 * long
    assert .35 * 1.1 < -mug.get_center()[1] < .75 * 1.1  # farther to her than half-way, if anything
