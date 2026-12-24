"""Drawings at a distance, and the camera that travels, focuses and blurs among them (`mobject/world.py`,
`three_d/camera.py`): what an author's words come to in the frames the engine evaluates."""

from __future__ import annotations

import json
import os
import struct
import subprocess
from dataclasses import dataclass
from fractions import Fraction
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

from .wiremodel import Model

ROOT = Path(__file__).resolve().parents[4]


@pytest.fixture
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


@dataclass
class Layer:
    z: float
    blur: float
    map: np.ndarray  # from the layout to the frame
    draws: list  # each one's map in the layer

    def at(self, x=0.0, y=0.0) -> np.ndarray:
        """Where the layout's point is seen."""
        return _on(self.map, (x, y))


@dataclass
class Frame:
    world: list
    flat: list

    @property
    def z(self) -> list:
        return [x.z for x in self.world]


def _number(v) -> float:
    return struct.unpack(">f" if v.startswith("f32:") else ">d", bytes.fromhex(v[4:]))[0] if isinstance(v, str) else float(v)


def _map(x: dict) -> np.ndarray:
    return np.array([_number(v) for v in x["transform"]["m"]]) if x.get("transform") else np.array([1., 0, 0, 1, 0, 0])


def _on(m, p) -> np.ndarray:
    return np.array([m[0] * p[0] + m[2] * p[1] + m[4], m[1] * p[0] + m[3] * p[1] + m[5]])


@pytest.fixture
def frames(tmp_path, pld_ir):
    """`frames(scene, 0, 10)`: what is in the world and what is flat in each of these frames, the farthest first."""
    def of(scene, *which, at=None) -> list[Frame]:
        wire, package = tmp_path / "s.wire", tmp_path / "s.pldn"
        wire.write_bytes(scene.to_wire(at=at))
        built = subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], capture_output=True, text=True)
        assert built.returncode == 0, built.stdout + built.stderr
        out = []
        for f in which:
            got = subprocess.run([pld_ir, "snapshot", str(package), "--frame", str(f)], capture_output=True, text=True)
            assert got.returncode == 0, got.stdout + got.stderr
            frame = json.loads(got.stdout)
            flat = [_map(d) for d in frame["overlay"]["steps"][0].get("draws", [])] if frame.get("overlay") else []
            out.append(Frame([Layer(_number(x.get("z", 0)), _number(x.get("blur", 0)), _map(x["seen"][0]), [_map(d) for d in x["draws"]])
                              for x in (frame.get("world") or {}).get("layers", [])], flat))
        return out
    return of


def scene(*things):
    s = P.Scene(fps=10)
    s.add(*things)
    return s


def dot(x=0.0, y=0.0, **more):
    return P.Dot(**more).move_to((x, y, 0))


# -- what a distance does ----------------------------------------------------------------------------
def test_a_distance_changes_nothing_until_the_camera_travels(frames):
    far, near, title = dot(2, 1).at_distance(60), dot(-1, 1).at_distance(10), dot(0, 3)
    s = scene(far, near, title)
    s.play(s.camera.animate.travel(5))
    first, last = frames(s, 0, 10)
    assert first.z == [60, 10] and last.z == pytest.approx([55, 5])
    assert all(np.array_equal(x.map, [1, 0, 0, 1, 0, 0]) for x in first.world)
    assert last.world[0].map[0] == pytest.approx(60 / 55) and last.world[1].map[0] == pytest.approx(2)
    assert last.world[1].at(-1, 1) == pytest.approx([-2, 2])
    assert np.array_equal(last.flat[0], first.flat[0])


def test_a_scene_without_the_words_holds_no_camera():
    s = scene(dot())
    s.play(s.camera.frame.animate.scale(.5))
    assert "Camera" not in Model(s.to_wire()).types


@pytest.mark.parametrize("way, seen", [((0, 1), (-2, 0)), ((0, 0, 1), (0, -2)), ((5,), (0, 0))])
def test_travel_is_forward_aside_and_up_as_the_camera_looks(frames, way, seen):
    s = scene(dot().at_distance(10))
    s.play(s.camera.animate.travel(*way))
    assert frames(s, 10)[0].world[0].at() == pytest.approx(seen, abs=1e-6)


def test_travel_before_the_first_play_is_where_the_camera_starts_and_after_one_a_moment(frames):
    s = scene(dot().at_distance(30))
    s.camera.travel(4)
    s.play(P.Wait(1))
    s.camera.travel(6)
    s.play(P.Wait(1))
    early, late = frames(s, 5, 15)
    assert early.z == [30] and late.z == pytest.approx([24])  # laid out for the camera it starts with


