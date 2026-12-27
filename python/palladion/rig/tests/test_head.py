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
from palladion.rig.expressions import EXPRESSIONS
from palladion.rig.face import BROWS
from palladion.rig.far import TurnWarning
from palladion.rig.misses import ReachWarning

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
    aside = face(view=.3).look_at((40, 0, 0), head=.1)
    assert f.width == pytest.approx(2, abs=.01) and aside.width == pytest.approx(2, abs=.1)  # what somebody looks at counts in no box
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


@pytest.mark.parametrize("shape", ["laugh", "grin", "oh", "yawn"])
def test_a_tongue_ends_where_it_meets_the_lip(shape) -> None:
    """From there to the corner of the mouth lies the dark, and no sliver of tongue."""
    f = face()
    f.set(mouth=shape)
    assert f["tongue"].get_right()[0] < .72 * f["mouth inside"].get_right()[0] and f["tongue"].get_left()[0] < .8 * f["mouth inside"].get_left()[0]


def test_its_features_are_painted_in_colours_or_gradients() -> None:
    white, iris = P.LinearGradient("#b99a86", "#f3e6d6"), P.LinearGradient("#1c0a08", "#8a4a24")
    f = face(ink={"white": white, "iris": iris, "brow": "#7a3010", "line": "#200c08"})
    assert f["right eye white"].get_fill_color() == white and f["left eye iris"].get_fill_color() == iris
    assert f["left brow"].get_fill_color() == P.ManimColor("#7a3010") and f["upper lip"].get_fill_color() == P.ManimColor("#200c08")
    assert face()["left brow"].get_fill_color() == face()["upper lip"].get_fill_color()
    s = P.Scene(fps=FPS)
    s.add(f)
    s.play(f.animate(run_time=.5).set("happy", turn=.3, blink=1))
    assert s.to_wire() and s.to_wire(at=.25)


def test_what_a_face_may_be_told_is_said_with_the_nearest_names() -> None:
    f = face()
    with pytest.raises(KeyError, match="knows no 'hapy': did you mean 'happy'"):
        f.pose("hapy")
    with pytest.raises(KeyError, match="no drawing 'ah'"):
        f.set(mouth="ah")
    with pytest.raises(TypeError, match="two numbers"):
        f.pose({"look": .3})
    for said, words in (({"trun": .3}, "did you mean 'turn'"), ({"mouht": "oh"}, "did you mean 'mouth'"), ({"visble": False}, "did you mean 'visible'"),
                        ({"opacity": .5}, "set_opacity"), ({"face": "happy"}, "set_pose")):
        for on in (f, f.animate):
            with pytest.raises(KeyError, match=words):
                on.set(turn=.1, **said)
    assert f.get_pose()["face", ("number", "turn")] == 0 and f.set(z_index=2, left_brow="up").z_index == 2
    with pytest.raises(KeyError, match="the expression 'grumpy' speaks of 'brow'.*did you mean 'brows'"):
        face(expressions={"grumpy": {"brow": "low", "mouth": "frown"}})
    with pytest.raises(KeyError, match="the expression 'grumpy'.* no drawing 'frwon': did you mean 'frown'"):
        face(expressions={"grumpy": {"mouth": "frwon"}})
    with pytest.raises(KeyError, match="'tiny' of the eyes says 'uper'.*did you mean 'upper'"):
        face(shapes={"eyes": {"tiny": {"uper": [(-1, 0), (-.5, .1), (0, .1), (.5, .1), (1, 0)], "lower": [(-.5, -.1), (0, -.1), (.5, -.1)]}}})
    with pytest.raises(KeyError, match="'flat' of the brows doesn't say its 'thick'"):
        face(shapes={"brows": {"flat": {"line": [(-1, 0), (-.5, 0), (0, 0), (.5, 0), (1, 0)]}}})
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
    assert aside[2] > .05 and eye[2] - eye[0] < .15 * (eye[-1] - eye[0])  # the eyes are there while the head has hardly begun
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


def eyes(play, tmp, pld_ir, fps: int = 20) -> tuple:  # noqa: F811
    """How far aside in its eye the iris is and how far the head has turned with it, over a script's film, and as the script reads them at its end."""
    f, s = face(), P.Scene(fps=fps)
    s.add(f)
    iris, (eye,) = f["left eye iris"], watched(s, f["left eye"])
    s.add(P.Dot(key="pupil").move_to(iris.live))
    play(f, s)
    read = iris.get_center()[0], f["left eye"].get_center()[0]
    x = np.array([(place(v, "pupil")[0], place(v, eye)[0]) for v in values(s, tmp, pld_ir)])
    assert np.allclose(read, x[-1], atol=1e-3)
    return x[:, 0] - x[:, 1] - (x[0, 0] - x[0, 1]), x[:, 1] - x[0, 1]


