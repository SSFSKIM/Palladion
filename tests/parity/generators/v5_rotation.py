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
    # Out of the plane: Manim's arcs about the axis through the point are a turn in space.
    dict(name="Rotate about UP through a point: out of the plane", frames=30, play="r", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "r", "Rotate", "$sq", {"angle": 1.0, "axis": [0.0, 1.0, 0.0],
                                                         "about_point": [0.0, 0.0, 0.5]}]]),
    dict(name="Rotate about an oblique axis, half a turn about the centre", frames=30, play="r", watch=["sq"],
         add=["sq"], steps=SQUARE + [["new", "r", "Rotate", "$sq", {"axis": [1.0, 2.0, 0.5]}]]),
    dict(name="Rotate a group about RIGHT, linear", frames=30, play="r", watch=["g"], add=["g"], steps=PAIR + [
        ["new", "lin", "rate_linear"],
        ["new", "r", "Rotate", "$g", {"angle": -2.5, "axis": [1.0, 0.0, 0.0], "rate_func": "$lin"}]]),
    dict(name="Rotate about IN: the plane's own turn, clockwise", frames=30, play="r", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "r", "Rotate", "$sq", {"angle": 1.0, "axis": [0.0, 0.0, -1.0]}]]),
    dict(name="Rotating by its defaults: a whole turn in five seconds, linear", frames=150, play="r", watch=["sq"],
         add=["sq"], steps=SQUARE + [["new", "r", "Rotating", "$sq"]]),
    dict(name="Rotating about a point, smooth, in a second", frames=30, play="r", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "sm", "rate_smooth"], ["new", "r", "Rotating", "$sq", {
             "angle": 2.0, "about_point": [-1.0, 0.0, 0.0], "run_time": 1, "rate_func": "$sm"}]]),
    dict(name="Rotating a group about an edge of its box", frames=30, play="r", watch=["g"], add=["g"], steps=PAIR + [
        ["new", "r", "Rotating", "$g", {"angle": 3.0, "about_edge": [1.0, 1.0, 0.0], "run_time": 1}]]),
    dict(name="Rotating out of the plane, about an oblique axis", frames=30, play="r", watch=["sq"], add=["sq"],
         steps=SQUARE + [["new", "r", "Rotating", "$sq", {"angle": 4.0, "axis": [1.0, 1.0, 0.0], "run_time": 1}]]),
    dict(name="Rotating a group under a lag: Manim's turn takes none", frames=30, play="r", watch=["g"], add=["g"],
         steps=PAIR + [["new", "r", "Rotating", "$g", {"angle": 2.0, "run_time": 1, "lag_ratio": 0.5}]]),
]

if __name__ == "__main__":
    generate("v5_rotation", CASES, __file__)
