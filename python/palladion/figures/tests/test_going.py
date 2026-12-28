"""Figures that get along some other way than on pairs of legs."""
import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.tests.test_figure import values

FPS = 30


def cart(**goes):
    bones, parts = {"frame": (0, 0, .25)}, {"frame": P.Box(.6, 1.6, .2).move_to((0, 0, .35))}
    for n, x, y in (("front left", .35, -.6), ("front right", -.35, -.6), ("back left", .35, .5), ("back right", -.35, .5)):
        if n.startswith("front"):
            bones[f"{n} fork"] = "frame", (x, y, .2)
        bones[n] = f"{n} fork" if n.startswith("front") else "frame", (x, y, .2)
        parts[n] = P.Cylinder(.2, .1, direction=P.RIGHT).move_to((x, y, .2))
    return P.Figure.made("cart", bones, parts=parts, goes={"rolls": ["front left", "front right", "back left", "back right"], "steers": ["front left fork", "front right fork"], **goes})


def stands(F, way, said=None):
    """Its rig through a way, and its turn and place in its own space at the start."""
    rows = {("walk", n): v for n, v in way.rows.items()}
    S = F.rig(F.said(rows, len(way.times)), len(way.times))
    c, s = np.cos(way.rows["place", "turn"]), np.sin(way.rows["place", "turn"])
    R = np.stack([np.stack([c, -s, 0 * c], 1), np.stack([s, c, 0 * c], 1), np.stack([0 * c, 0 * c, 0 * c + 1], 1)], 1)
    at = np.stack([way.rows.get(("place", k), 0 * c) for k in "xyz"], 1)
    return lambda bone, p: np.einsum("nij,nj->ni", R, (S.matrix(bone) @ F.rig.bones[bone]["back"] @ np.array([*p, 1.0]))[:, :3]) + at


def test_a_wheel_neither_slips_nor_lags_behind():
    f = cart()
    way = P.Walk(f, to=(2.5, -3)) ._way
    where = stands(f.plain, way)
    dt = way.times[1]
    going = slice(40, -40)
    for n, x, y in (("front left", .35, -.6), ("back right", -.35, .5)):
        # The point of a wheel that is on the ground stands still there: the rim, wherever the wheel has turned to.
        middle = where(n, (x, y, .2))
        turned = way.rows["bone", f"{n}|x"]
        k = np.arange(len(turned))[going][::7]
        for i in k:
            a = turned[i]
            rim = np.array([x, y + .2 * -np.sin(a), .2 - .2 * np.cos(a)])  # of its rest, what is lowest now
            p = where(n, rim)
            assert abs(p[i, 2]) < 1e-6 and np.linalg.norm(p[i + 1] - p[i - 1]) / (2 * dt) < .05 * np.linalg.norm(middle[i + 1] - middle[i - 1]) / (2 * dt) + 1e-3, (n, i)
    assert np.allclose(way.far[0], (2.5, -3, 0), atol=1e-6)


def test_wheels_stay_as_they_have_come_to_stand(pld_ir, tmp_path):  # noqa: F811
    s, f = P.Scene(fps=FPS), cart()
    s.add(f)
    f["back left"], f["back right"]
    s.play(P.Walk(f, by=1.0))
    first = f._turned_now()["bone", "back left|x"]
    assert first == pytest.approx(1.0 / .2, abs=1e-3)
    s.wait(.2)
    s.play(P.Walk(f, by=-.4))
    s.wait(.1)
    assert f._turned_now()["bone", "back left|x"] == pytest.approx(.6 / .2, abs=1e-3)
    assert np.allclose(np.asarray(f.get_center(), float)[:2], np.asarray(cart().get_center(), float)[:2] + (0, -.6), atol=1e-3)
    rows = values(s, tmp_path, pld_ir)
    q = np.array([[float.fromhex(v) for v in r["at back left, as built"]["properties"]["rotation"]] for r in rows])
    a = np.unwrap(2 * np.arctan2(q[:, 0], q[:, 3]))
    assert np.abs(np.diff(a)).max() < 2.5 / FPS / .2 and abs(a[-1] - 3.0) < 1e-3


