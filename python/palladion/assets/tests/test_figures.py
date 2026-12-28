"""Persons and creatures that act before they are there, and the same acts once they are."""

from __future__ import annotations

import json
import math
import warnings

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import walking as W
from palladion.figures.figure import WITHIN
from palladion.figures.limbs import Chain, Limb
from palladion.figures.tests.test_stage import spots
from palladion.generation.generation import RequestRefused
from palladion.rig import walk as G
from palladion.rig.paces import PACES
from palladion.rig.tests.test_figure import values
from palladion_materializer import bodies, standin_figures
from palladion_materializer.blobstore.local import BlobStore
from palladion_materializer.formats.files import dump_files

from .test_assets import bound, home, scene  # noqa: F401  (fixtures)

BODY = {"four-legged": dict(size=(.33, 1.4, 1.0)), "bird": dict(height=.95), "songbird": dict(height=.14), "fish": dict(depth=1.0), "snake": dict(depth=1.2),
        "upright": {},
        "bird with wings": dict(height=.95, wings=2), "four-legged with wings": dict(height=1.4, wings=2), "songbird with wings": dict(height=.14, wings=2)}
#: An act for each kind of body, in its own words and the common ones.
ACTS = {
    "person": {0: {"gaze": (.5, -2, 1.5)}, 1: {"right hand": {"at": (-.2, -.45, 1.1), "hold": 1}, "mouth": {"smile": .5}}, 2: {"left hand": {"at": "chin", "with": "fingers"}, "face": "worried"}, 3: {"hips": {"at": (0, .3, .45)}}},
    "four-legged": {0: {"gaze": (.5, -2, .5)}, 1: {"left front paw": {"at": (.12, -.5, .3)}, "wag": 1, "ears back": 1}, 2: {"left front paw": {"at": "left front foothold"}, "sits": 1}, 3: {"sits": 0, "lies": 1, "neck": {"nod": .1}}},
    "bird": {0: {"gaze": (.5, -2, .5)}, 1: {"left foot": {"at": (.07, -.1, .2)}, "neck out": .5}, 2: {"left foot": {"at": "left foothold"}, "sits": 1, "tail up": 1}},
    "songbird": {0: {"gaze": (.5, -2, .5)}, 1: {"sits": 1, "tail up": 1}, 2: {"sits": 0, "wag": 1, "head": {"nod": .2}}},
    "fish": {0: {"swims": 1}, .5: {"swims": 0, "swims on": 1}, 1: {"fins out": 1, "gaze": (.5, -2, .2)}},
    "bird with wings": {0: {"wings open": 1}, 1: {"flaps": 1, "in flight": 1}, 2: {"flaps": -1, "wings bent": 1}, 3: {"wings open": 0, "flaps": 0, "sits": 1}},
    "four-legged with wings": {0: {"wings open": 1}, 1: {"flaps": 1, "in flight": 1}, 2: {"flaps": -1, "wings bent": 1, "wag": 1}},
    "snake": {0: {"winds": 1}, 1: {"winds on": 1, "rears": .8}, 2: {"coils": 1, "winds": 0, "gaze": (.5, -2, .2)}},
}
ACTS["songbird with wings"] = ACTS["bird with wings"]


def asked(scene, body, name="it", **more):  # noqa: F811
    if body == "person":
        return scene.person(name, "somebody", **{"height": 1.68, **more})
    return scene.creature(name, "an animal", body=body.removesuffix(" with wings"), **{**BODY[body], **more})


def made(home, scene, body, lacks=(), grown=1.0, still=()):  # noqa: F811
    """The one that takes the stand-in's place: another file, by the lock. ``lacks``: bones that it hasn't, and no face; ``still``: those that
    move nothing."""
    asset = scene._declared[-1]
    form = {**asset.form, "extent": [f"{float(v) * grown:.4f}".rstrip("0") for v in asset.form["extent"]]}
    b = standin_figures.standing(form)
    gone = {n for n in b.bones if n.startswith(tuple(lacks)) or "Eye" in n}
    for s in b.skins.values():
        s.keys.clear()
        for w in s.weights:
            for n in [n for n in w if n in gone or n in still]:
                up = n
                while up in gone or up in still:
                    up = b.bones[up][0]
                w[up] = w.get(up, 0) + w.pop(n)
    for n in gone:
        del b.bones[n]
    for n, (up, at) in b.bones.items():
        while up in gone:
            up = up and next((v[0] for k, v in standin_figures.standing(form).bones.items() if k == up), None)
        b.bones[n] = up, at
    store = BlobStore(home / "blobs")
    data = standin_figures.glb(b, form)
    if body == "person":
        blob = store.put_bytes(data)
    else:
        kind = form["card"]
        text = bodies.toml(bodies.card(kind, b.bones, b.spots, standin_figures.SHUT[kind] if "wings" in form else None, standin_figures.some(b) if kind == "four-legged" else (), form.get("hooves", False))).encode()
        rows = [{"path": p, "role": r, "media_type": m, "blob": store.put_bytes(d), "size": len(d)}
                for p, r, m, d in (("figure.glb", "model", "model/gltf-binary", data), ("card.toml", "card", "application/toml", text))]
        blob = store.put_bytes(dump_files(rows, "figure.glb"))
    return blob, data


