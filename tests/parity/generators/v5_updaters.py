"""Golden: Manim CE 0.20.1's `UpdateFromFunc` and `MaintainPositionRelativeTo`
(`animation/updaters/update.py`), frame by frame (C3 V5; the runner and the golden's
fields are `_v5.py`'s). Each plays beside a move of the object it follows, in one
`AnimationGroup` (one play), listed after the move as a script lists them, so it reads
the move's frame. `test_updaters.py` writes the forms their diagnostics name (`always`,
and an expression of `.live` reads) and compares them with these frames.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_updaters.py

A program's `follower(mob)` is the update function `lambda m: m.next_to(mob, UP)`.
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

import manim  # noqa: E402
from _v5 import generate  # noqa: E402


def follower(mob):
    return lambda m: m.next_to(mob, manim.UP)


EXTRA = {"follower": follower}

# The followed square, and its move: a shift and a scale, linear, in one second.
SQUARE = [["new", "sq", "Square", {"side_length": 1.0, "fill_opacity": 0.5}],
          ["do", "sq", "shift", [[-2.0, -1.0, 0.0]]],
          ["new", "lin", "rate_linear"]]
MOVE = [["let", "sb", "sq", "animate", [], {"rate_func": "$lin"}], ["let", "s1", "sb", "shift", [[3.0, 1.0, 0.0]]],
        ["let", "mv", "s1", "scale", [0.5]]]
ABOVE = [["new", "dot", "Circle", {"radius": 0.2}], ["do", "dot", "next_to", ["$sq", [0.0, 1.0, 0.0]]]]
BESIDE = [["new", "dot", "Circle", {"radius": 0.2}], ["do", "dot", "shift", [[-0.5, 0.75, 0.0]]]]


def case(name, steps):
    return dict(name=name, frames=30, play="g", watch=["sq", "dot"], add=["sq", "dot"], steps=steps, extra=EXTRA)


CASES = [
    case("UpdateFromFunc keeping a circle next to a square that moves",
         SQUARE + ABOVE + MOVE + [["new", "fn", "follower", "$sq"], ["new", "u", "UpdateFromFunc", "$dot", "$fn"],
                                  ["new", "g", "AnimationGroup", "$mv", "$u"]]),
    case("MaintainPositionRelativeTo keeping a circle's offset from a square that moves",
         SQUARE + BESIDE + MOVE + [["new", "u", "MaintainPositionRelativeTo", "$dot", "$sq"],
                                   ["new", "g", "AnimationGroup", "$mv", "$u"]]),
]

if __name__ == "__main__":
    generate("v5_updaters", CASES, __file__)
