"""Scene evaluation end to end (K1.d): a scene written with the SDK, built by
`pld-ir`, evaluates in fresh processes, in either frame order, to the same snapshot
bytes and keys; a hold keeps its key; a runtime input moves only what it drives.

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


def build(tmp: Path, name: str) -> Path:
    wire, pldn = tmp / f"{name}.wire", tmp / f"{name}.pldn"
    make_scene().write_wire(wire)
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


def test_a_runtime_input_moves_only_what_it_drives(tmp_path: Path) -> None:
    a = build(tmp_path, "a")
    default = keys(a, "--frames", "20:21")[0]
    assert keys(a, "--frames", "20:21", "--input", "0.5")[0] == default
    moved = keys(a, "--frames", "20:21", "--input", "0.75")[0]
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
                 ["--frames", "0:2", "--steps", "2.5"], ["--frames", "0:2", "--input", "0.5q"]):
        p = subprocess.run([PLD_IR, "keys", str(a), *args], capture_output=True, text=True)
        assert p.returncode == 2, (args, p.stderr)
    for args in (["--frame", "12x"], ["--frame", ""], ["--frame", "99999999999999999999"]):
        p = subprocess.run([PLD_IR, "snapshot", str(a), *args], capture_output=True, text=True)
        assert p.returncode == 2, (args, p.stderr)
    # A well-formed frame past the Flicks range is a diagnostic, not an overflow.
    p = subprocess.run([PLD_IR, "snapshot", str(a), "--frame", "9223372036854775807"], capture_output=True, text=True)
    assert p.returncode == 1 and "outside the Flicks range" in p.stderr, p.stderr