def settled(home, scene, body, **how):  # noqa: F811
    """The scene again, once the thing is there."""
    blob, data = made(home, scene, body, **how)
    if body == "person":
        bound(home, scene.requests, home / "ward.lock", blob)
    else:
        bound_list(home, scene.requests, blob, data)
    again = P.Scene()
    again.lock_dir = home / "ward.lock"
    return again


def bound_list(home, requests, blob, data):  # noqa: F811
    import palladion.assets.tests.test_assets as T

    store = BlobStore(home / "blobs")
    from palladion_materializer.recipes import measure as M

    was = M.measure
    M.measure = lambda path: {**was(store.get(store.put_bytes(data))), "container": "files"}
    try:
        T.bound(home, requests, home / "ward.lock", blob)
    finally:
        M.measure = was


@pytest.mark.parametrize("body", ACTS)
def test_an_act_plays_before_there_is_anything_and_unchanged_after(home, scene, body):  # noqa: F811
    first = P.Figure(asked(scene, body))
    act = first.act(ACTS[body])
    t = np.linspace(0, 3.5, 8)
    before = act.values(t)
    again = settled(home, scene, body, lacks=("left ear", "right ear", "tail", "left fin", "right fin") if body != "snake" else ())
    it = asked(again, body)
    assert it.bound
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        second = P.Figure(it)
        then = second.act(ACTS[body])
    after = then.values(t)
    assert second.plain.name == first.plain.name == "it"
    assert {k for k in before if k[0] != "hangs"} == {k for k in after if k[0] != "hangs"}
    for k in before:
        if k[0] in ("sits", "wag", "swims", "winds"):
            assert np.allclose(before[k], after[k], atol=1e-9)
    assert np.isfinite(then.points(second.plain.file.skins.meshes and next(iter(second.plain.file.skins.meshes)), t, "skin")).all()


@pytest.mark.parametrize("body", ["person", "four-legged", "bird"])
def test_it_walks_on_the_legs_that_it_has(scene, body):  # noqa: F811
    F = P.Figure(asked(scene, body)).plain
    path = W.Path([(0, 0), (0, -1.5)])
    way = W.Way(F, path, path.long, [PACES["usual"] if body == "four-legged" else G.NATURAL])
    assert len(F.legs) == (4 if body == "four-legged" else 2) and way.steps >= 2
    v = {("walk", k): r for k, r in way.rows.items() if k[0] != "place"}
    n = len(way.times)
    S = F.rig(F.said(v, n), n)
    for leg in F.legs:  # each foot is where the walk has it
        bone = F.card.limbs[leg.name].bones[-1] if leg.name in F.card.limbs else F.card.side(F.card.body["foot"], leg.name.split(" ")[0])
        want = np.stack([way.rows.get((leg.name, k), np.zeros(n)) for k in "xyz"], 1) + leg.end
        assert np.linalg.norm(S.matrix(bone)[:, :3, 3] - want, axis=1).max() < (.05 if body != "four-legged" else .13) * leg.long, leg.name


def _held_over(F, way, ground):
    """How high the lowest of its wings, and of the rest of it, is over the ground, twenty-four times a second."""
    rows = {k: v[np.r_[0:len(way.times) - 1:5, -1]] for k, v in way.rows.items()}
    turn, at = rows["place", "turn"], np.stack([rows["place", k] for k in "xyz"], 1)
    n = len(turn)
    S = F.rig(F.said({("walk", k): v for k, v in rows.items()}, n), n)
    c, s, out = np.cos(turn)[:, None], np.sin(turn)[:, None], []
    for name, m in F.file.skins.meshes.items():
        p = F.file.skins.points(name, S, "skin")
        x, y = c * p[..., 0] - s * p[..., 1] + at[:, :1], s * p[..., 0] + c * p[..., 1] + at[:, 1:2]
        wing = np.bincount(m.p, m.w * np.array([" wing " in b for b, _ in m.joints])[m.first], m.n) > .5
        z = p[..., 2] + at[:, 2:] - ground(x, y)
        out.append([z[:, on].min(1) if on.any() else np.full(n, np.inf) for on in (wing, ~wing)])
    return np.min(out, axis=0)


#: Ways through the air, for one that is a metre tall.
FLIGHTS = {
    "a hop": dict(to=(0, -1, 0), flies=True), "no way at all": dict(to=(0, -.1, 0), flies=True), "level": dict(to=(0, -3, 0), flies=True), "far": dict(to=(0, -12, 0), flies=True),
    "round": dict(to=(4, -1, 0), through=[(1, -3)], flies=True), "up a little": dict(to=(0, -6, .3)), "along the ground, then up": dict(to=(0, -6, 1), through=[(0, -4, 0)]),
    "over something": dict(to=(1.5, -5, 0), through=[(.3, -2, 1.6)]), "and on": dict(to=(0, -6, 0), flies=True, lands=False),
    "over a hill": dict(to=(0, -8), ground=lambda x, y: np.exp(-(y + 4) ** 2 / 2), flies=True), "up a slope": dict(to=(0, -5, .5), ground=lambda x, y: -.1 * y, flies=True)}