def test_it_is_seen_at_another_moment_as_it_is_laid_out(frames):
    s = scene(dot())
    go = s.camera.animate.travel(4)
    late = dot(1).at_distance(10, seen_at=go.end)
    s.add(late)
    s.play(go)
    s.wait(1)
    first, last = frames(s, 0, 12)
    assert first.z == pytest.approx([14]) and last.z == pytest.approx([10])
    assert last.world[0].at(1) == pytest.approx([1, 0])


def test_a_camera_of_another_lens_has_the_frame_true_where_its_units_are(frames):
    s = P.Scene(fps=10, camera=P.Camera(fov=45 * P.DEGREES))
    s.add(dot(1).at_distance(12))
    s.play(s.camera.animate.travel(6))
    first, last = frames(s, 0, 10)
    assert first.world[0].at(1) == pytest.approx([1, 0]) and last.world[0].at(1) == pytest.approx([2, 0], rel=1e-6)


def test_a_line_after_a_play_moves_a_thing_from_one_way_of_standing_to_another_without_a_jump(frames):
    x = dot(2, 1)
    s = scene(x, dot(key="other"))
    camera = s.camera

    def move():
        s.play(camera.animate.travel(3), camera.frame.animate.scale(.9).shift(.2 * P.RIGHT))

    for line in (lambda: x.at_distance(30), x.make_flat, lambda: x.at_distance(50), x.fix_in_frame, x.unfix_from_frame):
        move()
        line()
    move()
    seen = []
    for f in frames(s, *range(0, 60)):
        seen.append(f.world[0].at(2, 1) if f.world else None)
    m = Model(s.to_wire())
    [entries] = [m.comp.Nodes(i) for i in range(m.comp.NodesLength()) if m.comp.Nodes(i).WorldLength()]
    assert [entries.World(k).Stands() for k in range(entries.WorldLength())] == [0, 1, 0, 2, 1]
    assert [i for i, p in enumerate(seen) if p is not None] == [*range(10, 20), *range(30, 40)]


@pytest.mark.parametrize("line", ["at_distance", "make_flat", "fix_in_frame"])
def test_the_place_at_the_line_is_the_place_before_it(frames, line):
    x, mark = dot(2, 1), P.Dot()
    s = scene(x, mark)
    if line != "at_distance":
        x.at_distance(10)
    mark.always.move_to(s.camera.project(x))  # where it is seen, by the engine's own read
    s.play(s.camera.animate.travel(3), s.camera.frame.animate.shift(P.LEFT))
    s.play(P.Wait(.2))
    getattr(x, line)(*((40,) if line == "at_distance" else ()))
    s.play(P.Wait(.2))
    before, after = frames(s, 11, 13)
    assert min(np.abs(p[4:] - before.flat[-1][4:]).max() for p in after.flat) < 1e-5


# -- nearer and farther ------------------------------------------------------------------------------
def test_a_thing_walks_nearer_by_a_play_a_line_and_a_value(frames):
    x, near = dot().at_distance(20), P.ValueTracker(10)
    s = scene(x)
    s.play(x.animate.move_to_distance(16))
    x.move_to_distance(12)
    s.play(P.Wait(1))
    x.move_to_distance(near.value)
    s.play(near.animate.set_value(5))
    got = frames(s, 0, 10, 20, 30)
    assert [f.z[0] for f in got] == pytest.approx([20, 12, 10, 5])


def test_a_distance_may_follow_a_value_from_the_start(frames):
    near = P.ValueTracker(10)
    x = dot().at_distance(near.value)
    s = scene(x)
    s.play(near.animate.set_value(5))
    first, last = frames(s, 0, 10)
    assert (first.z, last.z) == ([10], [5]) and last.world[0].map[0] == pytest.approx(2)


def test_a_copy_stands_as_the_original_does_and_then_goes_its_own_way(frames):
    x = dot(1).at_distance(10)
    s = scene(x)
    s.play(x.animate.move_to_distance(5))
    other = x.copy()
    s.play(P.FadeIn(other), run_time=.5)
    s.play(x.animate.move_to_distance(8))
    both, apart = frames(s, 13, 25)
    assert both.z == [5, 5] and np.allclose(both.world[0].map, both.world[1].map) and both.world[0].map[0] == pytest.approx(2)
    assert apart.z == [8, 5]


