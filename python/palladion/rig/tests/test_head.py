"""`P.Face`: a head that turns, a face that acts, and eyes that go to what they look at before the head does."""

from __future__ import annotations

import warnings
from fractions import Fraction

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.mobject.tests.test_svg import tool  # noqa: F401  (a fixture: what reads the file)
from palladion.rig.acting import Act

from .test_figure import FPS, keys, place, values, watched

D = P.DEGREES
PLACES = dict(eyes={"right": ((-.35, .1), (.36, .3)), "left": ((.35, .1), (.36, .3))},
              brows={s: [(k * x, y) for x, y in ((-.62, .36), (-.48, .46), (-.32, .5), (-.22, .48), (-.14, .44))] for s, k in (("right", 1), ("left", -1))},
              mouth=[(-.2, -.45), (0, -.48), (.2, -.45)])


def face(**kw) -> P.Face:
    return P.Face(P.Ellipse(width=2, height=2.6, fill_color="#eab38a", fill_opacity=1, stroke_width=0, key="skull"), **{**PLACES, **kw})


def test_it_stands_as_it_was_said_and_shows_what_it_is_told() -> None:
    f = face()
    assert np.allclose(f["left eye"].get_center(), (.35, .1, 0), atol=.03) and np.allclose(f["mouth"].get_center(), (0, -.46, 0), atol=.03)
    assert f["right eye white"].width == pytest.approx(.36, abs=.02) and f["right eye white"].height == pytest.approx(.3, abs=.02)
    assert f.width == pytest.approx(2, abs=.01)  # the points somebody looks at count in no box
    narrow, still = f["right eye white"].height, f["teeth"].height
    f.set("laughing")
    assert f["right eye white"].height < .5 * narrow and f["teeth"].height > still + .1 and f["mouth inside"].height > .4
    f.set(blink=1, mouth="oh")
    assert f["left eye white"].height < .02 * 2 + .12 and f["mouth inside"].width < .3
    assert f.get_pose()["mouth", ("drawing", "oh")] == pytest.approx(1)
    f.set({"calm": 1}, blink=0, turn=.3)
    assert f["mouth"].get_center()[0] > .2 and f["right eye"].get_center()[0] > -.35 + .2  # what stands out goes farthest round
    f.set(left_brow={"up": 1})
    assert f["left brow"].get_center()[1] > f["right brow"].get_center()[1] + .04


def test_what_a_face_may_be_told_is_said_with_the_nearest_names() -> None:
    f = face()
    with pytest.raises(KeyError, match="knows no 'hapy': did you mean 'happy'"):
        f.pose("hapy")
    with pytest.raises(KeyError, match="no drawing 'ah'"):
        f.set(mouth="ah")
    with pytest.raises(TypeError, match="two numbers"):
        f.pose({"look": .3})
    with pytest.raises(TypeError, match="goes with the head"):
        f["left eye"].shift(P.UP)
    with pytest.raises(ValueError, match='"left" side and one for the "right"'):
        face(brows={"left": PLACES["brows"]["left"]})
    p = f.pose({"happy": .5, "turn": .2, "look": (.4, 0), "right brow": "up"})
    m = p.mirrored()
    assert m["face", ("number", "turn")] == -.2 and m["face", ("number", "look x")] == -.4 and m["left brow", ("drawing", "up")] == 1


def test_the_eyes_go_at_once_and_the_head_after_and_back_in_it(pld_ir, tmp_path) -> None:  # noqa: F811
    f, s = face(), P.Scene(fps=20)
    s.add(f)
    iris = f["left eye iris"]
    dots = watched(s, f["left eye"])
    pupil = P.Dot(key="pupil").move_to(iris.live)
    s.add(pupil)
    s.play(f.animate.look_at((6, 0, 0)))
    s.wait(.2)
    seen = iris.get_center()[0]
    out = values(s, tmp_path, pld_ir)
    eye, looks = (np.array([place(v, k)[0] for v in out]) for k in (dots[0], "pupil"))
    aside = looks - eye - (looks - eye)[0]
    assert aside[3] > .05 and eye[3] - eye[0] < .25 * (eye[-1] - eye[0])  # the eyes are there while the head has hardly begun
    assert eye[-1] - eye[0] > .1 and aside[-1] < aside[3] - .005  # and turn back in it as it comes after
    assert seen == pytest.approx(looks[-1], abs=1e-4)  # as the script reads them


def test_eyes_stay_on_what_moves_and_let_go(pld_ir, tmp_path) -> None:  # noqa: F811
    f, s = face(), P.Scene(fps=FPS)
    bird = P.Dot(key="bird").move_to((-6, 1, 0))
    s.add(f, bird)
    pupil = P.Dot(key="pupil").move_to(f["left eye iris"].live)
    s.add(pupil)
    s.play(f.animate(run_time=.3).look_at(bird, head=0))
    s.play(bird.animate.move_to((6, 1, 0)))
    s.play(f.animate(run_time=.3).look_at(None))
    x = [place(v, "pupil")[0] for v in values(s, tmp_path, pld_ir)]
    assert x[3] < x[0] - .04 and x[12] > x[0] + .04 and x[-1] == pytest.approx(x[0], abs=1e-3)
    assert np.all(np.diff(x[3:13]) > 0)