@pytest.mark.parametrize("body", [b for b in BODY if b.endswith("with wings")])
def test_nothing_of_one_that_flies_goes_through_the_ground(scene, body):  # noqa: F811
    it = P.Figure(asked(scene, body))
    F, size = it.plain, BODY[body]["height"]
    tops = {}
    for name, how in FLIGHTS.items():
        its = {k: tuple(size * v for v in p) if k == "to" else [tuple(size * v for v in q) for q in p] if k == "through" else p for k, p in how.items()}
        ground = (lambda x, y, of=how["ground"]: size * of(x / size, y / size)) if "ground" in how else lambda x, y: 0 * x
        way = P.Walk(it.copy(), **its | ({"ground": ground} if "ground" in how else {}))._way
        wings, rest = _held_over(F, way, ground)
        stands = min(rest[0], rest[-1])  # on a slope its feet lie flat
        assert wings.min() > .005 * size and rest.min() > min(stands, 0) - 5e-3 * size, name
        z = way.rows["place", "z"]
        tops[name] = z.max() / size
        ends = size * how["to"][2] if len(how["to"]) > 2 else ground(*way.far[0][:2])
        assert z[0] == 0 and (name == "and on" or z[-1] == pytest.approx(ends, abs=1e-3 * size)), name
        assert np.abs(np.gradient(np.gradient(z, way.times), way.times)).max() < 50, name  # it isn't thrown about
    assert .3 < tops["a hop"] < .6 < tops["level"] < tops["far"] < 2.5  # low over a short way, higher over a long one
    assert tops["over something"] == pytest.approx(1.6, abs=.01) and tops["over a hill"] > 1.3


def test_flying_backwards_beats_the_wings_clear_of_the_ground(scene):  # noqa: F811
    bird = P.Figure(asked(scene, "songbird with wings"))
    way = P.Walk(bird, by=-2, flies=True)._way
    assert way.far[0] == pytest.approx((0, 2, 0))
    assert np.ptp(way.rows["word", "flaps"]) > .5
    wings, _ = _held_over(bird.plain, way, lambda x, y: 0 * x)
    assert wings.min() > 0


@pytest.mark.parametrize("body", ["bird", "songbird", "four-legged"])
def test_a_creature_that_never_lands_banks_and_glides(scene, body):  # noqa: F811
    it = P.Figure(scene.creature("it", "an animal", body=body, wings=2, lands=False, width=1))
    assert not it.plain.legs and "sits" not in it.plain.card.own
    assert np.ptp(it.plain.points[:, 0]) == pytest.approx(1, abs=.02)
    open_ = it.plain.state({}).matrix("left wing 5")
    assert np.allclose(open_, it.plain.state({"wings open": 1}).matrix("left wing 5"))
    assert not np.allclose(open_, it.plain.state({"wings open": 0}).matrix("left wing 5"))
    way = P.Walk(it.copy(), to=(2, -3, .8), through=[(0, -1, .4)])._way
    assert way.far[0][2] == pytest.approx(.8) and way.rows["hips", "tilt"].min() < -.1
    assert np.ptp(way.rows["word", "flaps"]) > 1 and np.ptp(way.rows["word", "wings bent"]) > .3
    # An airborne body leans into the bend over several frames, even where the turn itself is brief.
    bank = way.rows["hips", "tilt"]
    assert np.abs(np.diff(np.interp(np.arange(0, way.seconds, 1 / 24), way.times, bank))).max() < .25
    glide = P.Walk(it.copy(), by=2, much=0, lands=False)._way
    assert np.ptp(glide.rows["word", "flaps"]) < .2 and it.plain.stands._says["face", ("number", "in flight")] == 1
    for how in (dict(lands=True), dict(flies=False)):
        with pytest.raises(ValueError, match="cannot land"):
            P.Walk(it.copy(), by=2, **how)
    scene.add(it)
    scene.play(P.Walk(it, by=2), P.Act(it, {.5: {"gaze": (1, -2, 1), "wings open": 1}}))


def test_a_bound_flyer_can_change_size_but_not_land_on_the_old_mesh(home, scene):  # noqa: F811
    body = "bird with wings"
    first = asked(scene, body, lands=False)
    again = settled(home, scene, body)
    with pytest.warns(UserWarning, match="STALE_CONDITIONING"):
        bigger = asked(again, body, lands=False, height=1.9)
    flight = P.Figure(bigger).plain.card.data["goes"]
    assert flight["flies"] is True and flight["pace"] == pytest.approx(math.sqrt(2) * standin_figures.card(first.form)["goes"]["pace"], abs=.01)
    next_scene = P.Scene()
    next_scene.lock_dir = home / "ward.lock"
    with pytest.warns(UserWarning, match="cannot land"):
        now = asked(next_scene, body)
    assert "cannot land" in str(now)


