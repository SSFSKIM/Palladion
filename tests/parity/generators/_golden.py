"""Writing a golden (C3 contract Z5). Runs under the pinned Manim's venv, never in a test.

A golden is `tests/parity/goldens/<name>.json`:

    {"manim": "0.20.1", "generator": "tests/parity/generators/<script>.py", "cases": [...]}

Each case is an object of the generator's own fields. An array of numbers is stored
as `{"f64le": "<base64>", "shape": [...]}`: little-endian float64, exact, and a
quarter the size of decimal text. `f64(array)` makes one; tests decode it with
`numpy.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])`.
"""

from __future__ import annotations

import base64
import json
import sys
from pathlib import Path

import numpy as np

ROOT = Path(__file__).resolve().parents[3]


def f64(values) -> dict:
    a = np.ascontiguousarray(np.asarray(values, dtype="<f8"))
    return {"f64le": base64.b64encode(a.tobytes()).decode("ascii"), "shape": list(a.shape)}


def write(name: str, cases: list, generator: str, **header) -> Path:
    """`header`: further top-level fields the golden's readers need (a column legend, say)."""
    import manim

    if manim.__version__ != "0.20.1":
        sys.exit(f"goldens are made with Manim CE 0.20.1, not {manim.__version__}")
    out = ROOT / "tests" / "parity" / "goldens" / f"{name}.json"
    rel = Path(generator).resolve().relative_to(ROOT).as_posix()
    doc = {**header, "manim": "0.20.1", "generator": rel, "cases": cases}
    out.write_text(json.dumps(doc, indent=1, sort_keys=True) + "\n")
    return out
