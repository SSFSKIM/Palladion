"""Heads and figures that stand in the world (`at_distance`) while the camera goes round them."""

from __future__ import annotations

import json
import math
import struct
import subprocess

import pytest

import palladion as P
from palladion.core.tests.test_order_and_skew import pld_ir  # noqa: F401  (a fixture)
from palladion.rig.head import Acting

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


def film(s: P.Scene, tmp, pld_ir) -> tuple[list, list]:  # noqa: F811
    """The nodes of the package that stand in the world, and what the engine makes of all at each frame, by their ids."""
    (tmp / "s.wire").write_bytes(s.to_wire())
    run = lambda *a: subprocess.run([pld_ir, *a], capture_output=True, text=True, check=True).stdout  # noqa: E731
    run("build", str(tmp / "s.wire"), "-o", str(tmp / "s.pldn"))
    nodes = json.loads(run("dump", str(tmp / "s.pldn")))["composition"]["nodes"]
    return [n for n in nodes if n.get("world")], [json.loads(line)["nodes"] for line in run("evaluate", str(tmp / "s.pldn")).splitlines()]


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
    assert math.hypot(x - 1.5, y - .5) < .01 and len(frames) > 4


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
