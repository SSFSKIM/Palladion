"""How a node stands before the camera, as the core writes it (package.fbs Node.world, WorldLayer; `Node.world`,
`Node.read_seen`, `Node.read_place`), through `pld-ir` to the frame it gives."""

from __future__ import annotations

import json
import struct
import math
import os
import struct
import subprocess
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