def test_eyes_come_back_with_the_head_and_look_again(pld_ir, tmp_path) -> None:  # noqa: F811
    def glance(f, s):
        s.play(f.animate(rate_func=P.there_and_back).look_at((6, 0, 0)))
        s.wait(.2)
        s.play(f.animate(run_time=.5).look_at((-6, 0, 0)))
        s.wait(.2)

    looks, turned = eyes(glance, tmp_path, pld_ir)
    assert looks[2] > .06 and turned[2] < .02 and turned[10] > .2  # there at once
    assert abs(looks[21]) < 1e-9 and abs(turned[21]) < 1e-9 and np.all(np.diff(looks[12:21]) <= 2e-4)  # and back as the head comes back
    assert looks[27] < -.05 and turned[-1] < -.2


def test_eyes_arrive_in_a_play_shorter_than_they_take(pld_ir, tmp_path) -> None:  # noqa: F811
    def play(seconds):
        def look(f, s):
            s.play(f.animate(run_time=seconds).look_at((6, 0, 0)))
            s.wait(.1)

        return look

    short, turned = eyes(play(.05), tmp_path, pld_ir, fps=60)
    whole, there = eyes(play(1), tmp_path, pld_ir)
    assert short[-1] == pytest.approx(whole[-1], abs=1e-6) and turned[-1] == pytest.approx(there[-1], abs=1e-6)


def test_a_head_turned_far_by_its_pose_stays_so_when_it_looks(pld_ir, tmp_path) -> None:  # noqa: F811
    def film(looks: bool):
        def play(f, s):
            f.set(turn=.8, nod=.6)
            s.wait(.3)
            if looks:
                f.look_at((40, 40, 0))
            s.wait(.2)

        f, s = face(), P.Scene(fps=FPS)
        s.add(f)
        mouth, = watched(s, f["mouth"])
        play(f, s)
        return np.array([place(v, mouth) for v in values(s, tmp_path, pld_ir)])

    still, looked = film(False), film(True)
    assert np.allclose(looked, still, atol=1e-9)
    f, far = face(), face()
    f.look_at((40, f["left eye"].get_center()[1], 0), head=1)  # by itself a gaze takes it no farther than the drawing goes
    far.set(turn=.55)
    assert np.allclose(f["mouth"].get_center(), far["mouth"].get_center(), atol=1e-9)


def haired(play, tmp, pld_ir, fps: int = 20) -> np.ndarray:  # noqa: F811
    """Where a loose tuft on a head is, over a script's film."""
    f, s = face(), P.Scene(fps=fps)
    hair = P.Triangle(fill_color=P.RED, fill_opacity=1, stroke_width=0).scale(.3).move_to((.3, 1.7, 0))
    f.add(hair, over=1.3, loose=P.Spring(2.4, .3))
    s.add(f, P.Dot(key="tuft").move_to(hair.live.get_center()))
    play(f, s)
    s.wait(1)
    return np.array([place(v, "tuft") for v in values(s, tmp, pld_ir)])


def test_loose_hair_of_a_head_that_is_mirrored(pld_ir, tmp_path) -> None:  # noqa: F811
    for flip in (lambda f: f.animate(run_time=.5).flip(), lambda f: f.animate(run_time=.5).stretch(-1, 0)):
        at = haired(lambda f, s: s.play(flip(f)), tmp_path, pld_ir)
        assert np.allclose(at[:, 1], 1.7, atol=1e-6) and at[-1, 0] == pytest.approx(-.3)
    over = haired(lambda f, s: s.play(f.animate(run_time=.5).flip(P.RIGHT)), tmp_path, pld_ir)
    assert np.abs(np.diff(over[:, 1])).max() < 1 and over[-1, 1] < -1

    def turned(by: float, mirrored: bool = False):
        def play(f, s):
            if mirrored:
                f.flip(about_point=P.ORIGIN)
            s.play(P.Rotate(f, by, about_point=P.ORIGIN), run_time=.5)

        return haired(play, tmp_path, pld_ir)

    assert np.allclose(turned(.8, mirrored=True) * (-1, 1), turned(-.8), atol=1e-9)


