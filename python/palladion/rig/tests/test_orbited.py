"""Heads and figures that stand in the world (`at_distance`) while the camera goes round them."""

from __future__ import annotations

import math
import struct

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.head import Acting

from .evaluation import build, frames_by_id, nodes
from .test_figure import place, values
from .test_head import face
from .test_heads_on_bodies import figure
from .test_stances import sitter
from .test_turnaround import view


def lined(yaw: float) -> P.Face:
    return view(yaw, P.Ellipse(width=2.1, height=2.7, fill_color="#eab38a", fill_opacity=1, stroke_width=4))


def on_shoulders() -> P.Head:
    body = P.Polygon((-1, -2.6, 0), (1, -2.6, 0), (.3, -1, 0), (-.3, -1, 0), fill_color="#205060", fill_opacity=1, stroke_width=0)
    return P.Head(lined(0), lined(.6), view(1.57), body=body, collar=(0, -1.6)).set(turn=0)


SUBJECTS = {"a face": face, "a head": lambda: P.Head(view(0), view(.8)).set(turn=.2), "a head on shoulders": on_shoulders, "a figure": lambda: figure(None)[0],
            "a figure in stances": lambda: sitter("sit")}


def film(s: P.Scene, tmp, pld_ir) -> tuple[list, int]:  # noqa: F811
    """The nodes of the package that stand in the world, and how many frames the engine evaluates."""
    package = build(s.to_wire(), tmp, pld_ir)
    return [n for n in nodes(package, pld_ir) if n.get("world")], sum(1 for _ in frames_by_id(package, pld_ir))


@pytest.mark.parametrize("held", ["alone", "in a group", "in a layer"])
@pytest.mark.parametrize("kind", SUBJECTS)
def test_the_camera_goes_round_whatever_is_drawn(kind, held, pld_ir, tmp_path) -> None:  # noqa: F811
    """It stands in the world by its middle as the film begins, whatever it does then."""
    h, s = SUBJECTS[kind]().move_to((1.5, .5, 0)), P.Scene(fps=10)
    stands = {"alone": lambda: h, "in a group": lambda: P.VGroup(h, P.Dot((1.5, .5, 0))), "in a layer": lambda: P.Layer(h)}[held]()
    s.add(stands.at_distance(20), P.Square(key="flat").to_corner(P.UL))
    if isinstance(h, P.Head):
        s.play(h.animate(run_time=.2).set("happy", turn=.5))
    s.play(s.camera.animate(run_time=.3).orbit(1.0))
    s.play(h.animate(run_time=.2).shift((.5, 0, 0)))
    (node,), frames = film(s, tmp_path, pld_ir)
    x, y = (struct.unpack(">d", bytes.fromhex(node["world"][0]["anchor"][k][4:]))[0] for k in "xy")
    assert math.hypot(x - 1.5, y - .5) < .01 and frames > 4


def test_a_figure_lies_flat_beside_what_stands_in_the_world(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=10)
    s.add(P.Square().at_distance(40), sitter("sit"), figure()[0])
    s.play(s.camera.animate(run_time=.2).orbit(.5))
    assert len(film(s, tmp_path, pld_ir)[0]) == 1


@pytest.mark.parametrize("turn", [0, .3, .6, 1.2, 1.57, -.6])
def test_what_follows_a_head_finds_it_where_it_is_seen(turn, pld_ir, tmp_path) -> None:  # noqa: F811
    """Its box as the engine has it, its unseen views in it: a caption beside it, a camera that looks at it."""
    h, s = on_shoulders().set(turn=turn), P.Scene(fps=10)
    s.add(h, *(P.Dot(key=k).move_to(p) for k, p in (("low", h.live.get_corner(P.DL)), ("high", h.live.get_corner(P.UR)))))
    s.wait(.1)
    low, high = (place(values(s, tmp_path, pld_ir)[0], k) for k in ("low", "high"))
    assert -1.4 < low[0] < -.9 and .9 < high[0] < 1.4 and high[1] - low[1] < 4.1


