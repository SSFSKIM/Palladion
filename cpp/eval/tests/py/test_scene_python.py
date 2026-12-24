"""Scene evaluation end to end (K1.d): a scene written with the SDK, built by
`pld-ir`, evaluates in fresh processes, in either frame order, to the same snapshot
bytes and keys; a hold keeps its key; a changed number moves only what it draws; and
the evaluated scene is printed in the doubles evaluation holds.

Run by ctest (`pld_eval_python`), which passes the built `pld-ir` in PALLADION_PLD_IR.
"""

from __future__ import annotations

import importlib.util
import json
import os
import subprocess
from pathlib import Path

import pytest

# The fixture's scene, beside this file (pytest imports in importlib mode).
_spec = importlib.util.spec_from_file_location("sampled_scene", Path(__file__).with_name("sampled_scene.py"))
_scene = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(_scene)
make_scene = _scene.make_scene

PLD_IR = os.environ.get("PALLADION_PLD_IR", "")
if not PLD_IR:
    pytest.fail("PALLADION_PLD_IR is not set: this test runs under ctest (pld_eval_python)", pytrace=False)


def run(*args: str) -> subprocess.CompletedProcess:
    p = subprocess.run([PLD_IR, *args], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    return p


def build(tmp: Path, name: str, amplitude: float = 0.5) -> Path:
    wire, pldn = tmp / f"{name}.wire", tmp / f"{name}.pldn"
    make_scene(amplitude).write_wire(wire)
    run("build", str(wire), "-o", str(pldn))
    return pldn


def keys(pldn: Path, *args: str) -> list[dict]:
    return [json.loads(line) for line in run("keys", str(pldn), *args).stdout.splitlines()]


def test_fresh_processes_in_either_order_give_equal_snapshots(tmp_path: Path) -> None:
    a, b = build(tmp_path, "a"), build(tmp_path, "b")
    assert a.read_bytes() == b.read_bytes()
    for steps in ("1", "2"):
        forward = keys(a, "--steps", steps)
        assert [k["frame"] for k in forward] == list(range(45))  # 0.5 s + 1 s at 30 fps
        assert keys(a, "--steps", steps, "--reverse") == forward
        assert keys(b, "--steps", steps) == forward
        # The intro holds: one key; the fade changes every frame; its end holds.
        assert len({k["frame_key"] for k in forward[:15]}) == 1
        assert len({k["frame_key"] for k in forward[15:45]}) == 30
        after = keys(a, "--steps", steps, "--frames", "45:50")
        assert len({k["frame_key"] for k in after}) == 1
        assert after[0]["frame_key"] != forward[-1]["frame_key"]


def test_a_changed_number_moves_only_what_it_draws(tmp_path: Path) -> None:
    default = keys(build(tmp_path, "a"), "--frames", "20:21")[0]
    moved = keys(build(tmp_path, "b", 0.75), "--frames", "20:21")[0]
    assert moved["overlay"] != default["overlay"]
    assert (moved["view"], moved["tier1"]) == (default["view"], default["tier1"])


def test_a_snapshot_is_written_or_dumped(tmp_path: Path) -> None:
    a = build(tmp_path, "a")
    out = tmp_path / "frame.snap"
    run("snapshot", str(a), "--frame", "20", "-o", str(out))
    dumped = json.loads(run("snapshot", str(a), "--frame", "20").stdout)
    assert dumped["_type"] == "FrameSnapshot"
    draws = dumped["overlay"]["steps"][0]["draws"]
    assert [d["geometry"]["type"] for d in draws] == ["InlinePath", "InlinePath"]
    assert len(out.read_bytes()) > 0


def test_malformed_numbers_are_refused(tmp_path: Path) -> None:
    a = build(tmp_path, "a")
    for args in (["--frames", "0:2", "--steps", "-1"], ["--frames", "0:2x"], ["--frames", "x:2"],
                 ["--frames", "0:2", "--steps", "2.5"]):
        p = subprocess.run([PLD_IR, "keys", str(a), *args], capture_output=True, text=True)
        assert p.returncode == 2, (args, p.stderr)
    for args in (["--frame", "12x"], ["--frame", ""], ["--frame", "99999999999999999999"]):
        p = subprocess.run([PLD_IR, "snapshot", str(a), *args], capture_output=True, text=True)
        assert p.returncode == 2, (args, p.stderr)
    # A well-formed frame past the Flicks range is a diagnostic, not an overflow.
    p = subprocess.run([PLD_IR, "snapshot", str(a), "--frame", "9223372036854775807"], capture_output=True, text=True)
    assert p.returncode == 1 and "outside the Flicks range" in p.stderr, p.stderr


def evaluated(pldn: Path, *args: str) -> list[dict]:
    return [json.loads(line) for line in run("evaluate", str(pldn), *args).stdout.splitlines()]


def test_the_evaluated_scene_is_printed_in_doubles(tmp_path: Path) -> None:
    import math
    import struct

    a = build(tmp_path, "a")
    frames = evaluated(a)
    assert [f["frame"] for f in frames] == list(range(46))  # the scene's 45 frames, and the frame at its end
    num = float.fromhex
    identity = [1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0, 0, 0, 0, 0, 1.0]
    # A node is named by its id, which the package's dump gives beside its key.
    listed = json.loads(run("dump", str(a)).stdout)["composition"]["nodes"]
    ids = {n.get("key", "root"): str(n["id"]) for n in listed}
    assert set(frames[0]["nodes"]) == set(ids.values()) and len(ids) == 3

    def nodes_of(frame: dict) -> tuple[dict, dict, dict]:
        return tuple(frame["nodes"][ids[k]] for k in ("root", "bumps", "wave"))

    for k, f in enumerate(frames):
        root, bumps, wave = nodes_of(f)
        assert root["geometry"] == {"kind": "None"} and root["visible"] is True
        assert [num(v) for v in bumps["world"]] == identity
        # The tween of the fade, from 1 to 0.25 over frames 15 to 45, as a property and as inherited.
        r = min(max((k - 15) / 30, 0.0), 1.0)
        assert num(bumps["opacity"]) == pytest.approx(1 + (0.25 - 1) * r, abs=1e-15)
        assert [num(v) for v in bumps["properties"]["opacity"]] == [num(bumps["opacity"])]
        assert num(wave["opacity"]) == 1.0
    # A curve evaluated for the frame: its verbs and its points, x and y in turn.
    _, bumps, wave = nodes_of(frames[20])
    assert bumps["geometry"]["kind"] == "Path" and bumps["geometry"]["complete"] is True
    points = [num(v) for v in bumps["geometry"]["points"]]
    assert len(points) == 2 * 81 and points[:2] == [-2.0, -4.0] and points[-2:] == [2.0, 1.0]
    assert bumps["geometry"]["verbs"] == ["MoveTo"] + ["LineTo"] * 80  # the schema's PathVerb names
    # In doubles: the wave's cubics end on 0.5 sin(t), which no float32 holds.
    def ends(geometry: dict) -> list[tuple[float, float]]:
        assert geometry["verbs"] == ["MoveTo"] + ["CubicTo"] * (len(geometry["verbs"]) - 1)
        xy = [num(v) for v in geometry["points"]]
        return list(zip(xy[::6], xy[1::6]))

    ys = [(x, y) for x, y in ends(wave["geometry"]) if 0.1 < x < 3.0]
    assert ys and all(y == pytest.approx(0.5 * math.sin(x), abs=1e-15) for x, y in ys)
    assert any(struct.unpack("f", struct.pack("f", y))[0] != y for _, y in ys)
    # A range of frames, and another amplitude, which moves what it draws.
    assert evaluated(a, "--frames", "20:21") == [frames[20]]
    _, same, moved = nodes_of(evaluated(build(tmp_path, "b", 0.75), "--frames", "20:21")[0])
    assert same == bumps
    assert all(y == pytest.approx(0.75 * math.sin(x), abs=1e-15) for x, y in ends(moved["geometry"]))


def test_evaluate_refuses_malformed_arguments_and_frames_out_of_range(tmp_path: Path) -> None:
    a = build(tmp_path, "a")
    for args in (["--frames", "0:2x"], ["--frames", "x:2"], ["--frames", "3"], ["--frame", "3"],
                 ["--steps", "2"], ["--frames", "21:20"]):
        p = subprocess.run([PLD_IR, "evaluate", str(a), *args], capture_output=True, text=True)
        assert p.returncode == 2, (args, p.stderr)
    # A range is checked at both ends before a frame is printed.
    for frames in ("9223372036854775806:9223372036854775807", "0:9223372036854775807"):
        p = subprocess.run([PLD_IR, "evaluate", str(a), "--frames", frames], capture_output=True, text=True)
        assert p.returncode == 1 and "out of range" in p.stderr and p.stdout == "", (frames, p.stderr)
    if Path("/dev/full").exists():  # a write that fails is not a finished dump
        with open("/dev/full", "w") as full:
            p = subprocess.run([PLD_IR, "evaluate", str(a)], stdout=full, stderr=subprocess.PIPE, text=True)
        assert p.returncode == 1 and "could not be written" in p.stderr, p.stderr
