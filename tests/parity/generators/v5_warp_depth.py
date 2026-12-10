"""Golden: Manim CE 0.20.1's warps of a shape at a depth, by a map that reads z, frame by
frame (C3 V5, M4; the runner and the golden's fields are `_v5.py`'s, the functions
`_v5_warps.py`'s). Manim hands each function a point's own z, here 2.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_warp_depth.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_warps import namespace as warps  # noqa: E402

DEEP = [["new", "s", "Square", {"side_length": 1.5}], ["do", "s", "shift", [[0.5, 0.25, 2.0]]]]
ONE = {"run_time": 1}


def case(name, cls, fn):
    return dict(name=name, frames=30, play="f", watch=["s"], add=["s"], extra=warps(),
                steps=DEEP + [["new", "h", fn], ["new", "f", cls, "$h", "$s", ONE]])


CASES = [
    case("Homotopy reading z, a square at z = 2", "Homotopy", "fn_sink"),
    case("ApplyPointwiseFunction reading z, a square at z = 2", "ApplyPointwiseFunction", "fn_tilt"),
    case("PhaseFlow reading z, a square at z = 2", "PhaseFlow", "fn_seep"),
]

if __name__ == "__main__":
    generate("v5_warp_depth", CASES, __file__)