def test_loose_hair_comes_after_a_tilt_and_the_chin_goes_down_along_it(pld_ir, tmp_path) -> None:  # noqa: F811
    at = haired(lambda f, s: s.play(f.animate(run_time=.3).set(tilt=.5)), tmp_path, pld_ir)
    neck = (0, -.74 * 1.3)
    angle = np.arctan2(*(at - neck).T[::-1])
    angle -= angle[0]
    assert angle[4] < .7 * angle[-1] and angle.max() > angle[-1] + .05 and angle[-1] == pytest.approx(.47, abs=.02)
    f = face()
    f.set("laughing")
    low = f["chin"].get_center() - f["mouth"].get_center()
    f.set(tilt=.5)
    assert np.allclose(f["chin"].get_center() - f["mouth"].get_center(), P.rotate_vector(low, .5), atol=1e-9)
    chin = P.Dot(radius=.02).move_to((0, -.88 * 1.3, 0))  # and so does what is drawn there
    f = face()
    f.add(chin)
    f.set("laughing")
    open_ = chin.get_center() - (*neck, 0)
    f.set(tilt=.5)
    assert np.allclose(chin.get_center() - (*neck, 0), P.rotate_vector(open_, .5), atol=1e-3)


def test_a_face_goes_by_values(pld_ir, tmp_path) -> None:  # noqa: F811
    t = P.ValueTracker(0)
    for said in ({"mouth": {"oh": t.value}}, {"expression": {"surprised": t.value}}):
        f, s = face().set(**said, turn=.3 * t.value), P.Scene(fps=FPS)
        s.add(f)
        mouth, = watched(s, f["mouth"])
        s.add(P.Dot(key="top").move_to(f["mouth inside"].live.get_top()))
        s.wait(.1)
        s.play(t.animate(run_time=.4, rate_func=P.linear).set_value(1))
        assert f.get_pose()["mouth", ("drawing", "oh")] == pytest.approx(1) and f.get_pose()["face", ("number", "turn")] == pytest.approx(.3)
        high = f["mouth inside"].get_top()[1]
        s.wait(.1)
        out = values(s, tmp_path, pld_ir)
        up = np.array([place(v, "top")[1] for v in out])
        assert np.all(np.diff(up[1:6]) > 0) and up[-1] == pytest.approx(high, abs=1e-6) and place(out[-1], mouth)[0] > .1
    with pytest.raises(TypeError, match="plain numbers"):
        face().pose({"mouth": {"oh": t.value}})
    with pytest.raises(TypeError, match="a value that it follows"):
        face().set(mouth={"oh": t})


def test_an_updater_of_a_face_says_what_to_write() -> None:
    dot = P.Dot()
    for update in (lambda m: m.look_at(dot), lambda m, dt: m.set("happy")):
        f, s = face(), P.Scene(fps=FPS)
        s.add(f)
        f.add_updater(update)
        s.wait(.3)
        with pytest.raises(NotImplementedError, match=r"face\.look_at\(dot\)"):
            s.to_wire()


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


@pytest.mark.parametrize("arched", [0, .05, .08])
def test_a_drawn_brow_keeps_its_own_thickness_in_every_expression(arched) -> None:
    """As thick along its length as it was drawn, whatever its line does, but where two shapes of it are mixed that turn it far."""
    x = np.linspace(-1, 1, 9)
    line = lambda y: [(.38 + .25 * a, .42 + arched * (1 - a * a) + y, 0) for a in x]  # noqa: E731
    drawn = P.VMobject(fill_color="#402010", fill_opacity=1, stroke_width=0).set_points_as_corners([*line(-.04), *line(.04)[::-1], line(-.04)[0]])
    f = face(brows={"left": drawn, "right": drawn.copy().flip(about_point=P.ORIGIN)})

    def thick(n: str) -> np.ndarray:
        """Across the brow at places of its length, of its outline as it was drawn: the lower side first, then back along the upper one."""
        p = f[n].points[::4, :2]
        return np.linalg.norm(p[2:7] - p[11:16][::-1], axis=1)

    for n in ("left brow", "right brow"):
        f.set("calm")
        assert np.allclose(thick(n), .08, atol=.004)
        for b in BROWS:
            f.set("calm", brows=b)
            assert np.all(abs(thick(n) / .08 - 1) < .15), (b, thick(n))
        for e in EXPRESSIONS:
            f.set(e)
            assert thick(n).min() > .06 and thick(n).max() < .1, (e, thick(n))


