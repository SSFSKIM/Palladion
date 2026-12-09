"""A sampled function in a scene, end to end (K1.h): the SDK writes a SampledTable
read at the scene's time into a node's opacity; `pld-ir` builds the package; the
C++ evaluator's value at each frame is the SDK's constant evaluator's value at that
instant, to the f32 a snapshot's opacity holds; the table's bytes are one resource
whether a SampledCurve or a SampledTable wrote them.

Run by ctest (`pld_eval_python`), which passes the built `pld-ir` in PALLADION_PLD_IR.
"""

from __future__ import annotations

import json
import os
import subprocess
from pathlib import Path

import numpy as np
import pytest

from palladion import expr as E
from palladion.core import SampledCurve, Scene

PLD_IR = os.environ.get("PALLADION_PLD_IR", "")
if not PLD_IR:
    pytest.fail("PALLADION_PLD_IR is not set: this test runs under ctest (pld_eval_python)", pytrace=False)

FPS = 30
FLICKS_PER_SECOND = 705_600_000
# Opacity over the scene's second, never 0 (a transparent draw is culled): two
# components, read at time and at 1 - time.
TABLE = E.SampledTable(0.0, 1.0, [[0.1, 0.9], [0.8, 0.2], [0.35, 0.6], [1.0, 0.05], [0.02, 0.4], [0.55, 0.7]])


def run(*args: str) -> subprocess.CompletedProcess:
    p = subprocess.run([PLD_IR, *args], capture_output=True, text=True)
    assert p.returncode == 0, p.stderr
    return p


def build(tmp: Path) -> Path:
    scene = Scene(fps=FPS)
    a = SampledCurve(lambda x: x, (0.0, 1.0), 3, key="a")
    b = SampledCurve(lambda x: -x, (0.0, 1.0), 3, key="b")
    a.opacity = E.sampled(TABLE, E.time())
    b.opacity = E.sampled(TABLE, 1.0 - E.time(), 1)
    scene.add(a, b)
    scene.timeline = scene.beat(1.0)
    wire, pldn = tmp / "s.wire", tmp / "s.pldn"
    scene.write_wire(wire)
    run("build", str(wire), "-o", str(pldn))
    return pldn


def test_the_evaluator_agrees_with_the_sdk_at_every_frame(tmp_path: Path) -> None:
    pldn = build(tmp_path)
    for frame in range(FPS):
        t = (frame * (FLICKS_PER_SECOND // FPS)) / FLICKS_PER_SECOND  # FrameGrid::seconds(frame_start)
        want = [float(E.sampled(TABLE, t)), float(E.sampled(TABLE, 1.0 - t, 1))]
        draws = json.loads(run("snapshot", str(pldn), "--frame", str(frame)).stdout)["overlay"]["steps"][0]["draws"]
        # The dump writes an f32 as its bits.
        assert [d["opacity"] for d in draws] == [f"f32:{np.float32(w).view(np.uint32):08x}" for w in want], frame

