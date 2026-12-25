"""Faces: features that lie where the character has them, go anywhere between their shapes without a fold, and turn with the head."""

from __future__ import annotations

import itertools
import math

import numpy as np
import pytest

from palladion.core import Scene
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.bend import once
from palladion.rig.face import BROWS, EXPRESSIONS, EYES, MOUTHS, Features
from palladion.rig.form import Alike, Form, Turn
from palladion.rig.pose import Controls, act, mix
from palladion.rig.skeleton import Placed
from palladion.rig.skin import Added, Between, Later, OnJoint, Pull
from palladion.rig.tests.test_drawings import evaluated, number

FORM = Form((.1, .2), (1.0, 1.3, .85), view=(.4, .05), neck=(.05, -.9), raised=[((.5, .1), .15, .1)])
EYE = np.array([(-.52, .10), (-.49, .24), (-.36, .33), (-.23, .27), (-.19, .14), (-.46, .02), (-.35, -.02), (-.24, .03)])
BROW = np.array([(-.60, .42), (-.47, .52), (-.32, .55), (-.22, .53), (-.16, .49)])
MIRROR = (-1, 1)


def face(form: Form = FORM) -> Features:
    return Features(form, eyes={"right": form.seen(EYE), "left": form.seen(EYE * MIRROR)}, brows={"right": form.seen(BROW), "left": form.seen(BROW * MIRROR)},
                mouth=form.seen([(-.22, -.44), (0, -.47), (.22, -.44)]))


def controls(f: Features) -> Controls:
    return Controls(None, f.drawings, pairs=f.pairs, whole={"face": EXPRESSIONS})


def test_a_form_lays_a_drawing_on_and_turns_it() -> None:
    rng = np.random.default_rng(3)
    front = rng.uniform((-.6, -.8), (.45, .8), (40, 2))
    assert np.allclose(FORM.front(FORM.seen(front)), front, atol=1e-9)
    p = rng.uniform((-.7, -1.2), (.9, 1.6), (60, 2))
    assert np.allclose(FORM.moved(Turn()), 0, atol=1e-14)  # as it was drawn
    for k in (0, 1):
        d = np.eye(2)[k] * 1e-6
        assert np.allclose(FORM.slopes(p)[:, k], (FORM.weights(p + d) - FORM.weights(p - d)) / 2e-6, atol=1e-5)
    # What is nearest goes farthest round; it turns about its neck; tilted and moved it is the same drawing.
    way = lambda q, turn: q + FORM.weights(q) @ FORM.moved(turn)  # noqa: E731
    right = way(np.array([FORM.centre, FORM.centre + (.95, 0)]), Turn(.2)) - [FORM.centre, FORM.centre + (.95, 0)]
    assert right[0, 0] > .1 > abs(right[1, 0])
    # It nods about its own ears: turned aside, its upright line leans as it does.
    leans = 10 * (math.sin(.6) * math.sin(.15) - math.sin(.4) * math.sin(.05))
    assert np.allclose(way(FORM.neck[None] + (0, -10), Turn(.2, .1))[0], FORM.neck + (leans, -10 * math.cos(.15) / math.cos(.05)), atol=.1)
    tilted = way(p, Turn(0, 0, .3, .5, -.2))
    c, s = math.cos(.3), math.sin(.3)
    assert np.allclose(tilted, (p - FORM.neck) @ np.array([[c, s], [-s, c]]) + FORM.neck + (.5, -.2))
    with pytest.raises(ValueError, match="past the rim"):
        FORM.front([(1.3, .2)])


def test_a_feature_lies_on_the_characters_own_marks_and_the_two_sides_mirror() -> None:
    f = face()
    pieces = {p.name: q for p, q in f.drawn(f.values(controls(f).rest, m=np))}
    lids = pieces["right eye white"]
    assert np.allclose(lids[0:13:3], FORM.seen(EYE[:5]), atol=1e-9) and np.allclose(lids[13::3], FORM.seen(EYE[[4, 7, 6, 5, 0]]), atol=1e-9)
    straight = Form((0, 0), (1.0, 1.3, .85))
    f = face(straight)
    for name in EXPRESSIONS:
        if {"right brow", "right eye"} & set(EXPRESSIONS[name]):  # one side of it does something else
            continue
        pieces = {p.name: q for p, q in f.drawn(f.values(controls(f).pose({"face": name}), m=np))}
        for n in ("brow", "eye white", "eye iris"):
            assert np.allclose(pieces[f"right {n}"].min(0) * (1, 1), (-pieces[f"left {n}"][:, 0].max(), pieces[f"left {n}"][:, 1].min()), atol=1e-6), (name, n)


