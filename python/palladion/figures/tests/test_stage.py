"""A figure in a scene: what the engine works out for it against its plain form, and what a script may do with it."""
import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.figures import stage, vrm
from palladion.rig.tests.test_figure import values

from .test_figures import small

FPS = 20
POSES = {0: {"jawOpen": .1, "gaze": (.2, -2, 1.7)}, (.4, 1): {"head": {"turn": .4}, "right hand": {"at": (-.2, -.3, 1.3)}, "brows": {"up": .5}}, 1.6: {"gaze": {"at": (-1.5, -1, 1.2), "head": .5}, "right hand": {"at": "right side"}}}


@pytest.fixture(scope="module")
def file(tmp_path_factory):
    d = tmp_path_factory.mktemp("figures")
    vrm.Source(small(d / "small.vrm")).write(d / "small")
    return str(d / "small")


def spots(rows, girl, name) -> np.ndarray:
    """Where a part of it is at every frame, in the figure's own coordinates."""
    girl[name]
    return np.array([[float.fromhex(v) for v in r["at " + name]["properties"]["translation"]] for r in rows])


def test_an_act_in_a_scene_is_the_plain_one(file, pld_ir, tmp_path):  # noqa: F811
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    s.add(girl)
    parts = [girl[n] for n in ("head", "right hand", "mouth" if "mouth" in girl.plain.card.places else "neck")]
    play = P.Act(girl, POSES, blinks=(.5,))
    s.play(play)
    s.wait(.3)
    rows = values(s, tmp_path, pld_ir)
    act = girl.act(POSES, alive=0, blinks=(.5,))
    S = act.state(np.minimum(np.arange(len(rows)) / round(play.seconds * FPS), 1) * play.seconds)  # a play lasts whole frames
    for name in girl._parts:
        bone, M = girl._goes_with(name)
        off = np.abs(spots(rows, girl, name) - (S.matrix(bone) @ M)[:, :3, 3]).max(1)
        assert off.max() < 2e-6, (name, [(k, round(float(v), 6)) for k, v in enumerate(off) if v > 2e-6])
    assert len(parts) == 3 and np.ptp(spots(rows, girl, "right hand"), axis=0).max() > .2


def test_it_goes_on_from_where_it_is_wherever_it_stands(file, pld_ir, tmp_path):  # noqa: F811
    """Two acts and a line, of a figure that is moved, turned and made larger, whose hand stays on a thing that moves."""
    s, girl = P.Scene(fps=FPS), P.Figure(file, alive=0)
    girl.shift((1, .2, .5)).rotate(.5, axis=(0, 0, 1)).scale(1.2, about_point=(0, 0, 0))
    turn = 1.2 * np.array([[np.cos(.5), -np.sin(.5), 0], [np.sin(.5), np.cos(.5), 0], [0, 0, 1]])
    away = girl.get_center() - turn @ P.Figure(file).get_center()
    scene = lambda p: turn @ np.array(p, float) + away  # noqa: E731
    dot = P.Sphere(radius=.02).move_to(scene((-.2, -.3, 1.3)))
    s.add(girl, dot)
    hand = girl["right hand"]
    later = P.Act(girl, {.5: {"jawOpen": .5}})  # made before the hand is anywhere
    s.play(P.Act(girl, {.5: {"right hand": {"at": dot, "with": "wrist"}, "gaze": dot}}))
    s.play(later, dot.animate.shift((-.05, .05, -.1)))
    assert girl.get_pose()["face", ("number", "jawOpen")] == pytest.approx(.5)
    s.play(girl.animate.set_pose({"jawOpen": 0, "head": {"nod": .2}}), run_time=.5)
    girl.set_pose({"gaze": None})
    assert not any(v for (n, w), v in girl.get_pose().items() if n == "gaze" and w[0] == "eyes")
    s.wait(.2)
    at = [scene(p) for p in spots(values(s, tmp_path, pld_ir), girl, "right hand")]
    assert np.allclose(at[12], scene((-.2, -.3, 1.3)), atol=1e-4)
    assert np.allclose(at[-1], scene((-.2, -.3, 1.3)) + (-.05, .05, -.1), atol=1e-4)
    assert hand is girl["right hand"]


def test_a_copy_is_another_figure(file, pld_ir, tmp_path):  # noqa: F811
    s, a = P.Scene(fps=FPS), P.Figure(file, alive=0)
    a.set_pose({"chest": {"turn": .5}})
    a["head"]
    b = a.copy()
    s.add(a, b)
    s.play(P.Act(b, {.5: {"chest": {"turn": -.5}, "head": {"nod": .4}}}))
    assert b["head"].node is not a["head"].node
    assert a.get_pose()["chest", "turn"] == pytest.approx(.5) and b.get_pose()["chest", "turn"] == pytest.approx(-.5)
    s.to_wire()
    assert a.rig.program != b.rig.program and len(a.rig.values) < len(b.rig.values)


def test_a_thing_in_its_hand_goes_with_it(file):
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    cup = P.Sphere(radius=.03)
    girl["right hand"].add(cup)
    s.add(girl)
    s.play(P.Act(girl, {.5: {"right hand": {"at": (.1, -.3, 1.4)}}}))
    s.to_wire()
    assert cup.node.parent is girl["right hand"].node
    with pytest.raises(KeyError, match="'right hoof' is no part of"):
        girl["right hoof"]


def test_a_program_is_made_once_for_what_is_said(file, monkeypatch, tmp_path):
    monkeypatch.setenv("PALLADION_CACHE_DIR", str(tmp_path))
    from palladion import results

    monkeypatch.setattr(results, "_stores", {})
    made = []
    real = stage.record.Recording
    monkeypatch.setattr(stage.record, "Recording", lambda *a: made.append(1) or real(*a))

    def film(much, at):
        s, girl = P.Scene(fps=FPS), P.Figure(file)
        s.add(girl)
        s.play(P.Act(girl, {.5: {"jawOpen": much, "gaze": at}}))
        s.to_wire()
        return girl.rig.program

    assert film(.5, (0, -1, 1.5)) == film(.3, (.4, -2, 1)) and len(made) == 1  # an edit of how much or where is no other program
    s, girl = P.Scene(fps=FPS), P.Figure(file)
    s.add(girl.set_pose({"head": {"turn": .1}}))
    s.to_wire()
    assert len(made) == 2