# -- what is one layer --------------------------------------------------------------------------------
def test_a_group_is_one_picture_and_what_is_made_about_it_or_of_it_goes_with_it(frames):
    pair = P.VGroup(P.Square(), P.Circle()).at_distance(10)
    s = scene(pair)
    s.play(P.Create(P.SurroundingRectangle(pair)))
    s.play(P.ReplacementTransform(pair[0], P.Triangle()), P.Indicate(pair[1]))
    s.play(s.camera.animate.travel(5))
    first, turning, last = frames(s, 0, 15, 30)
    assert [len(f.world) for f in (first, turning, last)] == [1, 1, 1] and not last.flat and not turning.flat
    assert len(last.world[0].draws) == 3 and last.z == pytest.approx([5])


def shutters(s) -> list:
    m = Model(s.to_wire())
    nodes = [m.comp.Nodes(i) for i in range(m.comp.NodesLength())]
    return [n.World(k).Shutter() for n in nodes for k in range(n.WorldLength())]


def test_scenery_blurs_by_the_camera_and_what_moves_by_itself_is_sharp():
    hill, fox, lamp, walker = dot().at_distance(60), dot().at_distance(20), dot().at_distance(30), dot().at_distance(25)
    s = scene(hill, fox, lamp, walker)
    s.play(s.camera.animate.travel(3), fox.animate.shift(P.RIGHT), lamp.animate.set_opacity(.5),
           walker.animate.move_to_distance(20))
    assert shutters(s) == [1, 0, 1, 0]
    s = scene(dot().at_distance(60, shutter=False), fox := dot().at_distance(20, shutter=True))
    s.play(fox.animate.shift(P.RIGHT))
    assert shutters(s) == [0, 1]


# -- the lens ------------------------------------------------------------------------------------------
def test_what_is_in_focus_is_sharp_and_stays_so_as_it_walks(frames):
    near, far = dot().at_distance(8), dot(1).at_distance(40)
    s = scene(near, far)
    s.camera.set(aperture=.2, focus=near)
    s.play(s.camera.animate.set(focus=far))
    s.play(far.animate.move_to_distance(20), s.camera.animate.travel(2))
    first, pulled, walked = frames(s, 0, 10, 20)
    assert first.world[1].blur < 1e-9 < first.world[0].blur
    assert pulled.world[0].blur < 1e-9 < pulled.world[1].blur
    assert walked.z == pytest.approx([18, 6]) and walked.world[0].blur < 1e-6 < walked.world[1].blur


def test_a_focus_is_a_distance_or_a_place_too_and_the_aperture_opens_at_a_line(frames):
    s = scene(dot().at_distance(10), dot().at_distance(40))
    s.camera.focus = 10
    s.play(P.Wait(1))
    s.camera.aperture = .4
    s.play(P.Wait(1))
    s.camera.focus = (0, 20, 0)  # 40 ahead of the camera, which stands 20 before the middle
    s.play(s.camera.animate.travel(5))
    shut, open_, at_a_place = frames(s, 5, 15, 30)
    assert [x.blur for x in shut.world] == [0, 0]
    # A far point is `aperture` wide with the focus at 20, and so twice as wide with it at 10.
    assert open_.world[0].blur == pytest.approx(.4 * 20 / 10 * 30 / 40) and open_.world[1].blur == 0
    assert at_a_place.world[0].blur == pytest.approx(0, abs=1e-6)


def test_a_shift_of_the_lens_shows_what_is_higher(frames):
    s = scene(dot().at_distance(10), dot().at_distance(40))
    s.play(s.camera.animate.set(lens_shift=(0, 1)))
    assert [x.at() for x in frames(s, 10)[0].world] == [pytest.approx([0, -1])] * 2  # near and far alike


# -- by where a thing is seen ------------------------------------------------------------------------------
def test_a_flat_thing_stays_on_a_far_one_whatever_the_camera_does(frames):
    far, mark, words = dot(1, 1).at_distance(30), P.Dot(), P.Square(.5)
    s = scene(far, mark, words)
    mark.always.move_to(s.camera.project(far))
    s.camera.label(words, at=far, side=P.UP, buff=.1)
    s.play(s.camera.animate.travel(6, aside=1), s.camera.frame.animate.scale(.5).shift(P.UP))
    for f in frames(s, 0, 5, 10):
        top = f.world[0].at(1, 1 + far.radius)
        assert f.flat[0][4:] == pytest.approx(f.world[0].at(1, 1), abs=1e-5)
        assert _on(f.flat[1], (0, 0)) == pytest.approx(top, abs=1e-5)  # the gap is in its own points


