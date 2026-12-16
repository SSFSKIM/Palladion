"""CPU-only: the edit must move just the butterfly, not the boughs or the holds."""
import json
import os
from pathlib import Path
import subprocess

import pytest

from palladion.ir.schema_fb import FrameSnapshot

IR = Path(__file__).resolve().parents[4] / "build/release/cpp/ir/pld-ir"


def test_cross_pollination(tmp_path):
    from perf.c11.library.illustration.scene import build

    if not IR.is_file() and not (os.getenv("PALLADION_GATE_JOB") or os.getenv("PALLADION_REQUIRE_PLD_IR")):
        pytest.skip("build pld-ir for the snapshot check")

    def ir(*args):
        return subprocess.check_output([IR, *args], text=True)

    def evaluate(scene):
        assert scene.frame_rate == 60
        wire, package, snapshot = (tmp_path / f"scene.{ext}" for ext in ("wire", "pldn", "snapshot"))
        scene.write_wire(wire)
        ir("build", wire, "-o", package)
        keys = [json.loads(row)["frame_key"] for row in ir("keys", package).splitlines()]
        assert len(keys) == 360
        assert len(set(keys[:30])) == len(set(keys[315:])) == 1
        assert keys[0] != keys[-1]
        assert all(a != b for a, b in zip(keys[30:315], keys[31:316], strict=True))
        ir("snapshot", package, "--frame", "225", "-o", snapshot)
        step = FrameSnapshot.GetRootAs(snapshot.read_bytes()).Overlay().Steps(0)
        return keys, [step.Draws(i).Transform().M() for i in range(step.DrawsLength())]

    original, before = evaluate(build())
    edited, after = evaluate(build(approach_lift=105))
    # One sample at shutter open: the first frame of approach has zero offset.
    assert [i for i in range(360) if original[i] != edited[i]] == list(range(181, 270))
    moved = [(a, b) for a, b in zip(before, after, strict=True) if a != b]
    assert 1 < len(moved) < len(before) / 2
    for a, b in moved:
        assert a[:5] == b[:5]
        assert b[5] - a[5] == pytest.approx(70)
