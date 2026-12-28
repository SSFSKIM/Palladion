"""Drawings at a distance, and the camera that travels, focuses and blurs among them (`mobject/world.py`,
`three_d/camera.py`): what an author's words come to in the frames the engine evaluates."""

from __future__ import annotations

import json
import math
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
from palladion.mobject.world import BehindCameraWarning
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
    reds: list  # how red the paint of each is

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
            out.append(Frame([Layer(_number(x.get("z", 0)), _number(x.get("blur", 0)), _map(x["seen"][0]), [_map(d) for d in x["draws"]],
                                    [_number(d["paint"]["value"]["color"]["x"]) if d["paint"]["type"] == "SolidPaint" else 0 for d in x["draws"]])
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


@pytest.mark.parametrize("words", [{"delay": .2}, {"loop": .3}, {"frames_held": 2}])
def test_what_keeps_time_of_its_own_stands_where_the_films_camera_sees_it(frames, words):
    """What the layer shows is of its own time; how the camera sees it is of the frame."""
    def film(**words):
        s = P.Scene(fps=10)
        s.add(P.Layer(dot().shift(P.RIGHT * P.expr.time()), **words).at_distance(10))
        s.play(s.camera.animate.travel(5, 1), rate_func=P.linear)
        return s

    timed, plain = film(**words), film()
    own = {"delay": lambda t: t - .2, "loop": lambda t: t % .3, "frames_held": lambda t: t // .2 * .2}[next(iter(words))]
    for f, got, was in zip((0, 3, 7), frames(timed, 0, 3, 7), frames(plain, 0, 3, 7), strict=True):
        assert got.z == was.z and got.world[0].map == pytest.approx(was.world[0].map)
        assert got.world[0].draws[0][4] == pytest.approx(own(f / 10 + 1e-9), abs=1e-6)
        alone, = frames(timed, f, at=Fraction(f, 10))
        assert alone.z == got.z and alone.world[0].map == pytest.approx(got.world[0].map) and alone.world[0].draws[0] == pytest.approx(got.world[0].draws[0])


def test_what_follows_a_place_on_the_screen_from_a_late_layer_has_it_late(frames):
    def film(**words):
        s = P.Scene(fps=10)
        post = dot(2, 1).at_distance(10)
        s.add(post, P.Layer(dot().move_to(s.camera.project(post)), **words))
        s.play(s.camera.animate.travel(5), rate_func=P.linear)
        return s

    late, plain = film(delay=.2), film()
    for got, was in zip(frames(late, 2, 5, 9), frames(plain, 0, 3, 7), strict=True):
        assert got.flat[0] == pytest.approx(was.flat[0])
    assert frames(late, 5, at=Fraction(5, 10))[0].flat[0] == pytest.approx(frames(late, 5)[0].flat[0])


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
    s = scene(x, dot(key="other"), dot(key="hill").at_distance(50))
    camera = s.camera

    def move():
        s.play(camera.animate.travel(3), camera.frame.animate.scale(.9).shift(.2 * P.RIGHT))

    for line in (lambda: x.at_distance(30), lambda: x.at_distance(None), lambda: x.at_distance(50), x.fix_in_frame, x.unfix_from_frame):
        move()
        line()
    move()
    seen = []
    for f in frames(s, *range(0, 60)):
        seen.append(f.world[-1].at(2, 1) if len(f.world) > 1 else None)
        if len(seen) > 30 and seen[-1] is not None:
            assert f.world[1].z == pytest.approx(f.world[0].z, abs=1e-4)  # 50 is 50, whenever it is said
    m = Model(s.to_wire())
    [entries] = [n for i in range(m.comp.NodesLength()) if (n := m.comp.Nodes(i)).WorldLength() > 1]
    assert [entries.World(k).Stands() for k in range(entries.WorldLength())] == [0, 1, 0, 2, 1]
    assert [i for i, p in enumerate(seen) if p is not None] == [*range(10, 20), *range(30, 40)]


@pytest.mark.parametrize("line", ["at_distance", "at_none", "fix_in_frame"])
def test_the_place_at_the_line_is_the_place_before_it(frames, line):
    x, mark = dot(2, 1), P.Dot()
    s = scene(x, mark)
    if line != "at_distance":
        x.at_distance(10)
    mark.always.move_to(s.camera.project(x))  # where it is seen, by the engine's own read
    s.play(s.camera.animate.travel(3), s.camera.frame.animate.shift(P.LEFT))
    s.play(P.Wait(.2))
    {"at_distance": lambda: x.at_distance(40), "at_none": lambda: x.at_distance(None), "fix_in_frame": x.fix_in_frame}[line]()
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


@pytest.mark.parametrize("copies", [1, 2, 3])
def test_a_copy_of_a_copy_keeps_the_distance_it_was_laid_out_at(frames, copies):
    x = dot(1).at_distance(10)
    s = scene(x)
    s.play(x.animate.move_to_distance(5))
    y = x
    for _ in range(copies):
        y = y.copy()
    s.add(y)
    s.play(P.Wait(1))
    f, = frames(s, 15)
    assert f.z == pytest.approx([5, 5]) and [m.map[0] for m in f.world] == pytest.approx([2, 2])


def test_a_copy_of_what_never_moved_grows_as_it_is_brought_nearer(frames):
    x = dot(1).at_distance(10)
    s = scene(x)
    s.play(P.Wait(1))
    near, nearer = x.copy(), x.copy().copy()
    near.move_to_distance(4)
    nearer.move_to_distance(2)
    s.add(near, nearer)
    s.play(P.Wait(1))
    f, = frames(s, 15)
    assert f.z == pytest.approx([10, 4, 2]) and [m.map[0] for m in f.world] == pytest.approx([1, 2.5, 5])


@pytest.mark.parametrize("before", [True, False])
def test_a_copy_of_a_part_stands_as_the_whole_does_and_is_a_part_again_in_it(frames, before):
    pair = P.VGroup(dot(1), dot(-1)).at_distance(10)
    s = scene(pair)
    if before:
        alone = pair[0].copy()
        s.add(alone, P.VGroup(pair[1].copy(), dot()).at_distance(30))
    s.play(pair.animate.move_to_distance(5))
    if not before:
        alone = pair[0].copy()
        s.add(alone)
    s.play(P.Wait(1))
    f, = frames(s, 15)
    assert f.z == pytest.approx([30, 10, 5] if before else [5, 5])
    assert [m.map[0] for m in f.world] == pytest.approx([1, 1, 2] if before else [2, 2])


def test_a_distance_is_counted_from_where_the_camera_first_stood_whenever_it_is_said(frames):
    here, later = dot(1).at_distance(24), dot(2)
    s = scene(here, later)
    s.play(s.camera.animate.travel(3), s.camera.frame.animate.scale(.8))  # which comes 4 nearer
    s.camera.travel(1)
    s.play(P.Wait(1))
    later.at_distance(24)
    new = dot(-1).at_distance(12)
    s.add(new)
    s.play(new.animate.move_to_distance(10))
    first, last = frames(s, 20, 30)
    assert first.z == pytest.approx([16, 16, 4], abs=1e-3) and last.z == pytest.approx([16, 16, 2], abs=1e-3)
    # What is new is laid out for the camera there, and what was there is where it was seen.
    assert first.world[-1].at(-1) == pytest.approx([-1 / .8, 0]) and last.world[-1].map[0] == pytest.approx(2 / .8)


def test_however_the_camera_came_there_a_distance_is_the_same(frames):
    s = scene(dot().at_distance(30))
    s.camera.travel(2)
    move = s.camera.animate.set(look_at=(1, 5, 0))
    s.play(move)
    s.play(s.camera.animate.set(distance=17))
    s.play(s.camera.animate(run_time=1, rate_func=P.there_and_back).travel(9))
    s.add(dot().at_distance(30))
    s.play(P.Wait(1))
    f, = frames(s, 35)
    assert f.z == pytest.approx([30 - 3 - 3] * 2)


def test_what_goes_behind_the_camera_by_its_number_is_told(frames):
    s = scene(x := dot().at_distance(24))
    s.play(s.camera.animate.travel(8))
    with pytest.warns(BehindCameraWarning, match=r"move_to_distance\(5\).* 8 units forward"):
        s.play(x.animate.move_to_distance(5))
    with pytest.raises(ValueError, match=r"at_distance\(6\).* 8 units forward"):
        dot().at_distance(6)


def test_a_group_is_made_flat_with_all_that_is_in_it(frames):
    trees = P.VGroup(dot(1).at_distance(9), P.VGroup(dot(2).at_distance(12), dot(3)))
    s = scene(trees, dot().at_distance(50))
    trees.at_distance(None)
    s.play(s.camera.animate.travel(3))
    assert frames(s, 10)[0].z == pytest.approx([47])

    trees = P.VGroup(dot(1).at_distance(9), dot(2).at_distance(12))
    s = scene(trees, dot().at_distance(50))
    s.play(s.camera.animate.travel(3))
    trees.at_distance(None)
    s.play(s.camera.animate.travel(3))
    after, = frames(s, 15)
    assert len(after.world) == 1
    assert [_on(m, (at, 0))[0] for m, at in zip(after.flat, (1, 2), strict=True)] == pytest.approx([1 * 9 / 6, 2 * 12 / 9])  # where they were seen


def test_a_thing_leaves_the_world_amid_a_play_too(frames):
    s = scene(x := dot(1).at_distance(9))
    s.play(P.Sequential(P.Wait(.5), P.Do(x.at_distance, None), P.Wait(.5)))
    first, last = frames(s, 2, 8)
    assert first.z == [9] and not last.world and len(last.flat) == 1


def test_a_shadow_goes_with_what_casts_it():
    s = scene(P.Square(fill_opacity=1).set_shadow().at_distance(10), dot())
    s.play(s.camera.animate.travel(5))
    m = Model(s.to_wire())
    nodes = [m.comp.Nodes(i) for i in range(m.comp.NodesLength())]
    layer = [i for i, n in enumerate(nodes) if n.WorldLength()]

    def inside(i):
        return i in layer or i >= 0 and nodes[i].Parent() >= 0 and inside(nodes[i].Parent())

    assert len(layer) == 1 and all(inside(i) for i, t in enumerate(m.types) if t not in ("Dot", "Camera", "Tracker", "View")
                                   and nodes[i].Parent() >= 0), m.types


# -- what turns into another -----------------------------------------------------------------------------
def test_what_replaces_a_thing_stands_as_that_did(frames):
    x = dot(1).at_distance(10)
    s = scene(x)
    s.play(x.animate.move_to_distance(5), s.camera.animate.travel(1))
    y, z = P.Square(.5).move_to((1, 0, 0)), x.copy().set_color(P.RED)
    s.play(P.ReplacementTransform(x, z))
    s.play(P.ReplacementTransform(z, y))
    s.play(P.Wait(1))
    for f in frames(s, 12, 19, 20, 25, 30, 35):
        assert f.z == pytest.approx([4]) and f.world[0].at(1) == pytest.approx([2.5, 0]) and not f.flat


def test_a_target_made_from_the_thing_itself_is_no_other_place():
    x = dot().at_distance(10)
    s = scene(x)
    s.play(x.animate.move_to_distance(5))
    s.play(P.Transform(x, x.copy().shift(P.UP)))
    s.play(P.Transform(x, P.Square()))
    s.to_wire()


def test_what_replaces_a_thing_is_put_elsewhere_amid_that(frames):
    s = scene(x := P.Square().at_distance(10))
    s.play(s.camera.animate.travel(5))
    s.play(P.ReplacementTransform(x, y := P.Circle().shift(2 * P.RIGHT)), P.Sequential(P.Wait(.3), y.animate(run_time=0).move_to(P.UP)))
    s.play(P.Wait(.1))
    for f in frames(s, 12, 15, 20):
        assert f.z == pytest.approx([5]) and not f.flat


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


def blurs(s) -> list:
    m = Model(s.to_wire())
    nodes = [m.comp.Nodes(i) for i in range(m.comp.NodesLength())]
    return [n.World(k).Shutter() for n in nodes for k in range(n.WorldLength())]


def test_scenery_blurs_by_the_camera_and_what_moves_by_itself_is_sharp():
    hill, fox, lamp, walker = dot().at_distance(60), dot().at_distance(20), dot().at_distance(30), dot().at_distance(25)
    s = scene(hill, fox, lamp, walker)
    s.play(s.camera.animate.travel(3), fox.animate.shift(P.RIGHT), lamp.animate.set_opacity(.5),
           walker.animate.move_to_distance(20))
    assert blurs(s) == [1, 0, 1, 0]
    s = scene(dot().at_distance(60, motion_blur=False), fox := dot().at_distance(20, motion_blur=True))
    s.play(fox.animate.shift(P.RIGHT))
    assert blurs(s) == [0, 1]


CARD = dict(width=4, height=2, stroke_width=0, fill_opacity=1)


@pytest.mark.parametrize("move", [
    lambda x: x.animate.rotate(P.PI), lambda x: x.animate.shift((2, 1, 0)), lambda x: x.animate.scale(2).shift(P.UP),
    lambda x: P.Rotate(x, P.PI, about_point=(1, 1, 0)), lambda x: P.MoveAlongPath(x, P.Arc(radius=3, angle=2)),
    lambda x: x.animate(path_arc=2).move_to((2, 2, 0))])
def test_a_group_that_moves_as_one_is_smeared_as_one_object_is(tmp_path, pld_ir, move):
    def seen(thing) -> list:
        s = P.Scene(fps=24)
        s.add(thing.move_to((1, .5, 0)).at_distance(10, motion_blur=True))
        s.play(move(thing), run_time=1, rate_func=P.linear)
        wire, package = tmp_path / "s.wire", tmp_path / "s.pldn"
        wire.write_bytes(s.to_wire())
        subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], check=True, capture_output=True)
        got = subprocess.run([pld_ir, "snapshot", str(package), "--frame", "9", "--steps", "8", "--shutter-angle", "180"], check=True,
                             capture_output=True, text=True).stdout
        layer, = json.loads(got)["world"]["layers"]
        card = _map(layer["draws"][0])
        return [[_on(_map(m), _on(card, p)) for p in ((0, 0), (2, 0), (0, 1))] for m in layer["seen"]]

    one = seen(P.Rectangle(**CARD))
    assert len(one) == 3 and np.linalg.norm(np.subtract(one[0], one[2]), axis=1).max() > .01
    lettered = P.VGroup(P.Rectangle(**CARD), P.VGroup(P.Circle(.5, fill_opacity=1), P.Square(.2).shift((1, .7, 0))))
    assert np.array(seen(lettered)) == pytest.approx(np.array(one), abs=1e-4)


def test_parts_that_go_each_their_own_way_stay_sharp(tmp_path, pld_ir):
    a, b = P.Square(1), P.Square(1).shift(2 * P.RIGHT)
    s = P.Scene(fps=24)
    s.add(P.VGroup(a, b).at_distance(10, motion_blur=True))
    s.play(a.animate.shift(P.UP), b.animate.shift(P.DOWN))
    wire, package = tmp_path / "s.wire", tmp_path / "s.pldn"
    wire.write_bytes(s.to_wire())
    subprocess.run([pld_ir, "build", str(wire), "-o", str(package)], check=True, capture_output=True)
    got = subprocess.run([pld_ir, "snapshot", str(package), "--frame", "9", "--steps", "8", "--shutter-angle", "180"], check=True,
                         capture_output=True, text=True).stdout
    assert len(json.loads(got)["world"]["layers"][0]["seen"]) == 1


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


def test_a_read_of_the_lens_changes_nothing(frames):
    """Neither a scene of 2D things, nor what is sharp under a camera of another lens."""
    def made(read, fov=45 * P.DEGREES):
        s = P.Scene(fps=10, camera=P.Camera(fov=fov))
        s.add(dot().at_distance(30), dot().at_distance(5))
        s.camera.aperture = .3
        if read:
            s.camera.focus, s.camera.lens_shift
        s.play(s.camera.animate.travel(1))
        return s

    plane = 4 / math.tan(22.5 * P.DEGREES)
    for read in (False, True):
        f, = frames(made(read), 0)
        assert [x.blur for x in f.world] == pytest.approx([.3 * plane * abs(z - plane) / (z * plane) for z in (30, 5)])
    s = scene(dot())
    s.camera.focus, s.camera.aperture
    assert "Camera" not in Model(s.to_wire()).types


def test_values_drive_the_lens_and_the_distance_as_numbers_do(frames):
    v, x = P.ValueTracker(10), dot(1)
    x.at_distance(v.value)
    s = scene(x, dot().at_distance(40))
    s.camera.set(focus=v.value * 2, aperture=v.value / 100)
    s.play(v.animate.set_value(20))
    x.move_to_distance(v.value / 2)
    s.play(s.camera.animate.set(focus=v.value / 2))
    s.play(v.animate.set_value(10))
    first, then, last = frames(s, 0, 20, 30)
    assert first.z == [40, 10] and first.world[1].blur == pytest.approx(.1 * 20 * 10 / (10 * 20))
    assert then.z == pytest.approx([40, 10]) and then.world[1].blur == pytest.approx(0, abs=1e-9)
    assert last.z == pytest.approx([40, 5]) and last.world[1].blur == pytest.approx(0, abs=1e-9)


def focused(frame, aperture=.2, lens=20):
    """How far ahead of the lens it is sharp, by the blur of the farthest thing, which is farther than that."""
    far = frame.world[0]
    return 1 / (far.blur / (aperture * lens) + 1 / far.z)


@pytest.mark.parametrize("said", ["before", "after", "with", "beside"])
def test_a_focus_given_as_a_distance_is_the_place_there_wherever_the_camera_goes(frames, said):
    s = scene(dot().at_distance(300), dot().at_distance(24))
    camera = s.camera
    camera.aperture = .2
    if said == "before":
        camera.focus = 24
    go = camera.animate.travel(8)
    beside = [camera.animate.set(focus=24)] if said == "beside" else []
    s.play(go.set(focus=24) if said == "with" else go, *beside)
    if said == "after":
        camera.focus = 24
    s.play(camera.animate.travel(3, aside=1))
    s.play(camera.frame.animate.scale(.8))  # which comes 4 nearer
    s.play(camera.animate.set(distance=18))
    s.play(camera.animate.orbit(.3))
    first, *rest = frames(s, 0, 10, 15, 20, 25, 30, 40, 50)
    assert focused(first) == pytest.approx(24 if said == "before" else 20, rel=1e-5)
    for f in rest[:-1]:
        assert focused(f) == pytest.approx(f.world[1].z, rel=1e-5) and f.world[1].blur == pytest.approx(0, abs=1e-6)
    assert [focused(rest[k]) for k in (0, 2, 4, 5, 6)] == pytest.approx([16, 13, 9, 7, 7], rel=1e-5)  # an orbit changes nothing


def test_the_middle_of_a_group_is_known_where_one_in_it_follows_another(frames):
    """Under a camera that turns a layer goes by its middle: here that is halfway from the dot to the label beside it, which follows it."""
    a = dot(1, 1)
    label = P.Dot().move_to(a.live.get_center() + np.array([2, 0, 0]))
    far, same = P.VGroup(a, label).at_distance(40), P.VGroup(dot(1, 1), dot(3, 1)).at_distance(40)
    s = scene(far, same)
    s.play(s.camera.animate.orbit(.5))
    one, other = frames(s, 10)[0].world
    assert one.map == pytest.approx(other.map) and not np.allclose(one.map, (1, 0, 0, 1, 0, 0))


def test_a_camera_that_is_put_somewhere_is_no_layer_itself(frames):
    s = P.Scene(fps=10, camera=P.Camera(at=(0, -20, 0), look_at=(0, 0, 0)))
    s.add(dot(1, 0).at_distance(20))
    s.play(s.camera.animate.set(at=(4, -20, 0)))
    first, last = frames(s, 0, 10)
    assert len(last.world) == 1 and last.world[0].at(1, 0)[0] < first.world[0].at(1, 0)[0]


def test_an_orbit_after_a_travel_brings_the_camera_no_nearer(frames):
    s = scene(dot().at_distance(300))
    camera = s.camera
    camera.set(aperture=.2, focus=24)
    s.play(camera.animate(run_time=1).travel(3, aside=2))
    s.play(camera.animate(run_time=1).orbit(.5, .2))
    s.add(dot().at_distance(24))
    s.play(camera.animate(run_time=1).travel(1, up=1))
    s.play(camera.animate(run_time=1).orbit(-.3))
    first, *rest = frames(s, 20, 30, 40)
    assert [first.world[1].z, *(focused(f) for f in (first, *rest))] == pytest.approx([21, 21, 20, 20], rel=1e-5)
    assert first.world[1].blur == pytest.approx(0, abs=1e-6)


def test_a_focus_never_given_goes_with_the_camera_and_one_that_is_read_is_counted_as_it_is_given(frames):
    s = scene(dot().at_distance(300))
    s.camera.aperture = .2
    s.play(s.camera.animate.travel(8))
    assert [focused(f) for f in frames(s, 0, 10)] == pytest.approx([20, 20], rel=1e-5)
    s = scene(dot().at_distance(300), mark := P.Dot())
    s.camera.set(aperture=.2, focus=24)
    mark.always.set_x(s.camera.focus / 10)
    s.play(s.camera.animate.travel(8))
    assert [f.flat[0][4] for f in frames(s, 0, 5, 10)] == pytest.approx([2.4] * 3, abs=1e-5)


def test_a_focus_behind_the_lens_is_told():
    s = scene(dot().at_distance(300))
    s.play(s.camera.animate.set(focus=6).travel(8), s.camera.animate.set(aperture=.1))
    s.camera.focus = 7
    s.play(s.camera.animate.set(focus=9))
    with pytest.warns(BehindCameraWarning) as told:
        s.to_wire()
    assert [str(w.message).split(" is behind")[0] for w in told if w.category is BehindCameraWarning] == [
        "LAYER_BEHIND: camera.focus = 6", "LAYER_BEHIND: camera.focus = 7"]


def test_a_pull_of_the_focus_moves_nothing(frames):
    near, mark = dot().at_distance(10), P.Dot()
    s = scene(near, mark)
    mark.always.next_to(near, P.UP)
    s.play(s.camera.animate.set(focus=near, aperture=.3))
    assert frames(s, 10)[0].world[0].blur == pytest.approx(0, abs=1e-9)
    s = scene(near := dot().at_distance(10), mark := P.Dot())
    mark.always.next_to(near, P.UP)
    s.play(s.camera.animate.set(lens_shift=(1, 0)))
    with pytest.raises(DiagnosticError, match=r"camera\.project"):
        s.to_wire()


PIXEL = 8 / 1080  # in units of the frame, of a picture of 1080 lines


@pytest.mark.parametrize("fov", [None, .5])
def test_sharp_between_leaves_its_ends_one_pixel_soft(frames, fov):
    far, back, mid, front = things = [dot().at_distance(d) for d in (200, 40, 30, 24)]
    s = scene(*things)
    if fov:
        s.camera.fov = fov
    s.camera.sharp_between(40, 24)  # in either order
    s.play(s.camera.animate.travel(8))
    s.camera.sharp_between(front, back)
    s.play(back.animate.move_to_distance(60))
    s.camera.focus = 30  # as said last
    for f in frames(s, 0, 5, 10, 15):
        assert [x.blur for x in f.world][1::2] == pytest.approx([PIXEL, PIXEL], rel=1e-5)
        assert f.world[2].blur < PIXEL and f.world[0].blur > 1.9 * PIXEL
    assert frames(s, 20)[0].world[2].blur == pytest.approx(0, abs=1e-6)


def test_sharp_between_is_gone_to_and_two_who_pass_each_other_do_not_throw_the_lens_open(frames):
    far, a, b = dot().at_distance(1e5), dot().at_distance(30), dot().at_distance(20)
    s = scene(far, a, b)
    s.play(s.camera.animate.sharp_between(a, b))
    s.play(a.animate.move_to_distance(20), b.animate.move_to_distance(30))
    first, half, there, *passing = frames(s, 0, 5, *range(10, 21))
    assert [x.blur for x in first.world] == [0, 0, 0] and 0 < half.world[0].blur < there.world[0].blur
    assert there.world[0].blur == pytest.approx(5 * PIXEL, rel=1e-3)
    for f in (there, *passing):
        assert max(x.blur for x in f.world[1:]) <= PIXEL * (1 + 1e-5)
    wide = [f.world[0].blur / PIXEL for f in passing]
    assert max(wide) == pytest.approx(40, rel=1e-3) and wide[-1] == pytest.approx(5, rel=1e-3)


def test_sharp_between_two_distances_opens_the_lens_as_they_are_written(frames):
    v = P.ValueTracker(20)
    s = scene(dot().at_distance(1e5))
    s.camera.sharp_between(30, 30.3)
    s.play(P.Wait(1))
    s.camera.sharp_between(v.value, 30)
    s.play(v.animate.set_value(30))
    first, last = frames(s, 0, 20)
    assert first.world[0].blur == pytest.approx(201 * PIXEL, rel=1e-3)
    assert last.world[0].blur == pytest.approx(.32 * 8, rel=1e-3)  # no blur is wider


def test_sharp_between_behind_the_lens_is_told(frames):
    s = scene(dot().at_distance(300))
    s.play(s.camera.animate.travel(8))
    s.camera.sharp_between(4, 30)
    s.play(s.camera.animate.sharp_between(4, 7))
    with pytest.warns(BehindCameraWarning) as told:
        s.to_wire()
    assert [str(w.message).split(" is behind")[0] for w in told if w.category is BehindCameraWarning] == [
        "LAYER_BEHIND: camera.sharp_between(4, 7)"]


# -- moves that overlap ----------------------------------------------------------------------------------
def test_moves_of_the_camera_that_overlap_add_up(frames):
    def ends(*moves):
        s = scene(dot().at_distance(30))
        s.play(*moves(s.camera) if callable(moves) else [m(s.camera) for m in moves])
        s.play(s.camera.animate.travel(1))
        s.to_wire()
        f, g = frames(s, 5, 20)
        return f, g

    half, last = ends(lambda c: c.animate.travel(4), lambda c: c.animate(run_time=.5).travel(2, aside=1),
                      lambda c: c.frame.animate.scale(.5))
    assert last.z == pytest.approx([30 - 7 - 10]) and last.world[0].at()[0] == pytest.approx(-20 / (30 - 17))
    assert half.z == pytest.approx([30 - 2 - 2 - 20 * (1 - .5 ** .5)], abs=.35)
    _, last = ends(lambda c: c.animate.set(look_at=(0, 5, 0)), lambda c: c.animate.set(distance=18))
    assert last.z == pytest.approx([30 - 8])
    s = scene(dot().at_distance(30))
    go = s.camera.animate.travel(2)
    s.play(go, s.camera.animate.travel(1))
    s.play(go)
    assert frames(s, 20)[0].z == pytest.approx([25])
    _, last = ends(lambda c: c.animate.orbit(.1), lambda c: c.animate.orbit(.2), lambda c: c.animate.orbit(-.3))
    assert last.z == pytest.approx([29])


def later(move, wait):
    return P.Sequential(P.Wait(wait), move)


def test_a_travel_goes_on_while_the_camera_pans_and_turns(frames):
    """Each move acts on the placement that those before it give at that moment."""
    s = scene(dot().at_distance(30))
    s.play(s.camera.animate(run_time=2, rate_func=P.linear).travel(4), later(s.camera.frame.animate.shift(P.RIGHT), .5))
    early, late = frames(s, 10, 20)
    assert (early.z, late.z) == ([28], [26])
    assert late.world[0].at() == pytest.approx([-1 * 20 / 26 * 1, 0], abs=1e-5)
    # A quarter of a turn, and a travel that starts amid it: it goes the way the camera looks at each moment.
    s = scene(mark := P.Dot(), dot().at_distance(300))
    mark.always.move_to(s.camera.look_at)
    turn = s.camera.animate(run_time=2, rate_func=P.linear).orbit(90 * P.DEGREES)
    s.play(later(s.camera.animate(run_time=1, rate_func=P.linear).travel(4), .5), turn)
    for f, share, angle in zip(frames(s, 5, 10, 15, 20), (0, .5, 1, 1), (22.5, 45, 67.5, 90), strict=True):
        ahead = np.radians(angle)  # it looks along +y, and turns to the left
        assert f.flat[0][4:] == pytest.approx([-4 * share * np.sin(ahead), 4 * share * np.cos(ahead)], abs=1e-5)


def test_a_move_to_a_place_ends_there_and_what_still_runs_goes_on_from_it(frames):
    def film(first, second, wait):
        s = scene(mark := P.Dot(), dot().at_distance(300))
        mark.always.move_to(s.camera.look_at)
        s.play(first(s.camera), later(second(s.camera), wait))
        return s

    def travel(run_time):
        return lambda c: c.animate(run_time=run_time, rate_func=P.linear).travel(aside=4)

    def to(run_time):
        return lambda c: c.animate(run_time=run_time, rate_func=P.linear).set(look_at=(-2, 3, 0))

    f, g = frames(film(travel(1), to(1), .5), 10, 15)
    assert f.flat[0][4:] == pytest.approx([(4 - 2) / 2, 1.5], abs=1e-5) and g.flat[0][4:] == pytest.approx([-2, 3], abs=1e-5)
    f, g = frames(film(travel(2), to(.5), .5), 10, 20)  # half of the travel is left
    assert f.flat[0][4:] == pytest.approx([-2, 3], abs=1e-5) and g.flat[0][4:] == pytest.approx([0, 3], abs=1e-5)
    f, = frames(film(to(1), travel(.5), .2), 10)  # which starts after the move to the place, and adds to it
    assert f.flat[0][4:] == pytest.approx([2, 3], abs=1e-5)


def test_moves_count_in_the_order_they_start_and_not_as_they_are_written(frames):
    s = scene(mark := P.Dot(), dot().at_distance(300))
    mark.always.move_to(s.camera.look_at)
    s.play(later(s.camera.animate(run_time=.5).set(look_at=(-2, 3, 0)), .5), s.camera.animate.travel(aside=4))
    assert frames(s, 10)[0].flat[0][4:] == pytest.approx([-2, 3], abs=1e-5)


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


# -- beside what else a drawing may have --------------------------------------------------------------------
def test_a_lamp_goes_by_what_stands_at_a_distance_and_lights_what_stands_at_another(tmp_path, pld_ir):
    """It is seen nowhere itself; `palladion.light` and the engine take its place from the layout."""
    candle, plant = P.Square(.3, fill_opacity=1).move_to((-1, 1, 0)), P.Circle(1, fill_color=P.GREEN, fill_opacity=1)
    s = scene(plant.at_distance(30), candle.at_distance(9), lamp := P.Lamp(candle, front=1.5))
    plant.set_light(lamp)
    s.play(s.camera.animate.travel(3), candle.animate.shift(P.RIGHT))
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr


def test_what_is_drawn_beside_another_may_lie_in_one_layer_with_it(frames):
    under, over = dot(color=P.WHITE), dot(color=P.BLACK)
    s = scene(P.VGroup(under, over).at_distance(9), dot(3).at_distance(30))
    under.node.paint_order = under.node.beside(over.node)
    s.play(s.camera.animate.travel(3))
    assert frames(s, 5)[0].world[1].reds == [0, 1]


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


def moves_with_a_value():
    dot().at_distance(9).move_to_distance(P.ValueTracker(4).value)


def moves_what_is_new():
    s = scene(dot())
    s.play(P.Wait(1))
    dot().at_distance(9).move_to_distance(4)


def moves_as_it_comes():
    s = scene(dot())
    s.play(P.Wait(1))
    s.add(x := dot().at_distance(9))
    x.move_to_distance(4)
    return s


def moves_as_the_film_opens():
    s = scene(x := dot().at_distance(9))
    s.play(P.Sequential(P.Do(x.move_to_distance, 4), P.Wait(1)))
    return s


def laid_out_twice_at_once():
    s = scene(dot())
    s.play(P.Wait(1))
    s.add(x := dot().at_distance(9))
    x.at_distance(4)
    return s


def let_go_of_in_the_world():
    dot().at_distance(9).unfix_from_frame()


def turns_into_what_is_elsewhere():
    s = scene(x := dot().at_distance(9))
    s.play(s.camera.animate.travel(2))
    s.play(P.ReplacementTransform(x, dot(1).at_distance(30)))
    return s


def turns_from_flat():
    s = scene(x := dot())
    s.play(s.camera.animate.travel(2), P.ReplacementTransform(x, dot(1).at_distance(30)))
    return s


def takes_the_shape_of_what_is_elsewhere():
    s = scene(x := dot().at_distance(9))
    s.play(s.camera.animate.travel(2))
    s.play(P.Transform(x, dot(1).at_distance(30)))
    return s


def comes_out_of_what_is_elsewhere():
    s = scene(x := dot().at_distance(9))
    s.play(P.TransformFromCopy(x, dot(1)))
    return s


def a_part_of_its_own():
    pair = P.VGroup(dot(), dot()).at_distance(9)
    pair[0].at_distance(5)


def a_part_made_flat():
    pair = P.VGroup(dot(), dot()).at_distance(9)
    s = scene(pair)
    s.play(P.Wait(1))
    pair[0].at_distance(None)


def a_part_moved():
    pair = P.VGroup(dot(), dot()).at_distance(9)
    s = scene(pair)
    s.play(pair[0].animate.move_to_distance(5))


def amid_a_move_of_the_camera():
    s = scene(x := dot())
    s.play(P.Sequential(s.camera.animate.travel(2), P.Do(x.at_distance, 30)))
    return s


def copied_when_fixed():
    s = scene(x := dot())
    s.play(P.Wait(1))
    x.fix_in_frame()
    s.play(P.FadeIn(x.copy()))
    return s


def flat_is_sharp_between():
    s = scene(dot())
    s.camera.sharp_between(9, 30)
    return s


def sharp_between(*ends):
    return lambda: scene(dot().at_distance(9)).camera.sharp_between(*ends)


def looks_at_it():
    s = scene(x := dot().at_distance(9))
    s.camera.look_at = x


def drawn_beside_another_layer():
    s = scene(x := dot().at_distance(9), y := dot(1).at_distance(30))
    y.node.paint_order = y.node.beside(x.node)
    return s


def drawn_beside_what_is_flat():
    s = scene(x := dot().at_distance(9), y := dot(1))
    y.node.paint_order = y.node.beside(x.node, behind=True)
    return s


def goes_two_ways():
    s = scene(x := dot().at_distance(9))
    s.camera.animate.travel(3).set(look_at=(0, 0, 0))


@pytest.mark.parametrize("script, says", [
    (flat_travels, r"camera\.travel\(\.\.\.\) .*`hills\.at_distance\(60\)`"), (flat_opens, r"camera\.aperture .*at_distance"),
    (within, "at one distance. Give the group one"), (follows_the_layout, r"`scene\.camera\.project\(thing\)`"),
    (beside_a_ball, "not built yet.*leave the drawing flat"), (moves_flat, r"`x\.at_distance\(20\)`"),
    (moves_at_once, r"Write x\.at_distance\(4\)"),
    (moves_with_a_value, r"no play has shown"), (moves_what_is_new, r"Write x\.at_distance\(4\)"),
    (moves_as_it_comes, r"at the moment it is laid out for"), (moves_as_the_film_opens, "at the moment it is laid out for"),
    (laid_out_twice_at_once, "at the moment it is laid out for"), (let_go_of_in_the_world, r"at_distance\(None\)"),
    (turns_into_what_is_elsewhere, "Give what it turns into no distance"),
    (turns_from_flat, "Give what it turns into no distance"), (takes_the_shape_of_what_is_elsewhere, "stand differently"),
    (comes_out_of_what_is_elsewhere, "Give both the same distance"),
    (a_part_of_its_own, "call it on the whole"), (a_part_made_flat, "call it on the whole"), (a_part_moved, "call it on the whole"),
    (amid_a_move_of_the_camera, r"Write `x\.at_distance\(30\)` on a line of its own, before that play or after it"), (copied_when_fixed, r"copy\.fix_in_frame\(\)"),
    (lambda: dot().at_distance(0), "above 0"), (lambda: dot().at_distance(None, motion_blur=True), "is flat"),
    (lambda: dot().animate.at_distance(None), r"P\.Do\(x\.at_distance, None\)"), (lambda: dot().animate.at_distance(3), r"`\.animate\.move_to_distance\(d\)`"),
    (lambda: dot().at_distance(bottom=5, top=40, distance=5), "say one of the two"), (lambda: P.Sphere().at_distance(5), "3D world"),
    (drawn_beside_another_layer, "in front of .*the nearer covers the farther"), (drawn_beside_what_is_flat, "drawn behind .*smaller distance"),
    (flat_is_sharp_between, r"camera\.sharp_between\(\.\.\.\) .*at_distance"),
    (sharp_between(24, 24.0), r"sharp_between\(24, 24\): nothing lies between.*camera\.focus = x"),
    (sharp_between(0, 24), r"sharp_between\(0, 24\): the distance .* above 0"), (sharp_between(24, "far"), "a number"),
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


def test_a_drawn_figure_stands_in_the_world_and_beside_what_does() -> None:
    """It has things of its own that it calls by like names."""
    from palladion.rig.tests.test_figure import girl

    s, g, tree = P.Scene(fps=24), girl(), P.Rectangle(width=1, height=3).move_to((3, 1, 0)).at_distance(12)
    s.add(tree, g)
    s.play(P.Act(g, {.3: {"head": .2}}))
    s.to_wire()
    s, g = P.Scene(fps=24), girl().at_distance(12)
    s.add(g)
    s.play(P.Act(g, {.3: {"right hand": {"at": (-1.2, 2.6)}}}))
    s.to_wire()