def test_a_point_of_the_world_is_seen_where_a_drawing_there_is(frames):
    """The one place where Python works out what the camera sees, beside the engine's own arithmetic."""
    d, x, y = 35, 2, 1
    drawn, by_drawing, by_point = dot(x, y).at_distance(d), P.Dot(), P.Dot()
    s = scene(drawn, by_drawing, by_point)
    by_drawing.always.move_to(s.camera.project(drawn))
    by_point.always.move_to(s.camera.project((x * d / 20, d - 20, y * d / 20)))
    s.play(s.camera.animate.travel(6, aside=1).orbit(.2, .1).set(lens_shift=(.5, .2), fov=.5),
           s.camera.frame.animate.scale(.7).shift(P.LEFT))
    for f in frames(s, 0, 4, 10):
        assert f.flat[1][4:] == pytest.approx(f.flat[0][4:], abs=1e-5)


def test_one_frame_alone_shows_what_the_film_shows(frames):
    x, y = dot(1).at_distance(12), dot(-1)
    s = scene(x, y, mark := P.Dot())
    mark.always.move_to(s.camera.project(x))
    s.camera.aperture = .2
    s.play(s.camera.animate.travel(3).set(focus=x))
    y.at_distance(30)
    s.play(s.camera.animate.travel(3), x.animate.move_to_distance(9))
    [whole], [alone] = frames(s, 15), frames(s, 15, at=Fraction(3, 2))
    assert alone.z == whole.z and [a.blur for a in alone.world] == [b.blur for b in whole.world]
    assert all(np.array_equal(a.map, b.map) for a, b in zip(alone.world, whole.world, strict=True))
    assert all(np.array_equal(a, b) for a, b in zip(alone.flat, whole.flat, strict=True))


# -- what is refused, and what to write -------------------------------------------------------------------
def flat_travels():
    s = scene(dot())
    s.play(s.camera.animate.travel(3))
    return s


def flat_opens():
    s = scene(dot())
    s.camera.aperture = .3
    return s


def within():
    x = dot().at_distance(5)
    return scene(P.VGroup(x, dot()).at_distance(9))


def follows_the_layout():
    s = scene(far := dot().at_distance(9), mark := dot(1))
    mark.always.next_to(far, P.UP)
    s.play(s.camera.animate.travel(2))
    return s


def beside_a_ball():
    return scene(P.Sphere(), dot().at_distance(9))


def moves_flat():
    s = scene(x := dot())
    s.play(x.animate.move_to_distance(4))


def moves_at_once():
    dot().at_distance(9).move_to_distance(4)


def copied_when_fixed():
    s = scene(x := dot())
    s.play(P.Wait(1))
    x.fix_in_frame()
    s.play(P.FadeIn(x.copy()))
    return s


def looks_at_it():
    s = scene(x := dot().at_distance(9))
    s.camera.look_at = x


def goes_two_ways():
    s = scene(x := dot().at_distance(9))
    s.camera.animate.travel(3).set(look_at=(0, 0, 0))


@pytest.mark.parametrize("script, says", [
    (flat_travels, r"camera\.travel\(\.\.\.\) .*`hills\.at_distance\(60\)`"), (flat_opens, r"camera\.aperture .*at_distance"),
    (within, "at one distance. Give the group one"), (follows_the_layout, r"`scene\.camera\.project\(thing\)`"),
    (beside_a_ball, "not built yet.*leave the drawing flat"), (moves_flat, r"`x\.at_distance\(20\)`"),
    (moves_at_once, r"Write x\.at_distance\(4\)"), (copied_when_fixed, r"copy\.fix_in_frame\(\)"),
    (lambda: dot().at_distance(0), "above 0"), (lambda: dot().at_distance(None), r"x\.make_flat\(\)"),
    (lambda: dot().animate.at_distance(3), r"`\.animate\.move_to_distance\(d\)`"),
    (lambda: dot().at_distance(bottom=5, top=40, distance=5), "a few strips"), (lambda: P.Sphere().at_distance(5), "3D world"),
    (looks_at_it, "focus=it"), (goes_two_ways, "one after the other")])
def test_what_cannot_be_says_what_to_write(script, says):
    with pytest.raises((DiagnosticError, NotImplementedError, ValueError, TypeError), match=says):
        got = script()
        got.to_wire()


@needs_daemon
def test_the_guides_scene_runs(measured, monkeypatch):  # noqa: F811
    text = (ROOT / "docs/authoring.md").read_text().split("## A drawn scene with depth")[1]
    ran = []
    monkeypatch.setattr(P, "run", ran.append)
    exec(compile(text.split("```python\n")[1].split("```")[0], "guide.py", "exec"), {"__name__": "guide"})
    m = Model(ran[0].to_wire())
    assert sum(bool(m.comp.Nodes(i).WorldLength()) for i in range(m.comp.NodesLength())) == 6
