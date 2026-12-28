"""How one on four legs lies down, sits and takes its food from the ground: planned by its own build, and written as lines of its card."""

from __future__ import annotations

import math
import tomllib

import numpy as np
import pytest

from palladion_materializer import bodies, resting, standin_figures
from palladion_materializer.recipes import bones, legs

from test_figures_made import form, rig, run

FOUR = "four-legged"
#: Other builds than the stand-in's: short legs, a long back, high in front, thick.
BUILDS = {"as it is": (1, 1, 1), "low": (1, 1, .55), "high": (1, 1, 1.5), "long": (1, 1.4, 1), "stout": (1.6, 1, 1)}


def body(build="as it is"):
    b = standin_figures.standing(form(FOUR))
    b.moved(lambda p: tuple(v * k for v, k in zip(p, BUILDS[build])))
    rows = {n: bodies.row(b.bones, n) for n in ("spine", "neck", "tail", *(f"{s} {k} leg" for s in ("left", "right") for k in ("front", "hind")))}
    return b, resting.Body(b.bones, standin_figures.some(b), b.spots["ground"][2], rows, b.spots["tail's end"])


def moments(its, word, hooves, spots):
    plan = resting.Plan(its, hooves)
    if word == "eats":
        return resting._eats(plan, spots["mouth"], "snout 1")[0]
    return resting._hooves(plan) if hooves else resting._paws(plan, word == "lies")


CASES = [(b, w, h) for b in BUILDS for w, h in (("lies", False), ("lies", True), ("sits", False), ("eats", False), ("eats", True))]


@pytest.mark.parametrize("build, word, hooves", CASES)
def test_nothing_of_it_goes_through_the_ground_and_no_foot_that_stands_slides(build, word, hooves):
    b, its = body(build)
    feet = []
    for pose, tail, over, *longer in moments(its, word, hooves, b.spots):
        made = resting._made(its, pose, tail, over, *longer)
        z = np.array([p[2] for p in resting._skinned(its, made.bones, its.skin)]) / its.high
        assert np.quantile(z, .002) > -.05 and (z < -.02).mean() < .01, "in the ground"
        assert max(made.short) < .03 * its.high, "a leg that doesn't reach"
        feet.append([f.points[-1] for f in made.folds])
    feet = np.array(feet)
    if word == "sits":  # its forelegs stand
        assert np.ptp(feet[:, :2], 0).max() < .02 * its.high
    if word == "eats":
        assert np.ptp(feet, 0).max() < .02 * its.high


@pytest.mark.parametrize("build", BUILDS)
def test_who_lies_is_on_its_belly_and_who_sits_on_its_haunches_before_its_breast(build):
    b, its = body(build)
    for word, hooves in (("lies", False), ("lies", True), ("sits", False)):
        pose, tail, over = moments(its, word, hooves, b.spots)[-1]
        made = resting._made(its, pose, tail, over)
        at = {n: p for n, (_, p) in made.bones.items()}
        hips, breast = (sum(at[f"{s} {k} leg 1"][2] for s in ("left", "right")) / 2 for k in ("hind", "front"))
        low = min(p[2] for p in resting._skinned(its, made.bones, [p for p in its.skin if its._heavy(p) in its.trunk]))
        assert hips < .62 * its.high and low < .22 * its.high
        assert breast > .75 * its.withers[2] if word == "sits" else breast < .75 * its.withers[2]


def test_its_legs_fold_at_their_own_joints():
    b, its = body()
    ends = {h: resting._made(its, *moments(its, "lies", h, b.spots)[-1]) for h in (False, True)}
    fore = lambda made: [p for p in made.folds[0].points]  # noqa: E731
    shoulder, elbow, wrist, end = fore(ends[False])
    assert elbow[1] > shoulder[1] and end[1] < wrist[1] < elbow[1]  # forearm and paw flat ahead of the elbow
    shoulder, elbow, wrist, end = fore(ends[True])
    assert wrist[1] < elbow[1] and end[1] > wrist[1]  # the wrist ahead, and what is beyond it back under the forearm
    for made in ends.values():
        hip, knee, hock, foot = made.folds[2].points
        assert knee[1] < hip[1] and hock[1] > knee[1] and foot[1] < hock[1]