def test_it_walks_through_a_scene(scene):  # noqa: F811
    heron = P.Figure(asked(scene, "bird"))
    scene.add(heron)
    scene.play(P.Walk(heron, by=1), P.Act(heron, {.5: {"gaze": (2, -2, 1)}}))
    assert math.isclose(heron.get_center()[1], -1, abs_tol=.25)


def test_its_act_is_in_the_package_before_and_after(home, scene, pld_ir, tmp_path):  # noqa: F811
    """The one script, built twice: a paw is where the act has it with the stand-in, and with what was made."""
    act = {.3: {"left front paw": {"at": (.12, -.6, .3)}, "gaze": (.5, -2, .5)}}

    def paws(s):
        fox = P.Figure(asked(s, "four-legged"), alive=0)
        s.add(fox)
        fox["left front paw"]
        s.play(P.Act(fox, act))
        rows = spots(values(s, tmp_path, pld_ir), fox, "left front paw")
        want = fox.act(act, alive=0).state([0, .3])
        bone, M = fox._goes_with("left front paw")
        assert np.allclose(rows[[0, -1]], (want.matrix(bone) @ M)[:, :3, 3], atol=1e-5)
        return rows

    before = paws(scene)
    after = paws(settled(home, scene, "four-legged", lacks=("tail",)))
    assert np.abs(before[-1] - before[0]).max() > .1 and np.allclose(before[-1], after[-1], atol=.02)


def test_one_that_sits_has_its_forepaws_where_they_stood_and_its_hind_ones_under_it(scene):  # noqa: F811
    F = P.Figure(asked(scene, "four-legged")).plain
    S, stood = F.state({"sits": 1}), F.state({})
    hip = [x.matrix("hips")[0, 2, 3] for x in (S, stood)]
    assert hip[0] < .65 * hip[1]
    for name, limb in F.card.limbs.items():
        by = S.matrix(limb.bones[-1])[0, :3, 3] - stood.matrix(limb.bones[-1])[0, :3, 3]
        assert abs(by[2]) < .03 and (np.linalg.norm(by) < .01 if "front" in name else -.4 < by[1] < 0), name
    assert _lowest(F, S) > -.03


def _lowest(F, S):
    return min(float(F.file.skins.points(n, S, "skin")[0][:, 2].min()) for n in F.file.skins.meshes)


@pytest.mark.parametrize("pose", [{"lies": 1}, {"lies": .5}, {"eats": 1}, {"lies": 1, "eats": 1}, {"sits": 1, "eats": 1}, {"lies": 1, "head": {"at": "food", "with": "mouth"}}], ids=str)
@pytest.mark.parametrize("hooves", [False, True])
def test_one_that_lies_or_eats_stays_over_the_ground(scene, hooves, pose):  # noqa: F811
    if hooves and "sits" in pose:
        return
    F = P.Figure(asked(scene, "four-legged", hooves=hooves)).plain
    S, stood = F.state(pose), F.state({})
    assert _lowest(F, S) > -.03
    if set(pose) == {"eats"}:  # on its four feet, its mouth where its card has food
        for name, limb in F.card.limbs.items():
            assert np.linalg.norm(S.matrix(limb.bones[-1])[0, :3, 3] - stood.matrix(limb.bones[-1])[0, :3, 3]) < .01, name
        assert np.linalg.norm(F.own_places["mouth"](S)[0] - F.own_places["food"](S)[0]) < .02


def test_a_mouth_that_is_put_where_food_is_goes_there_as_the_word_does(scene):  # noqa: F811
    """`eats` and a place on the ground are one movement; one too far off is not reached by a breast in the ground."""
    F = P.Figure(asked(scene, "four-legged")).plain
    x, y, z = F.own_places["food"](F._at_rest)[0]
    word, put, far = (F.state(p) for p in ({"eats": 1}, {"head": {"at": (x, y, 0), "with": "mouth"}}, {"head": {"at": (x, y - .5, 0), "with": "mouth"}}))
    assert np.abs(word.matrix("spine 1") - put.matrix("spine 1")).max() < .03
    assert _lowest(F, far) > -.03


def test_from_sitting_to_lying_it_goes_down_and_not_twice_as_far(scene):  # noqa: F811
    F = P.Figure(asked(scene, "four-legged")).plain
    for act in ({0: {"sits": 1}, 2: {"sits": 0, "lies": 1}}, {0: {"lies": 1}, 2: {"lies": 0, "sits": 1}}):
        S = F.act(act, alive=0).state(np.linspace(0, 2.4, 25))
        for n in F.file.skins.meshes:
            z = F.file.skins.points(n, S, "skin")[..., 2]
            assert z.min() > -.05 and (z < -.03).mean() < .005, act  # between two ways to fold a leg its elbow is a little lower than in either
    ends = [F.state(p).matrix("hips")[0, 2, 3] for p in ({"sits": 1}, {"lies": 1})]
    between = F.act({0: {"sits": 1}, 2: {"sits": 0, "lies": 1}}, alive=0).state(np.linspace(0, 2.4, 25)).matrix("hips")[:, 2, 3]
    assert min(ends) - .02 < between.min() and between.max() < max(ends) + .1


