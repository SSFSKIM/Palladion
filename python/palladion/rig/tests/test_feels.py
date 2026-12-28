"""A drawn figure that comes to feel something (`rig.feels`, `rig.felt`)."""
import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig import feels
from palladion.rig.pose import FELT

from .test_figure import values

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


def test_what_it_feels_already_strikes_it_no_more():
    """It lets show what it hid: no lids start open, and the mouth lets go sooner than for something new."""
    ways = through(face(), {1.0: {"feels": "sad", "hides": .8}, 5.0: {"feels": "sad", "hides": 0}})
    wide = lambda a, b: max(weights(ways, "left eye", t).get("wide", 0.0) for t in np.linspace(a, b, 60))  # noqa: E731
    assert wide(1.0, 1.6) > .1 > .02 > wide(4.5, 8.0)
    frown = lambda t: weights(ways, "mouth", t).get("frown", 0.0)  # noqa: E731
    assert frown(6.3) > 2 * frown(4.9)


def felt(of, control, frm, to=None):
    """How far something that a feeling has come and go goes between two seconds of an act."""
    w = of._ways.get((FELT, control))
    return 0.0 if w is None else float(np.abs(w(np.linspace(frm, frm + 6 if to is None else to, 200))).max())


@pytest.mark.parametrize("ends", ({"face": "calm"}, {"face": "happy"}))
def test_a_face_that_is_on_no_figure_feels_something_no_longer(ends):
    """It has no breath of its own that would have to be told so."""
    f, s = face(), P.Scene()
    s.add(f)
    s.play(P.Act(f, {.5: {"feels": "sad"}}))
    s.play(P.Act(f, {.5: ends}))
    assert not any(v for c, v in f.get_pose().items() if c[0] == FELT)
    P.Act(f, {1: {"feels": "sad"}, 1.5: ends})


def test_what_comes_and_goes_with_a_feeling_ends_with_it():
    """No blink of a loss, no look down and no swallow on the face, or on the mouth, that is said after it."""
    f, s = face(), P.Scene()
    s.add(f)
    whole = P.Act(f, {1: {"feels": "sad"}})
    assert felt(whole, ("face", "blink"), 1.6) == pytest.approx(1, abs=.02) and felt(whole, ("face", "mouthPressLeft"), 2.5) > .3
    other = P.Act(f, {1: {"feels": "sad"}, 1.5: {"face": "happy"}})
    assert all(felt(other, ("face", k), 1.6) < 1e-6 for k in ("blink", "look y", "mouthPressLeft", "mouthShrugLower"))
    word = P.Act(f, {1: {"feels": "sad"}, 2: {"mouth": "oh"}})
    assert felt(word, ("face", "mouthPressLeft"), 1.9) < 1e-6 and felt(word, ("face", "blink"), 1.6) == pytest.approx(1, abs=.02)


@pytest.mark.parametrize("then, blinks", (({"feels": "happy"}, False), ({"face": "happy"}, False), ({"mouth": "oh"}, True)))
def test_what_an_act_leaves_on_its_way_ends_as_the_next_one_says_something_else(then, blinks, pld_ir, tmp_path):  # noqa: F811
    """Two plays show what one act of both does: the blink and the swallow of the first one don't come under the second."""
    g, s = girl(), P.Scene(fps=24)
    s.add(g)
    s.play(P.Act(g, {.5: {"feels": "sad"}}))
    s.play(P.Act(g, {.3: then}))
    s.wait(3)
    names = "blink", "mouthPressLeft"
    for k in names:
        g["face"]._said[FELT, ("face", k)].node.key = k
    frames = values(s, tmp_path, pld_ir)
    at = {k: np.array([float.fromhex(v) if isinstance(v := f[k]["properties"]["value"][0], str) else v for f in frames]) for k in names}
    assert at["mouthPressLeft"].max() < 1e-6 and (at["blink"][22:].max() > .9) == blinks


def test_nobody_sobs_who_begins_an_act_content():
    g, s = girl(), P.Scene()
    s.add(g)
    s.play(P.Act(g, {.5: {"feels": "crying"}}))
    s.wait(8)
    s.play(P.Act(g, {0: {"feels": "content"}, 2: {"left elbow": .2}}))
    assert not g.get_pose().get((FELT, ("sobs",)))