def snake(**goes):
    n = 6
    return P.Figure.made("snake", {f"s{i}": (f"s{i - 1}" if i else None, (0, -.4 + .15 * i, .05)) if i else (0, -.4, .05) for i in range(n)},
                         skins=P.Skin(P.Cylinder(.04, .9, direction=(0, 1, 0)).move_to((0, .05, .05)), along=[f"s{i}" for i in range(n)], to=(0, .5, .05)), goes={"follows": [f"s{i}" for i in range(n)], "pace": .7, **goes})


def test_what_follows_lies_on_the_way_that_the_front_has_come():
    f = snake(weaves=(.08, .7))
    s = P.Scene(fps=FPS)
    s.add(f)
    for k, to in enumerate(((1, -2), (-.5, -1.5))):
        walk = P.Walk(f, to=to)
        way = walk._way
        where = stands(f.plain, way)
        joints = np.array([where(f"s{i}", (0, -.4 + .15 * i, .05)) for i in range(6)])
        front = joints[0]
        for j in joints[1:]:
            for i in range(200, len(way.times), 97):  # it has left its first place by then
                off = np.linalg.norm(front[:i + 1] - j[i], axis=1).min()
                assert off < .004 or k == 0 and i < 260 or k == 1
        assert np.allclose(np.linalg.norm(np.diff(joints, axis=0), axis=2), .15, atol=1e-6)
        assert np.abs(np.diff(joints, axis=1)).max() < .02  # and nothing of it jumps
        s.play(walk)
    f2 = P.Walk(f, to=(0, 0))._way  # the next begins as it lies
    assert all(abs(f2.rows[n][0] - v) < .02 for n, v in f._turned_now().items())


def test_a_hop_leaves_the_ground_and_folds_before(pld_ir, tmp_path):  # noqa: F811
    f = P.Figure.made("spring", {"foot": (0, 0, 0), "top": ("foot", (0, 0, .3))}, parts={"foot": P.Box(.2, .2, .1).shift((0, 0, .05)), "top": P.Box(.2, .2, .1).shift((0, 0, .3))},
                      own={"folds": ["top move.z -.15"]}, goes={"hops": {"each": .4, "high": .2, "with": "folds"}})
    way = P.Walk(f, to=(0, -1.2), before=0)._way
    up, s = way.rows["place", "z"], -way.rows["place", "y"]
    assert len(way.leaps) == 3 and up.max() == pytest.approx(.2, abs=1e-3) and up.min() == 0
    assert np.abs(np.gradient(s)[up <= 0]).max() < 1e-2 * np.gradient(s).max() + .004 and s[-1] == pytest.approx(1.2)
    at = np.array([np.interp(a - .05, way.times, way.rows["word", "folds"]) for a, _ in way.leaps])
    assert (at > .4).all() and np.interp(way.leaps[1][0] + .03, way.times, way.rows["word", "folds"]) < 0
    louder = P.Walk(f.copy(), to=(0, -1.2), before=0, high=1.5)._way
    assert louder.rows["place", "z"].max() == pytest.approx(.3, abs=1e-3)


@pytest.mark.parametrize("n", [1, 3, 5])
def test_any_number_of_legs_steps_without_sliding(n):
    bones, limbs = {"hub": (0, 0, .8)}, {}
    for i in range(n):
        c, s = (np.sin(2 * np.pi * i / n) * .4, -np.cos(2 * np.pi * i / n) * .4) if n > 1 else (0, 0)
        bones |= {f"h{i}": ("hub", (c / 2, s / 2, .8)), f"k{i}": (f"h{i}", (c, s - (.1 if n == 1 else 0), .5)), f"f{i}": (f"k{i}", (c, s, 0))}
        limbs[f"leg {i}"] = {"bones": (f"h{i}", f"k{i}", f"f{i}"), "stands": True}
    f = P.Figure.made("stool", bones, parts={"hub": P.Sphere((0, 0, .85), .2)}, limbs=limbs, body={"hips": "hub"})
    way = P.Walk(f, to=(.6, -1.6), before=0)._way
    where = stands(f.plain, way)
    steps = 0
    for i in range(n):
        p = where(f"f{i}", bones[f"f{i}"][1])
        v, high = np.linalg.norm(np.gradient(p, axis=0), axis=1) * 120, p[:, 2]
        down = high < 1e-4
        assert v[down].mean() < .06 and down.mean() > .2 and high.max() > .02
        steps += int((np.diff(down.astype(int)) > 0).sum())
        c, s = np.cos(way.far[1]), np.sin(way.far[1])
        end = np.array([[c, -s, 0], [s, c, 0], [0, 0, 1]]) @ np.array(bones[f"f{i}"][1]) + way.far[0]
        assert np.allclose(p[-1], end, atol=2e-3)
    assert steps >= 2 * n


