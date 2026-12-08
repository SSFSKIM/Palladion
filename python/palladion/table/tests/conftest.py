"""`pld-ir` for the tables' timeline tests: PALLADION_PLD_IR, else this checkout's release
build. Without one those tests skip, unless PALLADION_REQUIRE_PLD_IR=1 (C3's job)."""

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

    def keys(self) -> dict[int, str | None]:
        """Each entity's node's key, from the package."""
        out = subprocess.run([self.exe, "dump", str(self.tmp / "scene.pldn")], capture_output=True, text=True,
                             check=True)
        d = json.loads(out.stdout)
        nodes = d["composition"]["nodes"]
        return {i: nodes[e["node"]].get("key") for i, e in enumerate(d["entities"])}

    def draws(self, frame: int) -> dict[str, str]:
        """Each node drawn in the overlay at `frame`, by its key, with its draw (geometry,
        transform, paint) as canonical JSON less its opacity and entity."""
        keys = self.keys()
        out = subprocess.run([self.exe, "snapshot", str(self.tmp / "scene.pldn"), "--frame", str(frame)],
                             capture_output=True, text=True, check=True)
        steps = json.loads(out.stdout)["overlay"]["steps"]
        return {keys[d["entity"]]: json.dumps({k: v for k, v in d.items() if k not in ("opacity", "entity")},
                                              sort_keys=True)
                for st in steps for d in st.get("draws", [])}


@pytest.fixture
def pld_ir(tmp_path: Path) -> PldIr:
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return PldIr(exe, tmp_path)