def test_a_brow_drawn_as_a_line_stays_a_line(tmp_path, tool) -> None:  # noqa: F811
    brow = {s: P.VMobject(stroke_color="#402010", stroke_width=7, cap_style="round").set_points_smoothly([(x, y, 0) for x, y in at[::k]])
            for (s, at), k in zip(PLACES["brows"].items(), (1, -1))}
    f = face(brows=brow)
    line = f["right brow"]
    assert line.get_fill_opacity() == 0 and line.get_stroke_width() == pytest.approx(7) and line.cap_style == P.CapStyleType.ROUND
    assert line.get_stroke_color().to_hex() == "#402010" and np.allclose(line.get_center(), brow["right"].get_center(), atol=.02)
    at = line.get_center()[1]
    assert f.set("angry") is f and line.get_center()[1] < at - .03
    line = '<path id="{}-brow" fill="none" stroke="#402010" stroke-width="10" d="M{} 160 Q{} 135 {} 150"/>'
    (tmp_path / "head.svg").write_text(HEAD.replace("</svg>", "").replace('id="right-brow"', 'id="a"').replace('id="left-brow"', 'id="b"') +
                                       line.format("right", 115, 145, 182) + line.format("left", 285, 255, 218) + "</svg>")
    art = P.SVGMobject(tmp_path / "head.svg", height=4)
    wide = art["right-brow"].get_stroke_width()
    art.scale(2)  # as wide as it is seen: a picture's lines grow with it
    f = P.Face(art["skull"], eyes={s: art[f"{s}-eye"] for s in ("right", "left")}, brows={s: art[f"{s}-brow"] for s in ("right", "left")}, mouth=art["mouth"])
    assert f["left brow"].get_stroke_width() == pytest.approx(2 * wide) and f["left brow"].get_fill_opacity() == 0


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
    drawn = skull.get_center()
    g.set_pose({"head": -20 * D})  # read at once after a line about the figure, the head's foot is where that has it
    at_once = skull.get_center()
    g["head"].get_center()
    assert np.allclose(skull.get_center(), at_once) and not np.allclose(at_once, drawn, atol=1e-3)
    g.set_pose({"head": 0})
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


def test_a_head_of_one_drawing_goes_no_farther_than_that_holds(pld_ir, tmp_path) -> None:  # noqa: F811
    """What is asked beyond it is taken as far as there and said, in a line, in an act and on a figure; a value that it follows stops there without a word."""
    hair = lambda: P.Ellipse(width=2.3, height=1.4, color="#432", fill_opacity=1, stroke_width=0).shift((0, .5, 0))  # noqa: E731
    made = lambda: face(view=.5).add(hair(), over=1.2)  # noqa: E731
    (least, most), (down, up) = (f := made())._goes_to()
    assert -.1 < least < .3 and .7 < most < 1.3 and -.7 < down < -.3 and .3 < up < .7
    skull = lambda f: f._skin[0].get_all_points()  # noqa: E731
    with pytest.warns(TurnWarning, match=rf"'turn' to -0\.30 stops at {least:.2f}.*goes from {least:.2f} to {most:.2f}.*count from the front.*drawn at 0\.50") as told:
        f.set(turn=-.3)
    assert len(told) == 1 and told[0].filename == __file__ and isinstance(told[0].message, ReachWarning)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        g = made().set(turn=least)
        made().set(turn=.9 * most, nod=.9 * up)
    assert np.allclose(skull(f), skull(g), atol=1e-6) and np.isclose(f.get_pose()["face", ("number", "turn")], least)
    with pytest.warns(TurnWarning, match="'turn' to 2.00 stops at .*; 'nod' to -1.50 stops at"):
        Act(h := made(), {.2: {"turn": 2.0}, .4: {"turn": .6, "nod": -1.5}})
        act = Act(h, {.3: {"turn": 2.0}})
    follows, t = made(), P.ValueTracker(.5)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        follows.set(turn=t.value)
    s = P.Scene(fps=10)
    s.add(h, follows)
    for v, name in ((h, "acts"), (follows, "follows"), (g.set(turn=most), "most")):
        v._skin[0].node.key = name
        s.add(v)
    s.play(act, t.animate(run_time=.3).set_value(3.0))
    s.wait(1)
    frames = values(s, tmp_path, pld_ir)
    points = lambda f, k: np.array([float.fromhex(v) for v in f[k]["geometry"]["points"]])  # noqa: E731
    assert np.allclose(points(frames[-1], "follows"), points(frames[-1], "most"), atol=1e-6)
    assert np.allclose(points(frames[-1], "acts"), points(frames[-1], "most"), atol=1e-6)
    figure = P.Rig(joints={"hips": (0, -2), "neck": (0, -1.2), "head": (0, 0)}, chains={"back": "hips neck head"}, key="ana").add(made(), on="head", name="face")
    with pytest.warns(TurnWarning, match="the head of <Rig"):
        figure.set_pose({"face": {"turn": -2}})


def test_a_head_of_several_drawings_goes_as_far_as_its_last() -> None:
    front, quarter = face(), face(view=.6)
    h = P.Head(front, quarter)
    (_, most), _ = h._goes_to()
    assert most == quarter._goes_to()[0][1] and h._goes_to()[0][0] == pytest.approx(-most)  # the other way round it is the mirror picture