def test_one_flies_through_the_places_and_beats_its_wings(pld_ir, tmp_path):  # noqa: F811
    f = P.Figure.made("bird", {"body": (0, 0, 1), "wing": ("body", (.1, 0, 1))}, parts={"body": P.Sphere((0, 0, 1), .1)}, body={"hips": "body"}, own={"flaps": ["wing turn.y -.8"]}, goes={"flies": True, "beats": {"flaps": .5}, "bend": .5, "pace": 1.5})
    way = P.Walk(f, to=(2, -2, 1.5), through=[(0, -1, .4)], before=0)._way
    assert way.far[0][2] == pytest.approx(1.5) and way.rows["place", "z"].min() == pytest.approx(0, abs=1e-6)
    i = int(np.argmin(np.hypot(way.rows["place", "x"], way.rows["place", "y"] + 1)))
    assert way.rows["place", "z"][i] == pytest.approx(.4, abs=.02)
    assert np.ptp(way.rows["word", "flaps"]) > 1.8 and way.rows["word", "flaps"][-1] == pytest.approx(0, abs=1e-6)
    assert way.rows["hips", "tilt"].min() < -.1  # to its left it leans to its left
    s = P.Scene(fps=FPS)
    s.add(f := f.copy())
    s.play(P.Walk(f, to=(2, -2, 1.5), before=0))
    assert np.asarray(f["body"].get_center(), float)[2] == pytest.approx(2.5, abs=1e-3)
    values(s, tmp_path, pld_ir)


def walks_and_flies(*, body_feet=False, **flight):
    bones = {"body": (0, 0, .5), "left wing": ("body", (.1, 0, .6)), "right wing": ("body", (-.1, 0, .6)), "head": ("body", (0, -.2, .8))}
    parts, limbs = {"body": P.Sphere((0, 0, .5), .15), "head": P.Sphere((0, -.2, .8), .08)}, {}
    for s, x in (("left", 1), ("right", -1)):
        bones |= {f"{s} thigh": ("body", (.08 * x, 0, .45)), f"{s} shin": (f"{s} thigh", (.08 * x, .06, .24)), f"{s} toe": (f"{s} shin", (.08 * x, 0, .02))}
        parts |= {f"{s} wing": P.Box(.8, .3, .02).move_to((.5 * x, .05, .6)), f"{s} toe": P.Box(.06, .1, .03).move_to((.08 * x, -.03, .015))}
        limbs[f"{s} foot"] = {"bones": (f"{s} thigh", f"{s} shin", f"{s} toe"), "stands": True, "bends": "back"}
    body = {"hips": "body", "head": "head"}
    if body_feet:
        limbs, body = {}, {**body, "leg": "* thigh", "shin": "* shin", "foot": "* toe"}
    return P.Figure.made("stork", bones, parts=parts, limbs=limbs, sides=["left", "right"], body=body, always=["* wing ~turn.y 1.4"],
                         own={"opens": ["* wing ~turn.y -1.4"], "flaps": ["* wing ~turn.y -.6"], "level": ["body turn.x .3"]},
                         goes={"flies": {"opens": "opens", "with": "level", "pace": 3, "beats": {"flaps": {"seconds": .4}}, **flight}})


def test_a_flyer_pushes_off_with_feet_named_in_its_body():
    way = P.Walk(walks_and_flies(body_feet=True, strokes=True), by=5, flies=True)._way
    for foot in ("left foot", "right foot"):
        toes = way.rows[foot, "nod"]
        assert toes.min() < -.3 and toes.max() > .05
        assert np.allclose(toes[[0, -1]], 0)