def test_a_face_acts_alone_and_a_frame_alone_is_the_films(pld_ir, tmp_path) -> None:  # noqa: F811
    f, s = face(alive=1), P.Scene(fps=FPS)
    f.add(P.Triangle(fill_color=P.RED, fill_opacity=1, stroke_width=0).scale(.4).move_to((0, 1.5, 0)), over=1.3, loose=P.Spring(2.4, .3))
    s.add(f)
    s.play(Act(f, {.3: "happy", .8: {"angry": 1, "turn": .3, "nod": -.1}, 1.2: "calm"}))
    s.play(f.animate.shift(P.RIGHT), f.animate.set("sad"))
    whole = keys(s, tmp_path, pld_ir)
    n = len(whole)
    for k in range(0, n, 5):
        assert keys(s, tmp_path, pld_ir, "--frames", f"{k}:{k + 1}", at=Fraction(k, FPS))[0] == whole[k], k


def test_a_copy_has_a_face_of_its_own() -> None:
    f = face()
    f.set("happy")
    g = f.copy()
    g.set("sad", turn=.2)
    assert f.get_pose()["mouth", ("drawing", "grin")] == pytest.approx(1) and g.get_pose()["mouth", ("drawing", "grin")] == pytest.approx(0)
    assert f["mouth inside"].height > .3 > g["mouth inside"].height


HEAD = """<svg xmlns="http://www.w3.org/2000/svg" width="400" height="400" viewBox="0 0 400 400">
  <ellipse id="skull" cx="200" cy="200" rx="130" ry="170" fill="#eab38a"/>
  <g id="right-eye"><ellipse cx="150" cy="190" rx="26" ry="20" fill="#fff"/><circle cx="150" cy="190" r="11" fill="#336644"/></g>
  <g id="left-eye"><ellipse cx="250" cy="190" rx="26" ry="20" fill="#fff"/><circle cx="250" cy="190" r="11" fill="#336644"/></g>
  <path id="right-brow" fill="#402010" d="M115 160 Q145 135 182 150 L180 158 Q145 146 115 160 Z"/>
  <path id="left-brow" fill="#402010" d="M285 160 Q255 135 218 150 L220 158 Q255 146 285 160 Z"/>
  <path id="mouth" fill="#702020" d="M170 275 Q200 290 230 275 Q200 296 170 275 Z"/>
  <path id="hair" fill="#402010" d="M70 200 Q80 20 200 20 Q320 20 330 200 Q300 90 200 90 Q100 90 70 200 Z"/>
</svg>"""


def test_a_drawn_face_gives_its_features_their_places(tmp_path, tool) -> None:  # noqa: F811
    (tmp_path / "head.svg").write_text(HEAD)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        art = P.SVGMobject(tmp_path / "head.svg", height=4)
    at = {n: art[n].get_center() for n in ("right-eye", "left-eye", "right-brow", "mouth")}
    high = art["right-brow"].height
    f = P.Face(art["skull"], eyes={"right": art["right-eye"], "left": art["left-eye"]}, brows={"right": art["right-brow"], "left": art["left-brow"]}, mouth=art["mouth"])
    f.add(art["hair"], over=1.2, loose=P.Spring(3, .4))
    assert np.allclose(f["right eye white"].get_center(), at["right-eye"], atol=.05) and np.allclose(f["mouth"].get_center(), at["mouth"], atol=.07)
    assert np.allclose(f["left eye iris"].get_fill_color().to_rgb(), P.ManimColor("#336644").to_rgb(), atol=.01)
    assert np.allclose(f["right brow"].get_center(), at["right-brow"], atol=.03) and f["right brow"].height == pytest.approx(high, abs=.03)  # its own drawing
    f.set("angry")
    assert f["right brow"].get_center()[1] < at["right-brow"][1] - .05


def test_a_figure_has_a_face_in_its_poses(pld_ir, tmp_path) -> None:  # noqa: F811
    from .test_figure import girl

    g, s = girl(), P.Scene(fps=FPS)
    at = np.array([0, 3.9, 0])
    skull = P.Ellipse(width=1, height=1.3, fill_opacity=1, stroke_width=0)
    f = P.Face(skull, **{"eyes": {k: ((x * .5, y * .5), (w * .5, h * .5)) for k, ((x, y), (w, h)) in PLACES["eyes"].items()},
                         "brows": {k: [(x * .5, y * .5) for x, y in v] for k, v in PLACES["brows"].items()}, "mouth": [(x * .5, y * .5) for x, y in PLACES["mouth"]]},
               neck=(0, -.5), collar=(0, -.62)).shift(at)
    g.add(f, on="head")
    assert g["face"] is f and np.allclose(f["mouth"].get_center(), at + (0, -.23, 0), atol=.02)
    with pytest.raises(ValueError, match="'face' already"):
        g.add(face(), on="head")
    UP = g.pose({"face": {"happy": 1, "turn": .2}, "right shoulder": 60 * D})
    assert ("mouth", ("drawing", "grin")) in UP and ("face", ("number", "turn")) in UP
    s.add(g)
    dots = watched(s, f["mouth"])
    s.play(Act(g, {.5: UP, 1: UP | {"mouth": "oh", "head": 20 * D}}, push=0, overlap=0))
    seen = f["mouth"].get_center()[:2]
    assert g.get_pose()["mouth", ("drawing", "oh")] == pytest.approx(1) and f.get_pose()["mouth", ("drawing", "grin")] == pytest.approx(0)
    assert seen[0] > .11  # turned, and bent over with the joint
    low = min(skull.get_all_points()[:, 1]) if hasattr(skull, "get_all_points") else skull.points[:, 1].min()
    assert low == pytest.approx(3.25, abs=.03)  # the foot of the drawing stays on the chest, the head's turn over it
    out = values(s, tmp_path, pld_ir)
    assert np.allclose(place(out[-1], dots[0]), seen, atol=1e-5)
