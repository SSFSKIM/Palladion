"""Golden: Manim CE 0.20.1's creation animations, frame by frame (C3 V5; the runner and
the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_creation.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

SQUARE = [["new", "sq", "Square", {"side_length": 1.5}], ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
THREE = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
         ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
         ["new", "c", "Triangle"],
         ["new", "g", "VGroup", "$a", "$b", "$c"]]

CASES = [
    dict(name="Create a square", frames=30, play="c", watch=["sq"], steps=SQUARE + [["new", "c", "Create", "$sq"]]),
    dict(name="Create a group: one member after another (lag ratio 1)", frames=60, play="c", watch=["g"],
         steps=THREE + [["new", "c", "Create", "$g", {"run_time": 2}]]),
    dict(name="Create a group with a lag of a quarter, linear", frames=45, play="c", watch=["g"], steps=THREE + [
        ["new", "lin", "rate_linear"],
        ["new", "c", "Create", "$g", {"run_time": 1.5, "lag_ratio": 0.25, "rate_func": "$lin"}]]),
]

if __name__ == "__main__":
    generate("v5_creation", CASES, __file__)