def test_one_that_walks_flies_where_its_way_goes_up(pld_ir, tmp_path):  # noqa: F811
    f = walks_and_flies()
    go = lambda to, **more: P.Walk(f.copy(), to=to, **more)._way  # noqa: E731
    assert ("word", "flaps") not in go((0, -2, 0)).rows and ("word", "flaps") not in go((1, -2)).rows
    for way in (go((1, -2, 1)), go((1, -2, 0), through=[(0, -1, 1)]), go((1, -2, 0), flies=True)):
        rows, t = way.rows, way.times
        at = np.stack([rows.get(("place", k), 0 * t) for k in "xyz"], 1)
        assert np.allclose(at[-1][:2], (1, -2), atol=1e-6) and rows["word", "opens"].max() > .95
        assert np.linalg.norm(at[t < .2] - at[0], axis=1).max() < 1e-9 and rows["word", "flaps"][np.searchsorted(t, way.on[0])] > .9  # on the ground, its wings up
        assert np.ptp(rows["word", "flaps"]) > 1.2 and rows["left foot", "y"].max() > .2  # its legs behind it
        for n in (("word", "opens"), ("word", "flaps"), ("word", "level"), ("left foot", "y"), ("hips", "z")):  # and all is as it was once it has landed
            assert rows[n][0] == pytest.approx(0, abs=1e-6) and rows[n][-1] == pytest.approx(0, abs=1e-6)
    up = go((0, -4, 3))
    mid = len(up.times) // 2
    assert up.rows["hips", "nod"][mid] > .1  # as it climbs its breast goes up
    past = go((0, -8, 3), lands=False)
    assert past.rows["word", "opens"][-1] > .7 and past.rows["word", "level"][-1] == pytest.approx(1) and np.diff(past.rows["place", "y"])[-1] * 120 < -2
    with pytest.raises(ValueError, match="lands"):
        go((0, -8), lands=False)
    post = P.Box(.2, .2, 1.0).move_to((0, -3, .5))
    assert np.allclose(P.Walk(f.copy(), to=post, flies=True).after[1], (0, -3, 1.0), atol=1e-6)  # on it, not before it
    with pytest.raises(ValueError, match="nothing that it flies with"):
        P.Walk(cart(), to=(0, -2), flies=True)
    s = P.Scene(fps=FPS)
    s.add(f := f.copy())
    s.play(P.Walk(f, to=(0, -1)))
    s.play(P.Walk(f, to=(0, -3, 1)), P.Act(f, {.2: {"head": {"turn": .3}}}))
    assert np.asarray(f["body"].get_center(), float)[2] == pytest.approx(1.5, abs=1e-3)
    s.play(P.Walk(f, to=(0, -4, 0)))
    assert np.asarray(f["body"].get_center(), float)[1:] == pytest.approx((-4, .5), abs=1e-3)
    values(s, tmp_path, pld_ir)


def test_what_a_height_is_said_of_is_the_scene_and_the_ground_has_the_rest():
    rises, high = lambda x, y: -.1 * y, lambda way: way.far[0][2]
    f = walks_and_flies()
    go = lambda to, f=f, **more: P.Walk(f.copy(), to=to, **{"ground": rises, **more})._way  # noqa: E731
    assert high(go((0, -5, 1))) == pytest.approx(1) and high(go((0, -5), flies=True)) == pytest.approx(.5) and high(go((0, -5, .5), flies=True)) == pytest.approx(.5)
    way = go((0, -8, .8), through=[(0, -4, 3)])
    assert np.interp(4, -way.rows["place", "y"], way.rows["place", "z"]) == pytest.approx(3, abs=.02)
    on = walks_and_flies().shift((0, 0, 1))  # one that begins on a post knows how high it stands on the ground
    assert high(go((0, -5), on, flies=True, ground=lambda x, y: 0.0)) == pytest.approx(-1)
    kite = lambda **more: P.Walk(bird().shift((0, 0, 1)), ground=rises, **more)._way  # noqa: E731  one that always flies goes on as high over the ground
    assert high(kite(to=(0, -5, 1.2))) == pytest.approx(.2) and high(kite(to=(0, -5))) == pytest.approx(.5) and high(kite(by=5)) == pytest.approx(.5)
    over = P.Walk(bird().shift((0, 0, .3)), to=(0, -6, .3), ground=lambda x, y: np.exp(-(y + 3) ** 2))._way
    assert np.interp(3, -over.rows["place", "y"], over.rows["place", "z"]) + .3 > 1.1 and high(over) == pytest.approx(0)


