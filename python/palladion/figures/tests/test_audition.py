"""What a figure is asked before it is lent out (`audition.py`), and what an author asks of it: where its skin is, how two look into each other's eyes, and that a thing put down stands."""
import json
import math

import numpy as np
import pytest

import palladion as P
from palladion.figures import audition, vrm
from palladion.figures.figure import Figure

from .test_figures import small

R, L = "right hand", "left hand"


@pytest.fixture(scope="module")
def file(tmp_path_factory):
    d = tmp_path_factory.mktemp("figures")
    vrm.Source(small(d / "small.vrm")).write(d / "small")
    return str(d / "small")


def test_an_audition_says_what_stands_against_a_figure_and_draws_it(file, tmp_path):
    says = audition.audition(file, tmp_path / "all")
    assert json.loads((tmp_path / "all" / "says.json").read_text())["must"] == says["must"] and says["triangles"] > 100 and says["tall"] > 1
    assert all((tmp_path / "all" / n).stat().st_size > 1000 for n in ("body.png", "behind.png", "hands.png", "face.png"))
    figure = Figure(file)
    figure.card.breath, fingers = {}, dict(figure.card.fingers)
    figure.card.fingers.clear()
    must, _ = audition.lacks(figure)
    assert "no `breath`: it stands dead" in must and any("[fingers]" in line for line in must)
    figure.card.fingers.update(fingers)
    assert "doesn't open" in audition.audition(tmp_path / "nobody", tmp_path / "none")["must"][0]