def test_one_who_eats_and_goes_down_has_its_feet_where_going_down_alone_has_them(scene):  # noqa: F811
    """Its head comes up as it begins to go down, so that no frame between is a body that neither word means: feet in the air, its belly folded into itself."""
    F = P.Figure(asked(scene, "four-legged")).plain
    meshes, feet = F.file.skins.meshes, [limb.bones[-1] for limb in F.card.limbs.values()]

    def goes(act, till=3):
        S = F.act(act, alive=0).state(np.linspace(0, till, 12 * till + 1))
        lowest = np.min([F.file.skins.points(m, S, "skin")[..., 2].min(1) for m in meshes], 0)
        return lowest, max(S.matrix(b)[:, 2, 3].max() for b in feet)

    for word in ("sits", "lies"):
        _, high = goes({0: {}, 2: {word: 1}})
        for act, till in (({0: {"eats": 1}, 2: {"eats": 0, word: 1}}, 3), ({0: {word: 1}, 2: {word: 0, "eats": 1}}, 3), ({0: {"eats": 1}, 2: {word: 1}}, 3), ({0: {"eats": 1}, 1: {"eats": 0}, 2: {word: 1}, 4: {word: 0}}, 5)):
            lowest, top = goes(act, till)
            assert -.05 < lowest.min() and lowest.max() < .003 and top < high + .01, (act, lowest.min(), lowest.max(), top, high)


def test_one_who_will_sit_and_lie_stands_on_its_feet_before(scene):  # noqa: F811
    F = P.Figure(asked(scene, "four-legged")).plain
    S, stood = F.posed({"stands": {}, "sits": {"sits": 1}, "lies": {"lies": 1}, "eats": {"eats": 1}}), F.state({})
    for limb in F.card.limbs.values():
        assert np.linalg.norm(S.matrix(limb.bones[-1])[0, :3, 3] - stood.matrix(limb.bones[-1])[0, :3, 3]) < 1e-3


def test_a_leg_between_two_ways_to_fold_goes_on_without_a_leap(scene):  # noqa: F811
    F = P.Figure(asked(scene, "four-legged")).plain
    S = F.act({0: {"sits": 1}, 2: {"sits": 0, "lies": 1}}, alive=0).state(np.linspace(0, 2.2, 89))
    for name, chain in F.chains.items():
        for bone in chain.limb.bones:
            assert np.linalg.norm(np.diff(S.matrix(bone)[:, :3, 3], axis=0), axis=1).max() < .06, (name, bone)


def test_what_a_pose_says_of_its_mouth_stays_beside_the_word_for_eating(scene):  # noqa: F811
    F = P.Figure(asked(scene, "four-legged")).plain
    at_food = {"lies": 1, "head": {"at": "food", "with": "mouth"}}
    alone, before = F.act({0: at_food}, alive=0).state([0.0]), F.act({0: at_food, 3: {"eats": 1}}, alive=0).state([0.0])
    assert np.allclose(alone.matrix("head"), before.matrix("head"), atol=1e-6)


def test_a_breast_keeps_over_the_ground_wherever_its_origin_is(scene):  # noqa: F811
    for origin in ("ground", "top"):
        F = P.Figure(asked(scene, "four-legged", f"by-{origin}", origin=origin)).plain
        x, y, z = F.own_places["food"](F._at_rest)[0]
        S = F.state({"head": {"at": (x, y - .5, F.card.ground), "with": "mouth"}})
        assert _lowest(F, S) - F.card.ground > -.03, origin


def test_a_tail_that_swings_as_it_lies_stays_over_the_ground(scene):  # noqa: F811
    F = P.Figure(asked(scene, "four-legged")).plain
    down = dict(F._controls.pose({"lies": 1})._says)
    n = len(F.card.hangs["tail"]["bones"])
    for much in (0.0, .6):
        S = F.rig(F.said(down | {("hangs", ("tail", i, 2)): -much for i in range(n)} | {("hangs", ("tail", i, k)): 0.0 for i in range(n) for k in (0, 1)}, 1), 1)
        assert _lowest(F, S) > -.03
        assert F.own_places["tail's end"](S)[0][2] > -.02


def test_hooves_are_said_by_a_yes_or_a_no_and_asked_for_anew_when_that_changes(scene):  # noqa: F811
    with pytest.raises(RequestRefused, match="True or False"):
        asked(scene, "four-legged", "odd", hooves="False")
    said = [P.Scene().creature("it", "a cat", body="four-legged", height=.3, **more).request["asked"] for more in ({}, {"hooves": False}, {"hooves": True})]
    assert said[0] == said[1] != said[2]


def test_a_card_that_puts_a_limb_elsewhere_on_which_nothing_stands_is_refused(scene):  # noqa: F811
    from palladion.figures.card import Card

    F = P.Figure(asked(scene, "four-legged")).plain
    limbs = {**F.card.data["limbs"], "left front paw": {**F.card.data["limbs"]["left front paw"], "stands": False}}
    with pytest.raises(ValueError, match="stands on"):
        Card({**F.card.data, "limbs": limbs, "own": {"waves": ["left front paw move.z .1 .2"]}}, F.rig.bones)