def test_its_mouth_is_on_the_ground_before_its_feet_and_its_neck_does_what_it_can():
    b, its = body()
    course, food = resting._eats(resting.Plan(its, True), b.spots["mouth"], "snout 1")
    pose, _, over, longer = course[-1]
    assert abs(food[2]) < .1 * its.high and food[1] < its.front[0].rest[-1][1]
    assert -sum(over) + pose.turn[0] * -1 < math.pi and longer <= .15


def test_a_card_has_the_words_that_a_kind_has_and_an_answer_for_the_one_that_it_hasnt():
    paws, hooves = (standin_figures.card(form(FOUR, **more)) for more in ({}, {"hooves": True}))
    assert {"sits", "lies", "eats"} <= set(paws["own"]) and "never" not in paws and set(paws["takes"]) == {"sits", "lies", "eats"}
    assert "sits" not in hooves["own"] and "lies down" in hooves["never"]["sits"]
    assert all(len(line.split()) - len(line.split("turn.")[0].split() if "turn." in line else line.split("move.")[0].split()) >= resting.STEPS for line in hooves["own"]["lies"] if " bends." not in line)
    assert tomllib.loads(bodies.toml(hooves))["own"]["lies"] == hooves["own"]["lies"]
    assert not any("bends" in limb for limb in paws["limbs"].values())  # its legs show which way they bend


def test_what_is_said_of_many_moments_grows_with_it():
    card = standin_figures.card(form(FOUR))
    twice = bodies.scaled(card, 2)
    row = lambda c, what: next([float(v) for v in x.split(what)[1].split()] for x in c["own"]["lies"] if what in x)  # noqa: E731
    assert row(twice, "hips move.z") == pytest.approx([2 * v for v in row(card, "hips move.z")], abs=1e-3)
    assert row(twice, "hips turn.x") == row(card, "hips turn.x")
    assert twice["takes"]["lies"] == pytest.approx(card["takes"]["lies"] * math.sqrt(2), abs=.01)


def test_one_whose_legs_go_out_to_its_sides_sinks_between_them():
    b = standin_figures.standing(form(FOUR))
    for s in b.skins.values():
        for i, w in enumerate(s.weights):
            if (much := sum(v for n, v in w.items() if " leg " in n or " toes " in n)) > .5:
                p = s.points[i]
                s.points[i] = (p[0] + math.copysign(1.4 * max(.55 - p[2], 0), p[0]), p[1], p[2])
    for n, (up, p) in b.bones.items():
        if " leg " in n or " toes " in n:
            b.bones[n] = up, (p[0] + math.copysign(1.4 * max(.55 - p[2], 0), p[0]), p[1], p[2])
    card = bodies.card(FOUR, b.bones, b.spots, None, standin_figures.some(b))
    assert "takes" not in card and not any(" leg " in line or " paw " in line for line in card["own"]["lies"])
    assert "sits" not in card["own"] and "lies down" in card["never"]["sits"]  # it is all but down as it stands


def test_toes_hold_the_skin_of_their_feet():
    its, points, _ = _drawn(standin_figures.standing(form(FOUR)))
    kept = its.weights.copy()
    toe = its.names.index("left hind toes 1")
    leg = its.parents[toe]
    if not bones.toed(its, points):  # they do already
        assert (its.weights == kept).all()
    its.weights[:, leg] += .7 * its.weights[:, toe]
    its.weights[:, toe] *= .3
    whole = its.weights[:, [leg, toe]].sum(1)
    assert "left hind toes" in bones.toed(its, points)
    front = (whole > .5) & (points[:, 1] < its.places[toe, 1] - .5 * np.linalg.norm(its.places[toe] - its.places[leg]))
    assert front.any() and (its.weights[front, toe] / whole[front]).min() > .95
    assert its.weights[:, [leg, toe]].sum(1) == pytest.approx(whole)


