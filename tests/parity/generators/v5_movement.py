"""Golden: Manim CE 0.20.1's movement animations, frame by frame (C3 V5; the runner and
the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_movement.py

`MoveAlongPath` reads the path as it is at each frame: the cases with a group play the
animation that moves the path first, so Manim's subject reads the path of the same
frame (a group interpolates its members in order).
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import numpy as np  # noqa: E402

from _v5 import generate  # noqa: E402

RING = [[math.cos(t) * 1.3 + 0.2, math.sin(t) * 0.8 - 0.1, 0.0] for t in np.linspace(0, 2 * math.pi, 9)]
RING[-1] = RING[0]
CORNERS = [[-2.0, -1.0, 0.0], [1.0, -1.0, 0.0], [1.0, -1.0, 0.0], [1.0, -0.5, 0.0], [-1.0, 1.0, 0.0]]

DOT = [["new", "dot", "Dot"], ["do", "dot", "shift", [[0.3, 1.2, 0.0]]]]
SQUARE = [["new", "sq", "Square", {"side_length": 0.5}], ["do", "sq", "shift", [[-1.0, 1.0, 0.0]]]]
LINE = [["new", "line", "Line", [-2.0, -1.0, 0.0], [2.0, 1.0, 0.0]]]
RINGED = [["new", "ring", "VMobject"], ["do", "ring", "set_points_smoothly", [RING]]]
CORNERED = [["new", "corners", "VMobject"], ["do", "corners", "set_points_as_corners", [CORNERS]]]
ARC = [["new", "arc", "Arc", {"radius": 1.5, "start_angle": 0.3, "angle": 2.5}],
       ["do", "arc", "shift", [[0.5, -0.5, 0.0]]]]
PAIR = [["new", "a", "Square", {"side_length": 0.6}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
        ["new", "b", "Circle", {"radius": 0.3}], ["do", "b", "shift", [[-1.0, -0.5, 0.0]]],
        ["new", "g", "VGroup", "$a", "$b"]]

CASES = [
    dict(name="A dot along a line by the defaults", frames=30, play="m", watch=["dot"], add=["dot", "line"],
         steps=DOT + LINE + [["new", "m", "MoveAlongPath", "$dot", "$line"]]),
    dict(name="A square along a smooth ring off the scene, linear, in two seconds", frames=60, play="m",
         watch=["sq"], add=["sq"], steps=SQUARE + RINGED + [
             ["new", "lin", "rate_linear"],
             ["new", "m", "MoveAlongPath", "$sq", "$ring", {"run_time": 2, "rate_func": "$lin"}]]),
    dict(name="Along corners of unequal sides, one of no length, there and back", frames=45, play="m",
         watch=["dot"], add=["dot", "corners"], steps=DOT + CORNERED + [
             ["new", "tb", "rate_there_and_back"],
             ["new", "m", "MoveAlongPath", "$dot", "$corners", {"run_time": 1.5, "rate_func": "$tb"}]]),
    dict(name="A group about its one centre along an arc, rushing in", frames=30, play="m", watch=["g"],
         add=["g", "arc"], steps=PAIR + ARC + [
             ["new", "ri", "rate_rush_into"],
             ["new", "m", "MoveAlongPath", "$g", "$arc", {"rate_func": "$ri"}]]),
    dict(name="A member of a group at the root along a line", frames=30, play="m", watch=["g"], add=["g", "line"],
         steps=PAIR + LINE + [["new", "m", "MoveAlongPath", "$a", "$line"]]),
    dict(name="Along a ring the timeline turns beside it", frames=30, play="grp", watch=["dot", "ring"],
         add=["dot", "ring"], steps=DOT + RINGED + [
             ["new", "lin", "rate_linear"],
             ["new", "r", "Rotate", "$ring", {"angle": 1.2, "about_point": [0.5, 0.5, 0.0]}],
             ["new", "m", "MoveAlongPath", "$dot", "$ring", {"rate_func": "$lin"}],
             ["new", "grp", "AnimationGroup", "$r", "$m"]]),
    dict(name="Along corners the timeline stretches and moves beside it", frames=30, play="grp",
         watch=["dot", "corners"], add=["dot", "corners"], steps=DOT + CORNERED + [
             ["let", "chain", "corners", "animate", []],
             ["let", "chain", "chain", "stretch", [2.0, 0]],
             ["let", "chain", "chain", "shift", [[0.0, 0.5, 0.0]]],
             ["new", "m", "MoveAlongPath", "$dot", "$corners"],
             ["new", "grp", "AnimationGroup", "$chain", "$m"]]),
]

if __name__ == "__main__":
    generate("v5_movement", CASES, __file__)