def test_a_look_goes_as_far_as_it_is_at_its_line(monkeypatch) -> None:
    """And no less when the package is written, by what the plays after it have the head do."""
    ways, goes = [], Acting._goes
    monkeypatch.setattr(Acting, "_goes", lambda self, *a, **k: ways.append(goes(self, *a, **k)) or ways[-1])
    f, s = face(), P.Scene(fps=10)
    s.add(f)
    s.play(f.animate(run_time=.3).look_at((6, 0, 0)))
    s.play(f.animate(run_time=.3).look_at((-6, 0, 0)))
    s.play(f.animate(run_time=.3).look_at(None))
    said = len(ways)
    s.to_wire()
    assert len(ways) == said >= 3


# -- the side that the camera has come to -------------------------------------------------------
D = P.DEGREES
SEEN = "right eye", "mouth", "chin"


def all_round(**kw) -> P.Head:
    return P.Head(*(lined(y) for y in (0, .8)), *(view(y) for y in (1.57, 2.35, 3.14)), **kw).set(turn=0)


def followed(h) -> P.VGroup:
    """It with dots on places of its face, one picture."""
    return P.VGroup(h, *(P.Dot(key=n).move_to(h[n].live) for n in SEEN))


def seen(s: P.Scene, tmp, pld_ir) -> np.ndarray:  # noqa: F811
    """Where they are in the picture's own coordinates: frames x places x 2."""
    return np.array([[place(f, n) for n in SEEN] for f in values(s, tmp, pld_ir)])


def still(tmp, pld_ir, make=all_round, **pose) -> np.ndarray:  # noqa: F811
    s = P.Scene(fps=10)
    s.add(followed(make().set(**pose)))
    s.wait(.1)
    return seen(s, tmp, pld_ir)[0]


@pytest.mark.parametrize("by", [.5, 1.3, -2.4, 3.0, 5.5])
def test_a_camera_that_goes_round_sees_the_side_it_comes_to(by, pld_ir, tmp_path) -> None:  # noqa: F811
    """As if the head had turned as far the other way before one that stands still."""
    s = P.Scene(fps=10)
    s.add(followed(all_round()).at_distance(20))
    s.play(s.camera.animate(run_time=.5).orbit(by))
    out = seen(s, tmp_path, pld_ir)
    assert np.allclose(out[0], still(tmp_path, pld_ir), atol=1e-9)
    assert np.allclose(out[-1], still(tmp_path, pld_ir, turn=-by), atol=1e-6)


@pytest.mark.parametrize("laid", ["as the film opens", "at a line"])
def test_a_line_of_the_script_reads_it_from_where_the_camera_is_by_then(laid, pld_ir, tmp_path) -> None:  # noqa: F811
    """It read the places of a head that nobody had gone round."""
    h, s = all_round(), P.Scene(fps=10)
    s.add(g := followed(h).shift((1, .5, 0)))
    if laid == "at a line":
        s.play(s.camera.animate(run_time=.2).orbit(.4))
    g.at_distance(30)
    s.play(s.camera.animate(run_time=.2).travel(3), h.animate(run_time=.2).set("happy", turn=.3))
    s.play(s.camera.animate(run_time=.2).orbit(.9, .2))
    read, wide = np.array([h[n].get_center()[:2] for n in SEEN]), h.width
    assert np.allclose(read, seen(s, tmp_path, pld_ir)[-1], atol=1e-6)
    assert 1.9 < wide < 2.4


