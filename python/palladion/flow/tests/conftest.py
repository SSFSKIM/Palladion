"""`film(scene, name=values)`: the package that a scene makes, and what values are at each of its frames, as the engine has them."""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion.core import Tracker

ROOT = Path(__file__).resolve().parents[4]


@pytest.fixture
def film(tmp_path: Path):
    return films(tmp_path)


def films(tmp_path: Path):
    exe = os.environ.get("PALLADION_PLD_IR") or str(ROOT / "build" / "release" / "cpp" / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    made = []

    def ask(*args) -> str:
        got = subprocess.run([exe, *map(str, args)], capture_output=True, text=True)
        assert got.returncode == 0, got.stderr
        return got.stdout

    def look(scene, frames: str | None = None, /, **values) -> dict:
        """Each of `values`, numbers and expressions in any nesting, by frames; `frames`: "a:b", else all."""
        asked = {}
        for name, v in values.items():
            v = np.asarray(v, dtype=object)
            seats = [Tracker(key=f"{name} {k}") for k in range(v.size)]
            for t, e in zip(seats, v.flat, strict=True):
                t.value = (e, 0.0)
            scene.core.root.add(*seats)
            asked[name] = v.shape, [t.key for t in seats]
        made.append(1)
        wire, package = tmp_path / f"{len(made)}.wire", tmp_path / f"{len(made)}.pldn"
        wire.write_bytes(scene.to_wire())
        ask("build", wire, "-o", package)
        ids = {n.get("key"): str(n["id"]) for n in json.loads(ask("dump", package))["composition"]["nodes"]}
        rows = [json.loads(line)["nodes"] for line in ask("evaluate", package, *(["--frames", frames] if frames else [])).splitlines()]
        return {name: np.array([[float.fromhex(r[ids[k]]["properties"]["value"][0]) for k in keys] for r in rows]).reshape(len(rows), *shape)
                for name, (shape, keys) in asked.items()}

    return look


def each(flow, *names) -> dict:
    """What every thing of a flow has of these at each moment: values for `film`."""
    return {name.replace(" ", "_"): [flow[k]._of(name) if name in ("in the scene", "turn") else flow[k]._of(name)[0] for k in range(len(flow))] for name in names}
