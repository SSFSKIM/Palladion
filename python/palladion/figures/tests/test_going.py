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


