"""`pld-ir` for the generation tests that build packages: PALLADION_PLD_IR, else this
checkout's release build. Without one they skip, unless PALLADION_REQUIRE_PLD_IR=1."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import pytest

ROOT = Path(__file__).resolve().parents[4]


class PldIr:
    def __init__(self, exe: str, tmp: Path):
        self.exe, self.tmp = exe, tmp

    def build(self, scene) -> subprocess.CompletedProcess:
        wire = self.tmp / "scene.wire"
        wire.write_bytes(scene.to_wire())
        return subprocess.run([self.exe, "build", str(wire), "-o", str(self.tmp / "scene.pldn")],
                              capture_output=True, text=True)

    def spans(self) -> list[tuple[str, int, int]]:
        """(label, start, end) of every interval, solved in frames, in the scene's order."""
        out = subprocess.run([self.exe, "dump", str(self.tmp / "scene.pldn")], capture_output=True, text=True,
                             check=True)
        d = json.loads(out.stdout)
        labels = [iv.get("label", "") for iv in d["composition"]["timing"]["intervals"]]
        return [(lab, s["start"], s["end"]) for lab, s in zip(labels, d["baked"]["solved"], strict=True)]


@pytest.fixture
def pld_ir(tmp_path: Path) -> PldIr:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return PldIr(exe, tmp_path)