def test_a_mesh_drawn_out_like_gum_is_named(file):
    figure = Figure(file)
    calm = audition.stretched(figure, {"stands": {}})
    assert max(w[0] for w in calm) < .02
    mesh = max(figure.file.skins.meshes.values(), key=lambda m: len(m.points))
    far = np.argsort(-mesh.points[:, 2])[: len(mesh.points) // 50]  # some of its points go with a hand
    points = figure.file.skins.points
    def torn(name, S, until="end"):
        out = np.array(points(name, S, until), float)
        if figure.file.skins.meshes[name] is mesh:
            out[1:, far] += (0, 0, 2.0)
        return out
    figure.file.skins.points = torn
    try:
        share, name, pose = audition.stretched(figure, {"arms up": {}})[0]
    finally:
        figure.file.skins.points = points
    assert share > .001 and figure.file.skins.meshes[name] is mesh and pose == "arms up"


def test_skin_is_where_a_part_ends_that_way(file):
    girl = P.Figure(file).shift((1, 2, 0)).rotate(.7, axis=P.OUT)
    front, back, side = (np.array(girl["head"].skin(way, by=(0, 0, .05))) for way in ((0, -1, 0), (0, 1, 0), (1, 0, 0)))
    assert front[1] < -.03 < .03 < back[1] and side[0] > .03 and np.allclose([front[2], back[2], side[2]], .05)
    skin = girl.plain._skin_at_rest(lambda: girl.plain.rig({}, 1), "rest")
    head = girl.plain._at_rest.matrix(girl.plain.card.body["head"][-1][0])[0, :3, 3]
    assert np.linalg.norm(skin - (head + front), axis=1).min() < .03
    with pytest.raises(ValueError, match="there is no skin"):
        girl["head"].skin((0, -1, 0), by=(3, 0, 0))
    with pytest.raises(ValueError, match="a way is three numbers"):
        girl["head"].skin((0, 0, 0))


def test_two_look_into_each_others_eyes_on_our_side(file):
    girl, boy = (P.Figure(file, alive=0).rotate(k * .7, axis=P.OUT).shift((-.6 * k, 0, 0)) for k in (1, -1))
    s = P.Scene(fps=20)
    s.add(girl, boy)
    s.camera.set(look_at=(0, 0, 1.4), distance=3, azimuth=-90 * P.DEGREES, elevation=0)
    for one, other in ((girl, boy), (boy, girl)):
        gaze = one.eye_to_eye(other, s.camera)
        way, by = np.subtract(other["head"].get_center(), one["head"].get_center())[:2], np.array(gaze["by"])[:2]
        turned = math.acos(way @ (way + by) / np.linalg.norm(way) / np.linalg.norm(way + by))
        assert by[1] < -.2 and 15 < math.degrees(turned) < 22 and np.linalg.norm(way + by) == pytest.approx(np.linalg.norm(way), rel=1e-3)
        s.play(P.Act(one, {.4: {"gaze": gaze}}))
    assert girl.eye_to_eye(boy, (3, .2, 1.4))["by"] == (0, 0, 0)  # who is seen from before looks straight at the other


@pytest.mark.parametrize("off", [.04, -.03, "on it", "far"])
@pytest.mark.parametrize("both", [False, True])
def test_what_is_put_down_stands_on_what_is_there(file, off, both):
    s, girl = P.Scene(fps=20), P.Figure(file, alive=0)
    table, cup = P.Box(1.2, .5, .04).move_to((0, -.45, .88)), P.Box(.06, .06, .10).move_to((-.15, -.35, .95))
    s.add(girl, table, cup)
    hands = (R, L) if both else (R,)
    up = {"on it": 0, "far": .3}.get(off, off)
    to = {"at": table} if off == "on it" else {"at": (-.05, -.38, .95 + up)}
    s.play(P.Act(girl, {.8: {h: {"at": cup, "holds": cup} for h in hands}, 1.5: {h: {"at": (-.1, -.35, 1.15)} for h in hands}, 2.3: {h: to | {"holds": None} for h in hands}, 3.0: {"hands": None}}))
    x, y, z = cup.get_center()
    assert z == pytest.approx(.95 + (up if off == "far" else 0), abs=4e-3)
    assert off == "on it" or np.allclose((x, y), (-.05, -.38), atol=6e-3)


def test_with_a_part_of_the_hand_ends_as_the_hand_goes_elsewhere(file):
    figure = P.Figure(file, alive=0).plain
    says = {.6: {R: {"at": (-.2, -.35, 1.0), "with": "fingers"}}, 1.0: {R: {"at": (-.2, -.35, 1.05)}}, 1.8: {R: {"at": (.1, -.35, 1.4)}}}
    keys = {t: figure.pose(p) for t, p in says.items()}
    figure.on_goals(keys)
    assert (R, ("with", "fingers")) not in keys[1.0] and keys[1.8][R, ("with", "fingers")] == 0  # a little further on it is the same work


def test_a_hand_half_closed_at_a_point_that_goes_by_a_value_is_known(file):
    s, girl, high = P.Scene(fps=20), P.Figure(file, alive=0), P.ValueTracker(1.1)
    s.add(girl)
    s.play(P.Act(girl, {.8: {L: {"at": (.15, -.35, high.value), "with": "palm", "palm": "in", "fingers": "forward", "hold": .3}}}))
    assert girl[L].get_center()[2] == pytest.approx(1.1, abs=.12)


def test_who_holds_out_a_thing_to_one_far_off_comes_half_of_the_rest(file):
    def put(apart):
        s = P.Scene(fps=20)
        girl, boy = (P.Figure(file, alive=0).rotate(k * np.pi / 2, axis=P.OUT).shift((-k * apart / 2, 0, 0)) for k in (1, -1))
        cup = P.Box(.05, .05, .08).move_to((-apart / 2 + .35, -.15, 1.1))
        s.add(girl, boy, cup)
        s.play(P.Act(girl, {.8: {R: {"at": cup, "holds": cup}}, 1.8: {R: {"gives": boy}}}))
        return cup.get_center()[0]
    with pytest.warns(P.ReachWarning if hasattr(P, "ReachWarning") else UserWarning, match="further off than both their arms reach"):
        far = put(1.9)
    assert abs(far) < .12