def test_a_stride_of_its_own_keeps_a_back_level_whose_feet_stand_apart(scene):  # noqa: F811
    F = P.Figure(asked(scene, "four-legged")).plain
    way = lambda: W.Way(F, W.Path([(0, 0), (0, -5.0)]), 5.0, [W._own_stride(F, PACES["usual"])])  # noqa: E731
    usual = way()
    F.card.data["stride"] = .6
    short = way()
    assert short.steps > usual.steps and np.ptp(short.rows["hips", "z"]) < .5 * np.ptp(usual.rows["hips", "z"])


def test_a_sprawler_that_lies_and_eats_has_its_mouth_on_the_ground_and_not_in_it(home, scene, monkeypatch):  # noqa: F811
    was = standin_figures.standing

    def spread(form):
        b = was(form)
        out = lambda p: (p[0] + math.copysign(1.4 * max(.22 - p[2], 0), p[0]), p[1], p[2])  # noqa: E731
        s = b.skins["body"]
        s.points[:] = [out(p) if sum(v for n, v in w.items() if " leg " in n or " toes " in n) > .5 else p for p, w in zip(s.points, s.weights)]
        b.bones.update({n: (up, out(p)) for n, (up, p) in b.bones.items() if " leg " in n or " toes " in n})
        return b

    monkeypatch.setattr(standin_figures, "standing", spread)
    asked(scene, "four-legged", size=(.13, .56, .4))
    it = asked(settled(home, scene, "four-legged"), "four-legged", size=(.13, .56, .4))
    F = P.Figure(it).plain
    assert "lies down" in F.card.data["never"]["sits"] and {"lies", "eats"} <= set(F.card.courses)
    for pose in ({"eats": 1}, {"lies": 1}, {"lies": 1, "eats": 1}, {"lies": .5, "eats": 1}):
        assert _lowest(F, F.state(pose)) > -.02, pose


def test_one_on_hooves_answers_who_has_it_sit(scene):  # noqa: F811
    stag = P.Figure(asked(scene, "four-legged", hooves=True))
    with pytest.raises(KeyError, match="lies down"):
        stag.act({0: {"sits": 1}})


def test_who_names_a_hoofed_one_is_asked_for_its_hooves(scene):  # noqa: F811
    with pytest.warns(UserWarning, match="hooves=True"):
        scene.creature("stag", "a red deer stag with moss on its antlers", body="four-legged", height=1.4)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        scene.creature("fox", "a red fox", body="four-legged", height=.4)
        scene.creature("mare", "a horse", body="four-legged", height=1.6, hooves=True)


def test_a_large_one_takes_longer_to_lie_down(scene):  # noqa: F811
    small, large = (P.Figure(asked(scene, "four-legged", n, size=(.2 * h, 1.4 * h, h))) for n, h in (("a", .3), ("b", 1.2)))
    halfway = [next(t for t in np.arange(0, 6, .05) if f.act({0: {}, 5: {"lies": 1}}, alive=0).values([t])["face", ("number", "lies")][0] > .5) for f in (small, large)]
    assert 5 - halfway[1] > 1.5 * (5 - halfway[0])


def test_a_leg_folded_as_tight_as_it_goes_keeps_to_its_place():
    """A foot nearer to its shoulder than its two bones let it is as near as they do, and not flung out."""
    limb = Limb("paw", ("a", "b", "c"))
    at = lambda *p: {"rest": [[1, 0, 0, p[0]], [0, 1, 0, p[1]], [0, 0, 1, p[2]], [0, 0, 0, 1]]}  # noqa: E731
    chain = Chain(limb, {"a": at(0, 0, .18), "b": at(0, .02, .1), "c": at(0, 0, 0)})
    eye, a = np.eye(3)[None], np.array([[0, 0, .18]])
    folds = [np.array([2.48]), np.array([-.49])]
    for far in (.05, .022, .012):
        turns = chain.bent(a, a - [[0, 0, far]], eye, np.zeros((1, 3)), folds, np.ones(1))
        end = a[0] + sum(R[0] @ v for R, v in zip(turns, ([0, .02, -.08], [0, -.02, -.1])))
        assert np.linalg.norm(end - a[0]) == pytest.approx(max(far, chain.near), abs=2e-3)


def test_its_words_that_go_by_steps_are_the_same_in_the_package(scene, pld_ir, tmp_path):  # noqa: F811
    act = {.2: {"lies": 1}, .5: {"lies": 0, "eats": 1}, .8: {"eats": 0, "head": {"at": "food", "with": "mouth"}}}
    beast = P.Figure(asked(scene, "four-legged", hooves=True), alive=0, loose=False)
    scene.add(beast)
    parts = ["head", "left front paw", "right hind paw"]
    for n in parts:
        beast[n]
    scene.play(play := P.Act(beast, act))
    rows = values(scene, tmp_path, pld_ir)
    S = beast.act(act, alive=0, within=WITHIN).state(np.arange(len(rows)) / round(play.seconds * float(scene.core.frame_rate)) * play.seconds)
    for name in parts:
        bone, M = beast._goes_with(name)
        assert np.allclose(spots(rows, beast, name), (S.matrix(bone) @ M)[:, :3, 3], atol=2e-5), name