def test_a_camera_that_goes_by_a_value_is_read_where_that_is_and_the_film_stays_as_it_was(pld_ir, tmp_path) -> None:  # noqa: F811
    """What a line has read is gone from the head as the scene is handed over."""
    def film(read: bool):
        h, v, s = all_round(), P.ValueTracker(0), P.Scene(fps=10)
        s.camera.azimuth = s.camera.azimuth + v.value
        s.add(followed(h).at_distance(20))
        s.play(v.animate(run_time=.2).set_value(.9))
        was = h["mouth"].get_center()[0] if read else None
        s.play(h.animate(run_time=.2).look_at((6, 1, 0), head=.8))
        return was, seen(s, tmp_path, pld_ir)

    (was, one), (_, other) = film(True), film(False)
    assert abs(was - one[2, 1, 0]) < 1e-6 and was < -.5 and np.array_equal(one, other)


def test_it_goes_on_turning_and_acting_by_itself(pld_ir, tmp_path) -> None:  # noqa: F811
    h, s = all_round(), P.Scene(fps=10)
    s.add(followed(h).at_distance(20))
    s.play(s.camera.animate(run_time=.5).orbit(.9), h.animate(run_time=.5).set("happy", turn=.6, nod=.1))
    assert np.allclose(seen(s, tmp_path, pld_ir)[-1], still(tmp_path, pld_ir, expression="happy", turn=-.3, nod=.1), atol=1e-6)


MOVES = {"turns where it stands": lambda c: c.animate(run_time=.4).set(look_at=(6, 0, 0)), "goes in by its frame": lambda c: c.frame.animate(run_time=.4).scale(.5).shift((2, 0, 0))}


@pytest.mark.parametrize("how", MOVES)
def test_a_camera_that_stays_where_it_is_sees_no_other_side(how, pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=10, camera=P.Camera(at=(0, -20, 0), look_at=(0, 0, 0)))
    s.add(followed(all_round()).at_distance(20))
    s.play(MOVES[how](s.camera))
    assert np.allclose(seen(s, tmp_path, pld_ir), still(tmp_path, pld_ir), atol=1e-9)


def test_from_above_it_is_as_if_it_nodded_and_no_farther_than_it_is_drawn(pld_ir, tmp_path) -> None:  # noqa: F811
    s = P.Scene(fps=10)
    s.add(followed(all_round()).at_distance(20))
    s.play(s.camera.animate(run_time=.3).orbit(0, .1))
    s.play(s.camera.animate(run_time=.3).orbit(0, 1.1))
    out, down = seen(s, tmp_path, pld_ir), lambda a: still(tmp_path, pld_ir, nod=-a)  # noqa: E731
    assert np.allclose(out[3], down(.35 * math.tanh(.1 / .35)), atol=1e-6)
    assert np.allclose(out[-1], down(.35 * math.tanh(1.2 / .35)), atol=1e-6)


def test_it_is_laid_out_at_a_line_and_made_flat_and_laid_out_again(pld_ir, tmp_path) -> None:  # noqa: F811
    """From each line on the camera counts from where it is there, and what the head has shown it goes on showing."""
    s, h = P.Scene(fps=10), all_round()
    whole = followed(h)
    s.play(s.camera.animate(run_time=.3).orbit(.7))
    s.add(whole.at_distance(20))
    s.play(s.camera.animate(run_time=.3).orbit(1.0))  # to frame 6
    whole.at_distance(None)
    s.play(s.camera.animate(run_time=.3).orbit(-.5))  # to frame 9
    whole.at_distance(20)
    s.play(s.camera.animate(run_time=.3).orbit(-.6))
    s.wait(.1)
    out = seen(s, tmp_path, pld_ir)
    for k, turn in ((3, 0), (6, -1.0), (9, -1.0), (-1, -.4)):
        assert np.allclose(out[k], still(tmp_path, pld_ir, turn=turn), atol=1e-6), k