# -- the recipe --------------------------------------------------------------------------------------------------
def test_the_recipe_asks_for_hooves_and_writes_what_they_change(tmp_path):
    for hooves in (False, True):
        (at := tmp_path / str(hooves)).mkdir()
        done = run(at, rig(FOUR), FOUR, **({"hooves": True} if hooves else {}))
        assert done["ok"], done
        card = tomllib.loads((at / "out" / "card.toml").read_text())
        assert ("sits" in card.get("never", {})) is hooves and "eats" in card["own"]


def another_leg(which="left hind leg", away=(0.0, -.16, 0.0)):
    """A stand-in with one leg twice, as a model draws it that saw the far one behind the near one: it goes with the bones of that."""
    b = standin_figures.standing(form(FOUR))
    s = b.skins["body"]
    of = [sum(v for n, v in w.items() if n.startswith(which) or n.startswith(which.replace("leg", "toes"))) > .5 for w in s.weights]
    new = {i: len(s.points) + k for k, i in enumerate(i for i, on in enumerate(of) if on)}
    for i in list(new):
        s.points.append(tuple(p + d for p, d in zip(s.points[i], away)))
        s.weights.append(dict(s.weights[i]))
    s.faces.extend([tuple(new[i] for i in f) for f in s.faces if all(i in new for i in f)])
    return b


def test_a_mesh_with_a_leg_over_or_without_one_is_refused_and_says_why(tmp_path):
    has = legs.counted(*_drawn(another_leg()))
    assert has.over == ["one more beside its left hind leg"] and not has.bare
    done = run(tmp_path, rig(FOUR, of=another_leg()), FOUR)
    assert not done["ok"] and done["unfit"] == "mesh"
    assert "one more beside its left hind leg" in done["reason"] and "stands on 4" in done["reason"]
    b = standin_figures.standing(form(FOUR))
    its, points, faces = _drawn(b)
    gone = its.weights[:, [i for i, n in enumerate(its.names) if n.startswith("right front") and not n.endswith(" 1")]].sum(1) > .3
    has = legs.counted(its, points, faces[~gone[faces].any(1)])
    assert has.bare == ["right front leg"] and not has.over


def _drawn(b):
    return _named(b), np.array(b.skins["body"].points), np.array(b.skins["body"].faces)


def _named(b) -> bones.Named:
    names = list(b.bones)
    weights = np.zeros((len(b.skins["body"].points), len(names)))
    for i, w in enumerate(b.skins["body"].weights):
        for n, v in w.items():
            weights[i, names.index(n)] += v
    return bones.Named(names, [-1 if b.bones[n][0] is None else names.index(b.bones[n][0]) for n in names], np.array([b.bones[n][1] for n in names]), weights)


@pytest.mark.parametrize("kind", ["four-legged", "bird", "songbird", "upright", "person"])
def test_bodies_with_as_many_legs_as_they_should_have_pass(kind):
    b = standin_figures.standing(form(kind))
    has = legs.counted(*_drawn(b))
    assert not has.over and not has.bare and has.stands == (4 if kind == "four-legged" else 2)


def test_under_a_long_coat_nothing_is_counted_and_whoever_chooses_is_told():
    b = standin_figures.standing(form(FOUR))
    s, x, y = b.skins["body"], (-.2, .2), (-.35, .45)
    first = len(s.points)
    s.points.extend([(a, c, z) for z in (.01, .6) for a, c in ((x[0], y[0]), (x[1], y[0]), (x[1], y[1]), (x[0], y[1]))])
    s.weights.extend([{"hips": 1.0}] * 8)
    for k in range(4):
        j = (k + 1) % 4
        s.faces.extend([(first + k, first + j, first + 4 + j), (first + k, first + 4 + j, first + 4 + k)])
    has = legs.counted(*_drawn(b))
    assert has.hidden and not has.over and not has.bare

