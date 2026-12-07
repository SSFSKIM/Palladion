"""Writes the closed package of K1.d's from-the-package-alone test: a function the
builder cannot trace, sampled in Python at build time into a SampledFunction
resource; a traced curve; a slider; a tween. Run by ctest (fixture
`pld_eval_sampled_package`); the test itself (`pld_eval_sampled`) evaluates the
package in a process with no Python. test_scene_python.py builds the same scene.

    python3 sampled_scene.py --pld-ir <pld-ir> --out <sampled.pldn>
"""

from __future__ import annotations

import argparse
import math
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

from palladion.core import ParametricCurve, SampledCurve, Scene


def bumpy(x: float) -> float:
    """Python control flow: the tracer cannot follow it, so the builder samples it.
    sampled_test.cpp computes the same values."""
    return math.floor(x) * 0.5 if x > 0 else -x * x


def make_scene() -> Scene:
    scene = Scene(fps=30)
    amplitude = scene.runtime_input("amplitude", 0.5, min=0.0, max=1.0)
    bumps = SampledCurve(bumpy, (-2.0, 2.0), 81, key="bumps")
    wave = ParametricCurve(lambda t: (t, amplitude * np.sin(t)), (0.0, 2 * math.pi), key="wave")
    scene.add(bumps, wave)
    intro, fade = scene.beat(0.5, label="intro"), scene.beat(1.0, label="fade")
    scene.timeline = scene.seq(intro, fade)
    bumps.animate("opacity", to=0.25, during=fade)
    return scene


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        wire = Path(tmp) / "sampled.wire"
        make_scene().write_wire(wire)
        p = subprocess.run([args.pld_ir, "build", str(wire), "-o", args.out], capture_output=True, text=True)
    sys.stderr.write(p.stderr)
    return p.returncode


if __name__ == "__main__":
    sys.exit(main())