def test_a_pose_that_was_kept_has_what_was_felt_in_it():
    g, s = girl(alive=1), P.Scene()
    s.add(g)
    g.set_pose({"feels": "sad"})
    kept = g.get_pose()
    g.set_pose({"feels": "proud"})
    s.play(P.Act(g, {.5: kept}))
    mine = lambda p: {c: v for c, v in p.items() if c[0] in (FELT, "breath") and v}  # noqa: E731
    assert mine(g.get_pose()) == pytest.approx(mine(kept))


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


def mouths(**more) -> P.Drawings:
    """A mouth of drawings that have nothing in common, each drawn where it lies."""
    line = lambda *p, **kw: P.VMobject(stroke_color="#402020", stroke_width=5, fill_opacity=0, **kw).set_points_smoothly([(*q, 0) for q in p])  # noqa: E731
    return P.Drawings({"rest": line((-.25, -.55), (0, -.56), (.25, -.55), key="shut"), "smile": line((-.3, -.45), (0, -.6), (.3, -.45), key="smiles"), "sad": line((-.25, -.65), (0, -.5), (.25, -.65), key="down"),
                       "oh": P.Ellipse(width=.2, height=.3, fill_color="#402020", fill_opacity=1, stroke_width=0, key="round").move_to((0, -.55, 0)), "wry": P.Square(.1, key="own").move_to((.1, -.5, 0)), **more})


def drawn(**more) -> P.Face:
    head = P.Ellipse(width=2.0, height=2.4, fill_color="#d8a070", fill_opacity=1, stroke_width=0)
    eye = lambda s: P.Drawings({"rest": P.Dot((.4 * s, .2, 0), radius=.08, color="#222222", key=f"{s} open"), "shut": P.Line((.4 * s - .1, .2, 0), (.4 * s + .1, .2, 0), stroke_color="#222222", key=f"{s} shut")})  # noqa: E731
    brow = lambda s: [(s * x, y) for x, y in ((.66, .46), (.53, .54), (.4, .57), (.27, .55), (.14, .5))]  # noqa: E731
    return P.Face(head, eyes={"right": eye(-1), "left": eye(1)}, brows={"right": brow(-1), "left": brow(1)}, mouth=mouths(), **more)


def seen(s, tmp, pld_ir, names) -> list[str]:  # noqa: F811
    """Which of some drawings is there on each frame."""
    out = []
    for f in values(s, tmp, pld_ir):
        there = [n for n in names if f[n]["visible"]]
        assert len(there) == 1, there
        out.append(there[0])
    return out


def test_a_mouth_of_several_drawings_goes_through_a_feeling_without_a_flicker(pld_ir, tmp_path):  # noqa: F811
    s, r = P.Scene(fps=24), P.Rig(joints={"neck": (0, 4)}, chains={})
    f = drawn()
    r.add(f.shift((0, 5, 0)), on="neck", name="face")
    s.add(r)
    s.play(P.Act(r, {(.2, 1.2): {"feels": "happy"}, (2.4, 4.0): {"feels": "sad", "swallows": 1}, 4.6: {"mouth": "wry"}, 5.4: {"face": "surprised"}, 6.0: {"face": {"blink": 1}}, 6.4: {"face": {"blink": 0}}}))
    names = ["shut", "smiles", "down", "round", "own"]
    mouth = seen(s, tmp_path, pld_ir, names)
    goes = [m for k, m in enumerate(mouth) if not k or m != mouth[k - 1]]
    assert goes == ["shut", "smiles", "shut", "down", "own", "round"]
    runs = np.diff([k for k, m in enumerate(mouth) if not k or m != mouth[k - 1]])
    assert runs.min() >= 3  # an eighth of a second


def test_a_drawing_of_an_eye_that_is_shut_blinks(pld_ir, tmp_path):  # noqa: F811
    s, f = P.Scene(fps=24), drawn()
    s.add(f)
    s.play(P.Act(f, {.5: {"blink": 1}, .8: {"blink": 0}, 1.4: {"turn": .3}}))
    eye = seen(s, tmp_path, pld_ir, ["1 open", "1 shut"])
    assert eye[0] == eye[-1] == "1 open" and "1 shut" in eye[8:16]
    with pytest.raises(ValueError, match="stand in no row"):
        P.Face(P.Circle(), mouth=P.Drawings([P.Square(), P.Circle()]))