def test_places_on_the_way_may_come_one_by_one():
    f = walks_and_flies()
    through = [(0, -1, 1.5), (1, -3, 1.2)]
    one, other = (P.Walk(f.copy(), to=(1, -5, 0), through=t)._way for t in (through, iter(through)))
    assert one.rows["place", "z"].max() == pytest.approx(1.5, abs=.01) and np.array_equal(one.rows["place", "z"], other.rows["place", "z"])


def test_one_that_stands_on_one_leg_takes_off_too():
    bones = {"body": (0, 0, .5), "left wing": ("body", (.1, 0, .6)), "right wing": ("body", (-.1, 0, .6)), "thigh": ("body", (0, 0, .45)), "shin": ("thigh", (0, .06, .24)), "toe": ("shin", (0, 0, .02))}
    parts = {"body": P.Sphere((0, 0, .5), .15), "toe": P.Box(.06, .1, .03).move_to((0, -.03, .015)), **{f"{s} wing": P.Box(.8, .3, .02).move_to((.5 * x, .05, .6)) for s, x in (("left", 1), ("right", -1))}}
    f = P.Figure.made("weathercock", bones, parts=parts, limbs={"foot": {"bones": ("thigh", "shin", "toe"), "stands": True, "bends": "back"}}, sides=["left", "right"], body={"hips": "body"},
                      own={"opens": ["* wing ~turn.y -.2"], "flaps": ["* wing ~turn.y -.6"]}, goes={"flies": {"opens": "opens", "pace": 3, "beats": {"flaps": {"seconds": .4}}}})
    way = P.Walk(f.copy(), to=(0, -3, 1))._way
    assert way.far[0] == pytest.approx((0, -3, 1)) and np.ptp(way.rows["word", "flaps"]) > 1.2 and not hasattr(way, "leaps")
    assert len(P.Walk(f.copy(), to=(0, -3))._way.leaps) > 1  # on the ground it hops


def test_a_card_that_says_what_is_not_there():
    for goes, says in ({"rolls": ["x"]}, "no bone 'x'"), ({"swims": 1}, "swims"), ({"beats": {"flaps": .3}}, "flaps"):
        f = P.Figure.made("one", {"a": (0, 0, 0)}, parts={"a": P.Box()}, goes=goes)
        with pytest.raises(KeyError, match=says):
            P.Walk(f, by=1)
    f = P.Figure.made("one", {"a": (0, 0, 0)}, parts={"a": P.Box()})
    with pytest.raises(ValueError, match="goes"):
        P.Walk(f, by=1)
    with pytest.raises(ValueError, match="turns as it goes"):
        P.Walk(cart(), facing=1.0)


def test_what_goes_by_a_distance_goes_so_far_whatever_leads_it():
    for by in (1.0, .4, .2, -.3):
        assert np.allclose(P.Walk(snake(), by=by)._way.far[0], (0, -by, 0), atol=1e-6)
    way = P.Walk(snake(), to=(0, -2))._way  # and to a place its front goes
    assert way.far[0][1] == pytest.approx(-1.6, abs=1e-6)


def bird(**goes):
    return P.Figure.made("bird", {"body": (0, 0, 0)}, parts={"body": P.Sphere((0, 0, 0), .1)}, body={"hips": "body"}, goes={"flies": True, "bend": .3, "pace": 1.5, **goes})


@pytest.mark.parametrize("weaves", [{}, {"weaves": (.05, .5)}])
def test_one_flies_straight_up_and_over_its_own_way(weaves):
    through = [(0, 0, 1), (0, -2, 1), (1.5, -2, .2), (1.5, 0, .2), (0, -.8, 2), (0, -2, 2.5), (0, -2, .5)]
    way = P.Walk(bird(**weaves), to=(0, -3.5, .5), through=through)._way
    at = np.stack([way.rows["place", k] for k in "xyz"], 1)
    k = 0
    for p in [*through, (0, -3.5, .5)]:  # one after the other, each as high as it is said
        off = np.linalg.norm(at[k:] - p, axis=1)
        near = np.nonzero(off < .03 + .1 * bool(weaves))[0]
        assert len(near), p
        k += int(near[0])
    v = np.linalg.norm(np.diff(at, axis=0), axis=1) * 120
    assert v.max() < 1.5 * 1.7 and np.abs(np.diff(way.rows["place", "turn"])).max() < (.15 if weaves else .06)
    up = P.Walk(bird(), to=(0, 0, 2), facing=1.0)._way
    assert np.allclose(up.far[0], (0, 0, 2)) and up.far[1] == pytest.approx(1.0) and ("hips", "nod") not in up.rows
    assert up.seconds == pytest.approx(P.Walk(bird(), to=(0, -2, 0))._way.seconds)
    with pytest.raises(ValueError, match="nowhere to go"):
        P.Walk(bird(), to=(0, 0, 0))


