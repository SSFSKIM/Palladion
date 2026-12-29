"""Tears (`figures/tears.py`)."""

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.figures import tears

pytestmark = pytest.mark.filterwarnings("ignore::ResourceWarning")


def _head(name="crier", **more):
    ball = P.Sphere(radius=.12).move_to((0, 0, 1.1))
    return P.Figure.made(name, {"post": (0, 0, 0), "top": ("post", (0, 0, 1))}, parts={"top": ball}, body={"head": [("top", 1.0)]}, eyes={"left": ("top", .045, -.09, 1.12), "right": ("top", -.045, -.09, 1.12), "reach": (1, 1, 1)}, **more)


def _told(much, side="right", n=1):
    out = {}
    tears.run(out, "top", {side: much}, n)
    return np.array([out[f"top|prop:tears {side} {k}"] for k in range(tears.KEYS)]), out[f"top|prop:tears {side} rim"]


def test_one_number_is_how_far_they_are():
    way, rim = _told(0.0)
    assert not way.any() and not rim.any()
    way, rim = _told(tears.FILLS)  # the eye is full, and nothing has left it
    assert rim[0] == 1 and way.max() < .01
    at = [int(_told(v)[0][:, 0].argmax()) for v in (.4, .55, .7, .8)]
    assert at == sorted(set(at)) and at[-1] > .6 * tears.KEYS  # the drop goes down
    half = _told(.55)[0][:, 0]
    assert half[:at[1] - 4].min() > .8 * tears.WET and half[at[1] + 5:].max() < 1e-6  # it is wet behind it and dry before it
    done = [_told(v)[0][:, 0] for v in (1.0, 2.0)]
    assert np.allclose(*done) and done[0].max() < 1.4 * tears.WET and done[0].min() > .6 * tears.WET  # each whole number is one that has run
    again = _told(1.55)[0][:, 0]
    assert again.max() > .9 and again[-4:].min() > .6 * tears.WET  # a second one on the way of the first
    v = np.linspace(0, 3, 30001)  # and nothing jumps, from one to the next neither
    way, rim = _told(v, "left", len(v))
    assert np.abs(np.diff(way, axis=1)).max() < .01 and np.abs(np.diff(rim)).max() < .01
    assert np.argmax(_told(v[:10000], "right", 10000)[0][20] > .3) < np.argmax(way[20] > .3)  # the two eyes don't weep in step


def test_they_run_down_the_face():
    P.Scene(fps=20)
    F = _head().plain
    assert tears.lay(F) and tears.NAME not in list(F.file.skins.meshes)  # among what a hand or an ear is looked for in there are none
    m, size = F.file.skins.meshes[tears.NAME], tears._size(F)
    off = lambda much: np.linalg.norm(F.file.skins.points(tears.NAME, F.rig(F.said({("face", ("number", "tearsRight")): much}, 1), 1))[0] - (0, 0, 1.1), axis=1) - .12  # noqa: E731
    assert off(0.0).max() < -.02 * size  # all of it is under the skin
    out = {v: m.points[off(v) > .02 * size] for v in (.5, .7)}
    assert all(len(p) and (p[:, 0] < 0).all() and (p[:, 1] < 0).all() for p in out.values()) and out[.7][:, 2].min() < out[.5][:, 2].min() - .5 * size  # down the right cheek, in front
    assert (off(1.0) > 0).any() and off(.5).max() < .13 * size


def test_a_figure_gets_them_as_they_are_spoken_of():
    s = P.Scene(fps=20)
    her = _head()
    s.add(her)
    s.play(P.Act(her, {.5: {"head": {"nod": .1}}}))
    assert tears.NAME not in her.meshes
    s.play(P.Act(her, {(.2, 1.0): {"tears": .8}}))
    assert her.meshes[-1] == tears.NAME and her.meshes.count(tears.NAME) == 1 and her.control("tearsLeft") is not None
    s.play(P.Act(her, {.5: {"tearsLeft": 1}}))
    assert her.meshes.count(tears.NAME) == 1 and her.get_pose()["face", ("number", "tearsRight")] == pytest.approx(.8)


def test_a_copy_and_a_shape_and_a_stance_have_them_too():
    s = P.Scene(fps=20)
    her = _head()
    s.add(her)
    s.play(her.animate(run_time=.5).shift((.5, 0, 0)))
    s.play(P.Act(her, {.5: {"tears": 1}}))
    twin = her.copy()
    s.add(twin.shift((1, 0, 0)))
    drawn = [c.key for c in twin.node.children].count(tears.NAME)
    assert drawn == 1 and twin.meshes.count(tears.NAME) == 1 and [c.key for c in her.node.children].count(tears.NAME) == 1
    assert next(c for c in twin.node.children if c.key == tears.NAME).bent.rig is twin.rig
    s.play(P.Act(twin, {.5: {"tears": 2}}))
    assert tears.NAME in _head("sad", stands={"tears": .6}).meshes
    his = _head("sobs", shapes={"eyes": {"cry": {"tears": .6}}})
    s.add(his)
    assert tears.NAME not in his.meshes
    with warnings.catch_warnings():
        warnings.simplefilter("error", UserWarning)
        his.set_pose({"eyes": "cry"})  # nothing moves in its face, and this shows all the same
    assert tears.NAME in his.meshes


def test_a_figure_without_a_face_says_so():
    s = P.Scene(fps=20)
    post = P.Figure.made("post", {"post": (0, 0, 0)}, parts={"post": P.Box(.1, .1, 1)})
    s.add(post)
    with warnings.catch_warnings(record=True) as told:
        warnings.simplefilter("always")
        post.set_pose({"tears": 1})
    assert any("tears" in str(w.message) for w in told)