def test_it_goes_no_farther_than_it_is_drawn_and_on_to_the_other_side_behind(pld_ir, tmp_path) -> None:  # noqa: F811
    """Drawn from before alone: there is no picture of the back of it, and no jump as the camera passes there."""
    few, s = lambda: P.Head(lined(0), lined(.8)).set(turn=0), P.Scene(fps=30)
    s.add(followed(few()).at_distance(20))
    s.play(s.camera.animate(run_time=2, rate_func=P.linear).orbit(2 * math.pi))
    out, (least, most) = seen(s, tmp_path, pld_ir), few()._round_by[0]
    assert -1.3 < least < -.8 and .8 < most < 1.3
    assert np.allclose(out[20], still(tmp_path, pld_ir, few, turn=least), atol=1e-6) and np.allclose(out[40], still(tmp_path, pld_ir, few, turn=most), atol=1e-6)
    assert np.abs(np.diff(out[:, 1], axis=0)).max() < .25 and np.allclose(out[-1], out[0], atol=1e-6)


def test_a_head_on_a_figure_stays_as_that_is_drawn(pld_ir, tmp_path) -> None:  # noqa: F811
    g, s = figure()[:1], P.Scene(fps=10)
    s.add(g[0].at_distance(20))
    s.play(s.camera.animate(run_time=.3).orbit(1.0))
    s.to_wire()
    assert all(h._seen_from is None for h in g[0].get_family() if isinstance(h, P.Head))


def lamps(s: P.Scene, tmp, pld_ir) -> list[np.ndarray]:  # noqa: F811
    """The lamps as each drawing of a head has them that is turned out of its plane: of each, where it is at each frame."""
    s.to_wire()
    package = build(s.to_wire(), tmp, pld_ir)
    its = [str(n["id"]) for n in nodes(package, pld_ir) if n["type_name"] == "FormLamp"]
    positions = {i: [] for i in its}
    for f in frames_by_id(package, pld_ir):
        for i in its:
            positions[i].append([float.fromhex(v) for v in f[i]["properties"]["translation"]])
    return [np.array(positions[i]) for i in its]


def test_the_light_stays_in_the_world(pld_ir, tmp_path) -> None:  # noqa: F811
    """The camera goes round and the same side of the face is lit; on the body, which is one drawing, the light goes round."""
    body = P.Polygon((-1, -2.6, 0), (1, -2.6, 0), (.3, -1, 0), (-.3, -1, 0), fill_color="#205060", fill_opacity=1, stroke_width=0)
    h, s = all_round(body=body, collar=(0, -1.6)), P.Scene(fps=10)
    h.set_light(P.Lamp(direction=(-.8, 0, .6)))
    s.add(h.at_distance(20))
    s.play(s.camera.animate(run_time=.4).orbit(-90 * D))
    got = [g for g in lamps(s, tmp_path, pld_ir) if len(g) and abs(g[0]).max() > 0]
    there = [g for g in got if np.ptp(g, axis=0).max() < 1e-6]
    (goes,) = [g for g in got if np.ptp(g, axis=0).max() >= 1e-6]
    assert len(there) >= len(h.views) and np.allclose(goes[0], (-.8, 0, .6), atol=1e-6) and np.allclose(goes[-1], (.6, 0, .8), atol=1e-6)


# -- a body from behind ---------------------------------------------------------------------------
def test_the_views_from_behind_stand_on_the_body_from_behind(pld_ir, tmp_path) -> None:  # noqa: F811
    coat = lambda c: P.Polygon((-1, -2.6, 0), (1, -2.6, 0), (.3, -1, 0), (-.3, -1, 0), fill_color=c, fill_opacity=1, stroke_width=0)  # noqa: E731
    h = all_round(body=coat("#205060"), back=coat("#103040"), collar=(0, -1.6))
    sides = {s.at: [p._bent.how[1] for p in s.view.get_family() if getattr(p, "_bent", None) is not None and p._bent.how[0] == "body"] for s in h._sides}
    assert all(set(them) == ({"back"} if abs(at) > 2 else {None}) for at, them in sides.items())
    s = P.Scene(fps=10)
    s.add(h.at_distance(20))
    s.play(s.camera.animate(run_time=.3).orbit(2.6))
    s.to_wire()
    with pytest.raises(ValueError, match="drawn from behind"):
        all_round(back=coat("#103040"))