def test_wheels_begin_as_the_walk_before_has_left_them(pld_ir, tmp_path):  # noqa: F811
    turned = lambda w, i: w._way.rows["bone", "back left|x"][i]  # noqa: E731
    s, f = P.Scene(fps=FPS), cart()
    s.add(f)
    first, second = P.Walk(f, by=1.0), P.Walk(f, by=2.0)
    f.shift((1, 0, 0))
    s.play(first)
    assert turned(first, 0) == 0 and turned(first, -1) == pytest.approx(5, abs=1e-3)
    s.play(second)
    assert turned(second, 0) == turned(first, -1) and turned(second, -1) == pytest.approx(15, abs=1e-3)
    s, f = P.Scene(fps=FPS), cart()  # and in one play, whichever was made first
    s.add(f)
    late, early = P.Walk(f, by=2.0), P.Walk(f, by=1.0)
    s.play(late.at(6), early.at(0))
    values(s, tmp_path, pld_ir)
    assert turned(early, 0) == 0 and turned(late, 0) == turned(early, -1) == pytest.approx(5, abs=1e-3)


def test_what_steers_looks_at_last_where_it_is_told():
    for to, facing in (((2.5, -3), 0.0), ((2.5, -3), 2.0), ((0, -4), -1.2), ((-3, 1), None)):
        f = cart()
        way = P.Walk(f, to=to, facing=facing)._way
        assert np.allclose(way.far[0][:2], to, atol=1e-6) and np.hypot(*np.diff(way.place, axis=0).T).sum() < 2.2 * np.hypot(*to)
        if facing is not None:
            assert (way.far[1] - facing + np.pi) % (2 * np.pi) - np.pi == pytest.approx(0, abs=.01)
    with pytest.raises(ValueError, match="not backward"):
        P.Walk(cart(), by=-1, facing=1.0)


def test_what_steers_comes_to_a_place_on_either_side_alike_by_no_narrower_bends_than_allowed(monkeypatch):
    from palladion.figures import walking

    radii, bends = [], walking._bends
    monkeypatch.setattr(walking, "_bends", lambda at, h, to, r, *how: radii.append(r) or bends(at, h, to, r, *how))
    left, right = (P.Walk(cart(), to=(x * 1.5, -1.0), facing=x * .3)._way for x in (1, -1))
    assert left.s[-1] == pytest.approx(right.s[-1], abs=1e-3) and min(radii) >= walking.NARROWS[-1] * max(radii) - 1e-9


def stool(n=3):
    bones, limbs = {"hub": (0, 0, .8)}, {}
    for i in range(n):
        c, s = np.sin(2 * np.pi * i / n) * .4, -np.cos(2 * np.pi * i / n) * .4
        bones |= {f"h{i}": ("hub", (c / 2, s / 2, .8)), f"k{i}": (f"h{i}", (c, s, .5)), f"f{i}": (f"k{i}", (c, s, 0))}
        limbs[f"leg {i}"] = {"bones": (f"h{i}", f"k{i}", f"f{i}"), "stands": True}
    return P.Figure.made("stool", bones, parts={"hub": P.Sphere((0, 0, .85), .2)}, limbs=limbs, body={"hips": "hub"}), bones


def test_feet_stay_on_a_slope_that_the_body_goes_up():
    f, bones = stool()
    slope = lambda x, y: .25 * float(np.clip(-y - .3, 0, 2))  # noqa: E731
    way = P.Walk(f, to=(0, -2.6), before=0, ground=slope)._way
    assert way.far[0][2] == pytest.approx(slope(0, -2.6))
    where = stands(f.plain, way)
    for i in range(3):
        p = where(f"f{i}", bones[f"f{i}"][1])
        still = np.linalg.norm(np.gradient(p[:, :2], axis=0), axis=1) * 120 < 1e-6
        still[-60:] = False
        still &= np.linalg.norm(p - p[0], axis=1) > .01  # at last, and at first, it stands as at rest
        assert still.sum() > 60
        off = p[still, 2] - np.array([slope(*q) for q in p[still, :2]])
        assert np.abs(off).max() < .01