def test_a_persons_stand_in_has_a_whole_face_and_hands(scene):  # noqa: F811
    F = P.Figure(asked(scene, "person")).plain
    c = F._controls
    assert all(not c.lacks(part, shape) for part in ("eyes", "brows", "mouth") for shape in c.shapes[part])
    assert set(F.card.fingers) == {"index", "middle", "ring", "pinky", "thumb"} and set(F.card.balls) == {"left", "right"}
    assert F.size[1][2] == pytest.approx(1.68, abs=.01)


def test_a_shape_is_the_middle_of_another_where_its_file_says_so(scene, tmp_path):  # noqa: F811
    from palladion.figures import vrm
    from palladion_materializer.recipes.glb import Glb

    data = standin_figures.figure(asked(scene, "person").form)
    for told in (False, True):
        (tmp_path / "it.glb").write_bytes(data)
        g = Glb.read(tmp_path / "it.glb")
        extras = next(m["extras"] for m in g.doc["meshes"] if "targetNames" in m.get("extras", {}))
        first, second = extras["targetNames"][:2]
        extras["targetNames"][1] = f"{first}.mid"
        if told:
            extras["halfway"] = {f"{first}.mid": first}
        (tmp_path / "it.glb").write_bytes(g.bytes())
        vrm.Source(tmp_path / "it.glb").write(at := tmp_path / f"it-{told}")
        rig = json.loads((at / f"{at.name}.rig.json").read_text())
        assert (f"{first}.mid" in next(b["props"] for b in rig["bones"] if b.get("holds_keys"))) is not told


def test_what_the_one_that_was_made_lacks_is_said_where_it_is_asked_for_and_is_none_of_its_words(home, scene):  # noqa: F811
    asked(scene, "person")
    it = asked(settled(home, scene, "person"), "person")
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        nurse = P.Figure(it)  # it is there now, which is no news at each build
        nurse.act({0: {"gaze": (.5, -2, 1.5)}, 1: {"right hand": {"at": "chin", "fist": 1}}})
    assert not {"face", "eyes", "mouth"} & {line.partition(":")[0] for line in nurse.words().splitlines()}
    with pytest.warns(UserWarning, match="no face that acts, and nothing shows of 'mouth'") as told:
        nurse.act({0: {"mouth": {"smile": 1}}})
    assert [w.filename for w in told] == [__file__]


def test_a_creature_has_no_face_that_acts_from_its_stand_in_on(scene):  # noqa: F811
    troll = P.Figure(asked(scene, "upright", height=1.9))
    assert not {"face", "eyes", "mouth", "eyes that turn"} & {line.partition(":")[0] for line in troll.plain.words().splitlines()} and not troll.plain.card.balls
    with pytest.warns(UserWarning, match="no face that acts, and nothing shows of 'mouth'") as told:
        troll.act({0: {"mouth": "rest"}, 1: {"mouth": {"smile": 1}, "gaze": (0, -2, 1)}})
    assert [w.filename for w in told] == [__file__]


def test_a_creature_without_ears_plays_on_and_says_so_where_a_script_moves_them(home, scene):  # noqa: F811
    asked(scene, "four-legged")
    it = asked(settled(home, scene, "four-legged", lacks=("left ear", "right ear")), "four-legged")
    fox = P.Figure(it)
    said = [{w for line in f.words().splitlines() for w in line.partition(": ")[2].split(", ")} for f in (fox, P.Figure(scene._declared[-1]))]
    assert "wag" in said[0] and "ears back" in said[1] and not any("ears" in w.split() for w in said[0])
    with pytest.warns(UserWarning, match="hasn't what 'ears back' moves") as told:
        fox.plain.state({"ears back": 1})
    assert [w.filename for w in told] == [__file__]
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        fox.plain.state({"tears": 1})  # it can cry, though nothing of its face moves


def test_what_is_told_of_ears_and_a_tail_that_it_hasnt_is_passed_over(home, scene):  # noqa: F811
    asked(scene, "four-legged")
    it = asked(settled(home, scene, "four-legged", lacks=("left ear", "right ear")), "four-legged")
    with pytest.warns(UserWarning, match="loose=.*left ear"):
        fox = P.Figure(it, loose={"left ear": None, "tail": P.Spring(2, .3)})
    assert set(fox.loose) == {"tail"} and fox.loose["tail"].frequency == 2
    with pytest.raises(KeyError, match="'tial' is nothing that hangs"):
        P.Figure(it, loose={"tial": None})


def test_a_bone_that_moves_nothing_is_still_one_that_its_card_may_name(home, scene):  # noqa: F811
    asked(scene, "four-legged")
    it = asked(settled(home, scene, "four-legged", still=("tail 3", "left ear 1")), "four-legged")
    S = P.Figure(it).plain.state({"wag": 1, "ears back": 1})
    assert np.isfinite(S.matrix("tail 3")).all()


