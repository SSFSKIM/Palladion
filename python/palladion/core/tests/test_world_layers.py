"""How a node stands before the camera, as the core writes it (package.fbs Node.world, WorldLayer; `Node.world`,
`Node.read_seen`, `Node.read_place`), through `pld-ir` to the frame it gives."""

from __future__ import annotations

import json
import struct
import math
import os
import subprocess
from fractions import Fraction
from pathlib import Path as File

import pytest

from palladion.core import Camera, Group, Path, Scene
from palladion.core.nodes import WorldLayer
from palladion.core.scene import SceneInvalid
from palladion.core.timing import TimePoint

START = TimePoint(0)
SQUARE = ([0, 1, 1, 1, 4], [[0, 0], [1, 0], [1, 1], [0, 1]])


@pytest.fixture
def pld_ir() -> str:
    exe = os.environ.get("PALLADION_PLD_IR") or str(File(__file__).resolve().parents[4] / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.exists(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir built")
    return exe


def scene() -> Scene:
    """A square 10 before a camera that moves 2 to the side, and a flat one that is as wide as the lamp is near."""
    s = Scene(fps=30)
    whole = s.beat(1)
    s.timeline = s.seq(whole)
    camera = Camera(key="camera")
    camera.vertical_fov = 2 * math.atan(4 / 20)
    camera.translation = (0.0, 0.0, 20.0)
    camera.tween("translation", to=(3.0, 0.0, 20.0), during=whole)
    view, near, far, flat = Group(key="view"), Group(key="near"), Group(key="far"), Path(*SQUARE, key="flat")
    s.add(camera, view)
    s.view_group = view
    view.add(near, far, flat)
    for layer, distance in ((near, 10.0), (far, 20.0)):
        layer.world = (WorldLayer(START), WorldLayer(whole.start, "fixed", as_seen=True, anchor=(1, 0)))
        layer.world_choice, layer.distance = 1, distance
        layer.add(Path(*SQUARE, key=f"in_{layer.key}"))
    flat.fill_opacity = 1
    for p in (near.children[0], far.children[0]):
        p.fill_opacity = 1
    near.translation = (4.0, 0.0, 0.0)
    flat.translation = (near.read_place(0, far), near.read_place(2, far), far.read_seen(6))
    return s


def numbers(x):
    """`pld-ir snapshot`'s numbers, which it writes as f32: or f64: and their bits."""
    if isinstance(x, list):
        return [numbers(v) for v in x]
    kind, bits = x.split(":")
    return struct.unpack({"f32": ">f", "f64": ">d"}[kind], bytes.fromhex(bits))[0]


def test_a_scene_stands_as_its_record_says(pld_ir, tmp_path) -> None:
    (tmp_path / "s.wire").write_bytes(scene().to_wire())
    built = subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr
    out = subprocess.run([pld_ir, "snapshot", str(tmp_path / "s.pldn"), "--frame", "20"], capture_output=True, text=True)
    assert out.returncode == 0, out.stdout + out.stderr
    frame = json.loads(out.stdout)
    far, near = frame["world"]["layers"]
    assert numbers([far["z"], near["z"]]) == [20, 10]
    # The camera has come 2 to the side: as far on the frame's own plane, twice as far on the nearer one.
    assert numbers(far["seen"][0]["transform"]["m"])[4] == pytest.approx(-2)
    assert numbers(near["seen"][0]["transform"]["m"])[4] == pytest.approx(4 - 4)
    for draw in frame["overlay"]["steps"][0]["draws"]:  # its fill and its stroke
        assert numbers(draw["transform"]["m"])[4:] == pytest.approx([2, 10])


def test_a_floor_and_what_lies_and_stands_on_it(pld_ir, tmp_path) -> None:
    s = scene()
    far, near, cover, boy = s.view_group.children[1], s.view_group.children[0], Group(key="cover"), Group(key="boy")
    s.view_group.add(cover, boy)
    far.world = (WorldLayer(START, plane="in_plan", anchor=(0, -3)),)
    far.plane_turn = (-math.sqrt(0.5), 0, 0, math.sqrt(0.5))
    cover.world = (WorldLayer(START, plane="in_plan", on=far, lies=True),)
    boy.world = (WorldLayer(START, on=far),)
    boy.distance = 12.0
    for layer in (cover, boy):
        layer.world_choice = 1
        layer.add(Path(*SQUARE, key=f"in_{layer.key}"))
        layer.children[0].fill_opacity = 1
    s.view_group.children[2].translation = near.translation = (0.0, 0.0, 0.0)  # what the plain scene reads there isn't read on a plane
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr
    out = subprocess.run([pld_ir, "snapshot", str(tmp_path / "s.pldn"), "--frame", "20"], capture_output=True, text=True)
    assert "holds no layer on a plane" in out.stdout + out.stderr
    boy.world = (WorldLayer(START, on=far, lies=True),)
    (tmp_path / "s.wire").write_bytes(s.to_wire())
    built = subprocess.run([pld_ir, "build", str(tmp_path / "s.wire"), "-o", str(tmp_path / "s.pldn")], capture_output=True, text=True)
    assert "its drawing gets there as seen or in plan" in built.stdout + built.stderr
    with pytest.raises(ValueError, match="not 'leaning'"):
        WorldLayer(START, plane="leaning")
    boy.world = (WorldLayer(START, on=Group(key="nowhere")),)
    with pytest.raises(SceneInvalid, match="the ground of"):
        s.to_wire()


def test_a_copy_lies_on_the_copy_of_its_ground() -> None:
    town, floor, cover, boy = Group(), Group(), Group(), Group()
    town.add(floor, cover, boy)
    floor.world = (WorldLayer(START, plane="in_plan"),)
    cover.world = (WorldLayer(START, plane="in_plan", on=floor, lies=True), WorldLayer(START, on=floor))
    boy.world = (WorldLayer(START, on=cover),)
    ground, on_it, standing = town.copy().children
    assert [entry.on for entry in (*on_it.world, *standing.world)] == [ground, ground, on_it]
    assert [entry.lies for entry in on_it.world] == [True, False]
    assert [entry.on for entry in cover.world] == [floor, floor]
    assert boy.copy().world[0].on is cover  # its ground is not copied with it


def test_what_is_not_on_the_scene_is_named() -> None:
    s = scene()
    s.view_group.children[0].children[0].angle = s.view_group.read_place(0, Group(key="nowhere"))
    with pytest.raises(SceneInvalid, match="the part of a read"):
        s.to_wire()
    other = Scene(fps=30)
    s = scene()
    s.view_group.children[0].world = (WorldLayer(other.beat(1).start),)
    with pytest.raises(SceneInvalid, match="another scene"):
        s.to_wire()
    with pytest.raises(ValueError, match="stands in"):
        WorldLayer(START, "nowhere")
    with pytest.raises(ValueError, match="names it: on="):
        WorldLayer(START, plane="in_plan", lies=True)


def keys(pld_ir, folder, wire: bytes, frames: str) -> list[str]:
    (folder / "k.wire").write_bytes(wire)
    built = subprocess.run([pld_ir, "build", str(folder / "k.wire"), "-o", str(folder / "k.pldn")], capture_output=True, text=True)
    assert built.returncode == 0, built.stdout + built.stderr
    out = subprocess.run([pld_ir, "keys", str(folder / "k.pldn"), "--frames", frames], capture_output=True, text=True)
    assert out.returncode == 0, out.stdout + out.stderr
    return [json.loads(line)["frame_key"] for line in out.stdout.splitlines()]


@pytest.mark.parametrize("asked", [False, True])
def test_one_frames_own_wire_has_what_the_layouts_were_made_from(pld_ir, tmp_path, asked) -> None:
    """The camera moves before and after the moment of a layout, the view group too; a second entry begins as seen."""
    s = Scene(fps=10)
    a, b, c = s.beat(1), s.beat(1), s.beat(1)
    s.timeline = s.seq(a, b, c)
    camera, view, layer = Camera(key="camera"), Group(key="view"), Group(key="layer")
    camera.vertical_fov, camera.translation = 2 * math.atan(4 / 20), (0.0, 0.0, 20.0)
    camera.tween("translation", to=(3.0, 0.0, 20.0), during=a)
    camera.tween("translation", start=(3.0, 0.0, 20.0), to=(5.0, 1.0, 18.0), during=c)
    view.tween("translation", to=(0.0, 1.0, 0.0), during=a)
    view.tween("translation", start=(0.0, 1.0, 0.0), to=(0.0, 0.0, 0.0), during=c)
    s.add(camera, view)
    s.view_group = view
    view.add(layer)
    layer.world = (WorldLayer(a.end), WorldLayer(b.end, "fixed", as_seen=True))
    layer.world_choice, layer.distance = 1, 10.0
    step = s.beat(0)
    s.timeline = s.par(s.timeline, s.seq(s.beat(2), step))
    layer.tween("world_choice", start=(1,), to=(2,), during=step)
    square = Path(*SQUARE)
    square.fill_opacity = 1
    layer.add(square)
    if asked:  # by a flat drawing, in place of being shown
        flat = Path(*SQUARE)
        flat.fill_opacity = 1
        flat.translation = (layer.read_seen(4), layer.read_seen(5), 0.0)
        view.add(flat)
        layer.visible = 0
    whole = s.to_wire()
    want = keys(pld_ir, tmp_path, whole, "0:30")
    for f in (0, 5, 10, 15, 20, 25, 29):
        assert keys(pld_ir, tmp_path, s.to_wire(at=Fraction(f, 10)), f"{f}:{f + 1}") == [want[f]], f