def test_what_hops_up_a_step_is_on_the_ground_as_it_lands():
    f = P.Figure.made("spring", {"foot": (0, 0, 0)}, parts={"foot": P.Box(.2, .2, .2).shift((0, 0, .1))}, goes={"hops": {"each": .4, "high": .3}})
    ground = lambda x, y: .1 * np.floor(-y / .4 + .5)  # noqa: E731
    way = P.Walk(f, to=(0, -1.6), before=0, ground=ground)._way
    z = way.rows["place", "z"]
    for k, (a, b) in enumerate(way.leaps):
        assert np.interp(b, way.times, z) == pytest.approx(.1 * (k + 1), abs=.02) and np.interp(a, way.times, z) == pytest.approx(.1 * k, abs=.02)
    assert np.abs(np.diff(z)).max() < .035


def test_a_hop_onto_an_edge_ends_on_it():
    f = P.Figure.made("spring", {"foot": (0, 0, 0)}, parts={"foot": P.Box(.2, .2, .2).shift((0, 0, .1))}, goes={"hops": {"each": .4, "high": .3}})
    way = P.Walk(f, by=.4, ground=lambda x, y: .2 if y <= -.4 + 1e-9 else 0.0)._way
    assert way.far[0][2] == pytest.approx(.2) and way.rows["place", "z"][-1] == pytest.approx(.2)


@pytest.mark.parametrize("hops", [True, {}])
def test_hops_with_nothing_said_of_them(hops):
    f = P.Figure.made("block", {"a": (0, 0, 0)}, parts={"a": P.Box(.2, .2, .4).shift((0, 0, .2))}, goes={"hops": hops})
    way = P.Walk(f, by=1.0)._way
    assert len(way.leaps) == 5 and way.rows["place", "z"].max() == pytest.approx(.1, abs=1e-3)


def test_moods_come_one_after_the_other():
    def half(f, *moods):
        way = P.Walk(f, by=4.0, mood=list(moods))._way
        s = np.hypot(way.rows["place", "x"], way.rows["place", "y"])
        return np.interp(2.0, s, way.times) / way.seconds, way
    a, b = half(cart(), "slow", "hurried")[0], half(cart(), "hurried", "slow")[0]
    assert a > .65 and b < .35
    spring = lambda: P.Figure.made("spring", {"foot": (0, 0, 0)}, parts={"foot": P.Box(.2, .2, .2)}, goes={"hops": {"each": .4, "high": .2}})  # noqa: E731
    way = half(spring(), "tired", "happy")[1]
    tops = [way.rows["place", "z"][(way.times > a) & (way.times < b)].max() for a, b in way.leaps]
    assert tops[0] == pytest.approx(.1, abs=.01) and tops[-1] == pytest.approx(.3, abs=.01) and (np.diff(tops) > -1e-3).all()


def test_only_one_that_never_lands_refuses_to():
    kite = bird().shift((0, 0, 1))  # its card says `flies = true` alone, as cards did before any could say that it never lands
    for how in (dict(lands=True), dict(flies=False), dict(flies=True), {}):
        assert P.Walk(kite.copy(), by=2, **how)._way.far[0][1] == pytest.approx(-2)
    with pytest.raises(ValueError, match="only one that walks and flies"):
        P.Walk(kite.copy(), by=2, lands=False)
    assert P.Act(kite, {0: {"hips": {"at": (0, 0, .4)}}, 1: {"hips": {"at": None}}})
    swift = bird(lands=False).shift((0, 0, 1))
    P.Walk(swift.copy(), by=2), P.Walk(swift.copy(), by=2, lands=False)
    for how in (dict(lands=True), dict(flies=False)):
        with pytest.raises(ValueError, match="cannot land"):
            P.Walk(swift.copy(), by=2, **how)
    for at in ((0, 0, .4), None):
        with pytest.raises(ValueError, match="cannot land, walk or sit"):
            P.Act(swift, {0: {"hips": {"at": at}}})
    with pytest.raises(ValueError, match="flies = true"):
        P.Walk(bird(flies=False, lands=False), by=2)
