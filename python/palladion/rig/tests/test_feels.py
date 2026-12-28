"""A drawn figure that comes to feel something (`rig.feels`, `rig.felt`)."""
import numpy as np
import pytest

import palladion as P
from palladion.rig import feels
from palladion.rig.pose import FELT

D = P.DEGREES


def face(**more) -> P.Face:
    head = P.Ellipse(width=2.0, height=2.4, fill_color="#d8a070", fill_opacity=1, stroke_width=0)
    lid = lambda x, w=.22: [(x - w, .16), (x - .8 * w, .24), (x, .3), (x + .8 * w, .26), (x + w, .17), (x - .7 * w, .08), (x, .05), (x + .7 * w, .08)]  # noqa: E731
    brow = lambda x, w=.26: [(x - w, .46), (x - .5 * w, .54), (x, .57), (x + .5 * w, .55), (x + w, .5)]  # noqa: E731
    flip = lambda p, k: [*p[:k][::-1], *p[k:][::-1]]  # noqa: E731
    return P.Face(head, eyes={"right": lid(-.4), "left": flip(lid(.4), 5)}, brows={"right": brow(-.4), "left": brow(.4)[::-1]}, mouth=[(-.3, -.5), (0, -.55), (.3, -.5)], **more)


def girl(profile=None, **more) -> P.Rig:
    x = .12 if profile else .5
    joints = {"hips": (0, 2), "chest": (0, 3.4), "neck": (0, 4), "shoulder": (x, 3.8), "elbow": (x + .1, 3.0), "hand": (x + .1, 2.2), "hip": (.25, 2), "knee": (.27, 1.05), "foot": (.27, .1)}
    r = P.Rig(joints=joints, chains={"back": "hips chest neck", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"), profile=profile, **more)
    r.add(face().shift((0, 5, 0)), on="neck", name="face")
    return r


def through(of, poses, **how):
    """What an act has of each control, `{control: way}`."""
    P.Scene().add(of)
    return P.Act(of, poses, **how)._ways


def weights(ways, part, t):
    return {c[1][1]: float(w(t)) for c, w in ways.items() if c[0] == part and isinstance(c[1], tuple) and c[1][0] == "drawing"}


def test_the_mouth_comes_last_and_what_it_had_goes_first():
    f = face()
    f.set("happy")
    ways = through(f, {(0, 1.5): {"feels": "sad"}})
    smile, frown = (lambda t, n=n: weights(ways, "mouth", t).get(n, 0.0) for n in ("smile", "frown"))
    had = max(sum(weights(ways, "mouth", 0.0).values()), .1)
    assert sum(weights(ways, "mouth", .75).values()) < .4 * had  # nothing is on it for a moment
    brow = weights(ways, "left brow", .9)
    assert max(brow.values()) > .5 * max(weights(ways, "left brow", 1.5).values())  # the brows are there before the mouth
    assert frown(1.5) > .5 and frown(.9) < .5 * frown(1.5) and smile(1.5) < .1


def test_what_is_set_is_as_it_is_once_it_is_all_there():
    f = face()
    f.set_pose({"feels": "sad"})
    g = face()
    g.set("sad")
    said = lambda of: {c: v for c, v in of.get_pose().items() if isinstance(c[1], tuple) and c[1][0] == "drawing"}  # noqa: E731
    assert said(f) == pytest.approx(said(g))
    assert f.get_pose()[FELT, ("head", "nod")] == pytest.approx(feels.HOW["sad"].head)
    f.set("calm")
    assert not [c for c in f.get_pose() if c[0] == FELT]


def test_a_feeling_that_is_said_again_is_one_feeling():
    f = face()
    both = f.pose({"feels": "sad"}) | {"feels": "happy", "hides": .4}
    assert {c for c in both if c[0] == "feels"} == {("feels", ("it", "happy")), ("feels", ("hides",))}


def test_words_that_are_none():
    f = face()
    with pytest.raises(ValueError, match="hides"):
        f.pose({"hides": .5})
    with pytest.raises(KeyError, match="a face has no 'sadd'"):
        f.pose({"feels": "sadd"})


def test_the_head_and_the_chest_go_down_and_the_shoulders_come_up():
    r = girl(profile="right")
    before = r["neck"].get_center()
    r.set_pose({"feels": "crying"})
    after = r["neck"].get_center()
    assert after[0] > before[0] + .05  # from the side the chest sinks to the front
    front = girl()
    was, shoulder = front["neck"].get_center(), front["left shoulder"].get_center()
    front.set_pose({"feels": "afraid"})
    assert front["neck"].get_center()[1] < was[1]  # and from the front it is lower
    assert front["left shoulder"].get_center()[1] - front["neck"].get_center()[1] > shoulder[1] - was[1]


def test_a_feature_that_is_said_beside_it_is_as_said():
    f = face()
    ways = through(f, {(0, 1.2): {"feels": "worried", "mouth": "smile"}})
    assert weights(ways, "mouth", 1.2)["smile"] == pytest.approx(1.0, abs=.02)
    late = through(face(), {(0, 1.2): {"feels": "worried"}, 3.0: {"mouth": "oh"}})
    assert weights(late, "mouth", 3.0)["oh"] == pytest.approx(1.0, abs=.02)


def test_another_whole_face_ends_it():
    r = girl()
    ways = through(r, {(0, 1.0): {"feels": "sad"}, 3.0: {"face": "happy"}})
    nod = ways[FELT, ("head", "nod")]
    assert float(nod(1.2)) < -.05 and abs(float(nod(3.4))) < 1e-6
    assert float(ways["breath", "much"](6.0)) == 0.0  # who isn't alive breathes no more


def test_what_breathes_by_itself_does_so_again():
    r = girl(alive=1.0)
    ways = through(r, {(0, 1.0): {"feels": "sad"}, 3.0: {"face": "happy"}})
    assert float(ways["breath", "much"](1.5)) < .9 and float(ways["breath", "much"](6.0)) == pytest.approx(1.0)


def test_one_corner_of_the_mouth_goes_by_itself():
    f = face()
    shapes = f.features.pieces[[p.name for p in f.features.pieces].index("upper lip")].draws
    at = {n: shapes.columns[shapes.names.index(n)] for n in ("smile", "right corner", "left corner")}
    x = shapes.columns[0][:, 0]
    assert np.allclose(at["right corner"][x < x.min() + .02], at["smile"][x < x.min() + .02], atol=.02) and np.allclose(at["right corner"][x > .15], 0)
    assert np.allclose(at["left corner"][x > x.max() - .02], at["smile"][x > x.max() - .02], atol=.02) and np.allclose(at["left corner"][x < -.15], 0)
    assert "right corner" not in f.features.drawings["mouth"]


def test_nobody_who_feels_nothing_pays_for_it():
    r = girl(alive=1.0)
    P.Scene().add(r)
    r.set_pose({"face": "happy", "left elbow": 20 * D})
    P.Act(r, {.5: {"face": "sad"}, 1.0: r.rest})
    assert not [c for c in r._all_said() if c[0] == FELT] and r["face"]._clock is None


def test_a_tremble_goes_by_the_time_and_not_by_the_script():
    f = face()
    f.set_pose({"feels": "crying"})
    a = np.array(f["mouth"].get_center())
    assert np.isfinite(a).all() and f._clock is not None
