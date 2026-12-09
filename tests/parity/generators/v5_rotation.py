"""Golden: Manim CE 0.20.1's rotation animations, frame by frame (C3 V5; the runner and
the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_rotation.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

SQUARE = [["new", "sq", "Square", {"side_length": 1.5}], ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
PAIR = [["new", "a", "Square", {"side_length": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
        ["new", "b", "Circle", {"radius": 0.75}], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
        ["new", "g", "VGroup", "$a", "$b"]]

CASES = [
    dict(name="Rotate about a point", frames=30, play="r", watch=["sq"], add=["sq"], steps=SQUARE + [
        ["new", "r", "Rotate", "$sq", {"angle": 2.0, "about_point": [1.0, -0.5, 0.0]}]]),
    dict(name="Rotate by its defaults: half a turn about the centre", frames=30, play="r", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "r", "Rotate", "$sq"]]),
    dict(name="Rotate a group about its one centre, clockwise, linear, in two seconds", frames=60, play="r",
         watch=["g"], add=["g"], steps=PAIR + [
             ["new", "lin", "rate_linear"],
             ["new", "r", "Rotate", "$g", {"angle": -4.0, "run_time": 2, "rate_func": "$lin"}]]),
    dict(name="Rotate about an edge named: Manim turns about the centre all the same", frames=30, play="r",
         watch=["sq"], add=["sq"], steps=SQUARE + [
             ["new", "r", "Rotate", "$sq", {"angle": 1.0, "about_edge": [-1.0, 0.0, 0.0]}]]),
]

if __name__ == "__main__":
    generate("v5_rotation", CASES, __file__)