def opening(points: np.ndarray) -> np.ndarray:
    """How far the upper edge of an outline made by `between` is over the lower one, all along, as seen from the front."""
    n = len(points) // 2
    return points[:n, 1] - points[n:][::-1][:, 1]


def test_no_mixture_folds_and_a_blink_closes_over_everything() -> None:
    f = face(Form((0, 0), (1.0, 1.3, .85)))
    of = controls(f)
    for a, b in itertools.combinations(EXPRESSIONS, 2):
        for share in (.25, .5, .75, 1.1):
            v = f.values(mix(of.pose({"face": a}), of.pose({"face": b}), share), m=np)
            for p, q in f.drawn(v):
                if p.name.endswith("white") or p.name == "mouth inside":
                    assert opening(q).min() > -.012, (a, b, share, p.name)
    for name in EXPRESSIONS:
        for p, q in f.drawn(f.values(of.pose({"face": name}), blink=1.0, look=(.8, -.7), m=np)):
            assert not p.name.endswith("white") or np.abs(opening(q)).max() < 1e-9, name
    for says in ({"face": "crying"}, {"face": "laughing"}, {"face": {"crying": 1, "sleepy": .5}}, {"face": "sad"}, {"eyes": {"shut": 1.2, "wide": .6}}):
        for up in (-1.0, 1.0):
            for p, q in f.drawn(f.values(of.pose(says), look=(0, up), m=np)):
                assert not p.name.endswith("white") or (opening(q).min() > -.012 and (says == {"face": "sad"} or opening(q).max() < 1e-9)), (says, up)
    for shapes in (EYES, MOUTHS):  # what is closed is closed for any character
        for n, s in shapes.items():
            assert n not in ("shut", "glad") or s["upper"][1:4] == s["lower"]
    assert f.jaw(of.pose({"face": "laughing"})) > f.jaw(of.pose({"face": "surprised"})) > 0 == f.jaw(of.pose({"face": "sad"}))
    assert len(BROWS) >= 8


def test_features_the_wrong_way_round_are_named() -> None:
    good = dict(eyes={"right": FORM.seen(EYE), "left": FORM.seen(EYE * MIRROR)}, brows={"right": FORM.seen(BROW), "left": FORM.seen(BROW * MIRROR)},
                mouth=FORM.seen([(-.22, -.44), (0, -.47), (.22, -.44)]))
    for given, words in (({"mouth": good["mouth"][::-1]}, "mouth: three places or more, from the corner on the left"), ({"mouth": good["mouth"][:1]}, "mouth: three"),
                         ({"eyes": {"right": good["eyes"]["left"], "left": good["eyes"]["right"]}}, "eyes: the right one goes from its inner"),
                         ({"eyes": {"right": good["eyes"]["right"][:7], "left": good["eyes"]["left"]}}, "eyes: the right one has 7 places and not 8"),
                         ({"brows": {"right": good["brows"]["right"]}}, "brows: one for the \"left\" side"), ({"shapes": {"mouths": {}}}, "not 'mouths'")):
        with pytest.raises(ValueError, match=words):
            Features(FORM, **{**good, **given})