def test_a_hand_without_all_of_its_fingers_is_said_and_holds_on(home, scene):  # noqa: F811
    asked(scene, "person")
    it = asked(settled(home, scene, "person", lacks=("leftRing", "rightRing", "leftLittleDistal")), "person")
    F = P.Figure(it).plain
    assert "a finger alone: thumb, index, middle, pinky, spread" in F.words()
    assert set(F.card.fingers) == {"index", "middle", "pinky", "thumb"} and len(F.card.fingers["pinky"]) == 2
    pose = {"right hand": {"at": "chin", "with": "pinch", "fist": 1}, "left hand": {"ring": 1, "pinky": 1}}
    with pytest.warns(UserWarning, match="'left hand': 'ring'"):
        assert np.isfinite(F.state(pose).matrix("rightIndexDistal")).all()
    (home / "ward.lock").rename(home / "first.lock")
    it = asked(settled(home, scene, "person", lacks=("leftLittle",)), "person")
    F = P.Figure(it).plain
    assert not F.card.fingers and "a hand is held" not in F.words()
    with pytest.warns(UserWarning, match="'right hand': 'fist'"):
        assert np.isfinite(F.state(pose).matrix("rightHand")).all()


@pytest.mark.parametrize("origin", ["top", "badge"])
def test_an_origin_above_the_ground_moves_no_act(scene, origin):  # noqa: F811
    """All of it is lower by as much, a foot on a step and a walk with it."""
    at = {"places": {"badge": (0, 0, .4)}}
    up = {"top": .95, "badge": .4}[origin]
    a, b = (P.Figure(asked(scene, "bird", name, **at, **more)) for name, more in (("a", {}), ("b", {"origin": origin})))
    act = lambda down: {0: {}, 1: {"left foot": {"at": (.07, -.1, .2 - down)}, "sits": .5}}  # noqa: E731
    one, other = (f.act(act(d), alive=0).points(next(iter(f.plain.file.skins.meshes)), [0, 1], "skin") for f, d in ((a, 0), (b, up)))
    assert np.allclose(one[..., 2], other[..., 2] + up, atol=1e-4)
    assert b.plain.card.places["badge"][3] == pytest.approx(0 if origin == "badge" else .4)  # what is said about a place of it is said about the ground
    for f, d in ((a, 0), (b, up)):
        f.shift((0, 0, d))
        scene.add(f)
        scene.play(P.Walk(f, by=.8))
    assert np.allclose(a.get_center(), b.get_center(), atol=1e-3)


def test_a_size_that_is_stated_anew_scales_what_stands_and_its_card(home, scene):  # noqa: F811
    asked(scene, "four-legged")
    again = settled(home, scene, "four-legged")
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        F = P.Figure(asked(again, "four-legged", size=(.66, 2.8, 2.0))).plain
    assert F.size[1][2] == pytest.approx(2, abs=.03)
    assert F.card.places["nose"][1:] == pytest.approx([2 * v for v in standin_figures.card(scene._declared[-1].form)["places"]["nose"][1:]], abs=.01)
    S = F.state({"sits": 1})
    assert S.matrix("hips")[0, 2, 3] < .65 * F.state({}).matrix("hips")[0, 2, 3]


def test_a_place_that_the_author_named_is_the_figures_own(scene):  # noqa: F811
    nurse = P.Figure(scene.person("nurse", "a nurse", height=1.68, places={"badge": (.08, -.12, 1.3)}))
    bone, *at = nurse.plain.card.places["badge"]
    assert at == [.08, -.12, 1.3] and bone in ("chest", "upperChest", "spine", "leftShoulder")
    nurse["badge"].add(P.Sphere(radius=.02))


@pytest.mark.parametrize("body, lands", [("person", None), ("four-legged", None), ("bird with wings", True), ("bird with wings", False)])
def test_whoever_is_to_be_approved_has_a_page(scene, tmp_path, body, lands):  # noqa: F811
    from palladion.assets import sheet

    form = asked(scene, body, lands=lands).form
    b, kind = standin_figures.standing(form), form["card"]
    at = tmp_path / "candidate"
    at.mkdir()
    (at / "figure.glb").write_bytes(standin_figures.glb(b, form))
    if body != "person":
        (at / "card.toml").write_text(bodies.toml(bodies.card(kind, b.bones, b.spots, standin_figures.SHUT[kind] if "wings" in form else None, standin_figures.some(b) if kind == "four-legged" else (), form.get("hooves", False))))
    page = sheet.scene_of(at if body != "person" else at / "figure.glb", kind)
    acts = [a for play in page._plays for a in (play, *getattr(play, "items", ()))]
    assert {P.Act, W.Walk} <= {type(a) for a in acts}


def test_a_thing_is_no_figure(scene):  # noqa: F811
    with pytest.raises(TypeError, match="a person or a creature"):
        P.Figure(scene.thing("cup", "a cup", height=.1))
