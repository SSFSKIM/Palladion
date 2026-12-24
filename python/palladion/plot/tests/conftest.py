"""`pld-ir` for the plot tests that build packages: PALLADION_PLD_IR, else this
checkout's release build. Without one they skip, unless PALLADION_REQUIRE_PLD_IR=1
(C3's `c3-sdk` job)."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]


@pytest.fixture
def pld_ir_build(tmp_path: Path):
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")

    def build(scene) -> subprocess.CompletedProcess:
        wire = tmp_path / "scene.wire"
        wire.write_bytes(scene.to_wire())
        return subprocess.run([exe, "build", str(wire), "-o", str(tmp_path / "scene.pldn")], capture_output=True,
                              text=True)

    def snapshot(frame: int = 0) -> subprocess.CompletedProcess:
        """The built package's snapshot at `frame` (after `build`): what it says of a curve
        that is not resolved is on its stderr (PLOT_APPROXIMATE)."""
        return subprocess.run([exe, "snapshot", str(tmp_path / "scene.pldn"), "--frame", str(frame), "-o",
                               str(tmp_path / "frame.snap")], capture_output=True, text=True)

    def snapshot_json(frame: int = 0):
        """The built package's snapshot at `frame` as pld-ir prints it (JSON)."""
        out = subprocess.run([exe, "snapshot", str(tmp_path / "scene.pldn"), "--frame", str(frame)],
                             capture_output=True, text=True)
        assert out.returncode == 0, out.stderr
        return json.loads(out.stdout)

    def evaluate_json(frame: int = 0):
        """The built package's evaluated scene at `frame` as `pld-ir evaluate` prints it."""
        out = subprocess.run([exe, "evaluate", str(tmp_path / "scene.pldn"), "--frames", f"{frame}:{frame + 1}"],
                             capture_output=True, text=True)
        assert out.returncode == 0, out.stderr
        return json.loads(out.stdout.splitlines()[0])

    def keys(steps: int = 1) -> list:
        """The built package's drawn-content keys at every frame (`pld-ir keys`: view, tier1,
        overlay), one per frame, with `steps` shutter steps per frame (`--steps`)."""
        out = subprocess.run([exe, "keys", str(tmp_path / "scene.pldn"), "--steps", str(steps)], capture_output=True,
                             text=True)
        assert out.returncode == 0, out.stderr
        rows = [json.loads(line) for line in out.stdout.splitlines() if line.strip()]
        return [(r["frame"], r["view"], r["tier1"], r["overlay"]) for r in rows]

    build.snapshot = snapshot
    build.snapshot_json = snapshot_json
    build.evaluate_json = evaluate_json
    build.keys = keys
    return build