def test_an_expression_is_a_pose() -> None:
    of = controls(face())
    happy, both = of.pose({"face": "happy"}), of.pose({"face": {"happy": .5, "surprised": .5}})
    assert happy["mouth", ("drawing", "grin")] == 1 and happy["mouth", ("drawing", "rest")] == 0
    assert both["mouth", ("drawing", "grin")] == both["mouth", ("drawing", "oh")] == .5 and both["left eye", ("drawing", "wide")] == .5
    over = of.pose({"face": "happy", "mouth": "press", "left eye": "glad"})
    assert over["mouth", ("drawing", "press")] == 1 and over["left eye", ("drawing", "glad")] == 1 and over["right eye", ("drawing", "smile")] == .7
    assert of.pose({"face": "winking"}).mirrored()["right eye", ("drawing", "glad")] == 1
    assert {c[0] for c in happy.only("eyes")} == {"right eye", "left eye"} and happy.only("face") == happy
    ways = act({1.0: happy}, of.rest, overlap={"eyes": .3, "mouth": .1})
    assert [ways[p, ("drawing", d)].times[-1] for p, d in (("left eye", "smile"), ("mouth", "grin"), ("left brow", "glad"))] == [1.3, 1.1, 1.0]
    with pytest.raises(KeyError, match="brwos"):
        act({1.0: happy}, of.rest, overlap={"brwos": .3})
    for says, words in (({"face": "hapy"}, "knows no 'hapy'"), ({"eyes": "closed"}, "no drawing 'closed'"), ({"brwos": "up"}, "brwos")):
        with pytest.raises(KeyError, match=words):
            of.pose(says)


def test_ways_of_bending_in_pairs() -> None:
    p, e = np.random.default_rng(5).uniform(-1, 1, (50, 2)), 1e-6
    neck = Between(FORM, OnJoint((0, -1.2)), (0, -.8), (0, -1.1))
    late = Later(FORM, [((0, 0), 0), ((0, 1), 1), ((1, 0), .8), ((-1, .5), 1)])
    for way in (Added(neck, Pull((.3, -.6), .4)), late):
        for k in (0, 1):
            d = np.eye(2)[k] * e
            numeric = (way.weights(p + d) - way.weights(p - d)) / (2 * e)
            assert np.median(np.abs(way.slopes(p)[:, k] - numeric)) < 1e-6
    turn = Turn(.2, .1, .1, .05, 0)
    assert np.allclose(late.weights(p) @ late.moved(turn, turn), FORM.weights(p) @ FORM.moved(turn))  # a still head's hair is where it was drawn
    tip = np.array([(0.0, 1.0)])
    assert np.allclose(late.weights(tip) @ late.moved(Turn(), turn), FORM.weights(tip) @ FORM.moved(turn))
    pulled = Added(FORM, Pull((.3, -.6), .4)).moved(Turn(), (0, -.1))
    assert np.allclose(Added(FORM, Pull((.3, -.6), .4)).weights([(.3, -.6)]) @ pulled, (0, -.1))
    with pytest.raises(ValueError, match="have the same curves"):
        Alike([0, 1], {"a": [(0, 0), (1, 1)], "b": [(0, 0)]})


def test_the_engine_draws_the_face_that_python_computes(pld_ir, tmp_path) -> None:  # noqa: F811
    from palladion.core import Tracker

    f, s = face(), Scene(fps=12)
    of, s.timeline = controls(f), s.beat(1)
    go = Tracker(key="go")
    go.tween("value", to=(1, 0), during=s.timeline)
    s.add(go)
    u, a, b = go.read("value", 0), of.pose({"face": "calm"}), of.pose({"face": "laughing"})
    pose = {c: a[c] + (b[c] - a[c]) * u if a[c] != b[c] else a[c] for c in a}
    v = f.values(pose, look=(u, 0.0), blink=u * .5, turn=Turn(.3 * u, .1, .2 * u))
    kept = {p: once(x, s.add, p) for p, x in v.items()}
    s.add(f.nodes(kept))
    for k, frame in enumerate(evaluated(s, tmp_path, pld_ir, "0:12")):
        t = number(frame["go"], "value")
        want = f.values(mix(a, b, t), look=(t, 0.0), blink=t * .5, turn=Turn(.3 * t, .1, .2 * t), m=np)
        for part, pairs in want.items():
            for i, pair in enumerate(pairs):
                if f"{part} {i}" in frame:
                    assert np.allclose([number(frame[f"{part} {i}"], "value", j) for j in (0, 1)], pair, atol=1e-6), (k, part, i)
    assert Placed(0, 0, 0).turn == 0
