"""Writes the closed package of K1.b's slider test: a RuntimeInput slider drives the
amplitude of an ExprIR curve. Run by ctest (fixture `pld_eval_slider_package`); the
test itself (`pld_eval_slider`) reads the package in a process with no Python.

    python3 slider_scene.py --pld-ir <pld-ir> --out <slider.pldn>
"""

from __future__ import annotations

import argparse
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

from palladion.core import Group, ParametricCurve, Scene


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--pld-ir", required=True)
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    scene = Scene(fps=60)
    amplitude = scene.runtime_input("amplitude", 0.5, min=0.0, max=1.0, label="Amplitude")
    scene.add(Group(ParametricCurve(lambda t: (t, amplitude * np.sin(t)), (0.0, 2 * np.pi), key="wave"),
                    key="plot"))
    with tempfile.TemporaryDirectory() as tmp:
        wire = Path(tmp) / "slider.wire"
        scene.write_wire(wire)
        p = subprocess.run([args.pld_ir, "build", str(wire), "-o", args.out], capture_output=True, text=True)
    sys.stderr.write(p.stderr)
    return p.returncode


if __name__ == "__main__":
    sys.exit(main())
