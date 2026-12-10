"""Golden: Manim CE 0.20.1's `Create` of a dashed shape, frame by frame (C3 V5; the
runner and the golden's fields are `_v5.py`'s). Manim's dashed shape has no points of its
own: its dashes are its members, drawn one after another under the lag.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_creation_dashed.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

# Five dashes of a line (Manim's count from a dash length: ceil(4 / 0.4 · 0.5)).
DASHED_LINE = [["new", "d", "DashedLine", [-2.0, 0.5, 0.0], [2.0, 0.5, 0.0], {"dash_length": 0.4}]]


def dashed(source: list, **kw) -> list:
    return source + [["new", "d", "DashedVMobject", "$s", kw]]


CIRCLE = [["new", "s", "Circle", {"radius": 1.2}], ["do", "s", "shift", [[0.5, -0.25, 0.0]]]]
ARC = [["new", "s", "Arc", {"radius": 1.5, "start_angle": 0.3, "angle": 2.5}]]
CURVE = [["new", "s", "CubicBezier", [-2.0, -1.0, 0.0], [-1.0, 1.5, 0.0], [1.0, -1.5, 0.0], [2.0, 1.0, 0.0]]]
RECTANGLE = [["new", "s", "Rectangle"]]
# Edits after dashing: Manim moves the dashes it cut (a shift can round a dash end that
# meets a joint to the other side of it, which its pieces never see). About the origin,
# where a dashed shape's centre (its dashes' box here, the path's in Palladion) is not.
ORIGIN = {"about_point": [0.0, 0.0, 0.0]}
EDITS = [["do", "d", "shift", [[2.0, 1.0, 0.0]]], ["do", "d", "rotate", [0.7], ORIGIN],
         ["do", "d", "scale", [1.3], ORIGIN]]
SQUARE = [["new", "sq", "Square", {"side_length": 1.0}], ["do", "sq", "shift", [[-3.0, 0.0, 0.0]]]]
LIN = [["new", "lin", "rate_linear"]]


def case(name, frames, steps, cls, subject="$d", watch=("d",), add=(), **kw):
    return dict(name=name, frames=frames, play="x", watch=list(watch), add=list(add),
                steps=steps + [["new", "x", cls, subject, kw]])


CASES = [
    case("Create a DashedLine: five dashes one after another", 30, DASHED_LINE, "Create"),
    case("Create a dashed circle, dashes by proportion of curves", 30, dashed(CIRCLE, num_dashes=8,
                                                                             equal_lengths=False), "Create"),
    # Equal lengths: Manim places the dashes by its ten-chord estimate of each curve's
    # length, the engine by exact arc length (V4's named difference at the dash ends).
    case("Create a dashed circle, dashes of equal length", 30, dashed(CIRCLE, num_dashes=8), "Create"),
    case("Create a dashed open arc, by proportion, an offset", 30,
         dashed(ARC, num_dashes=6, dashed_ratio=0.6, dash_offset=0.25, equal_lengths=False), "Create"),
    case("Create a dashed open curve, dashes of equal length", 30, dashed(CURVE, num_dashes=7), "Create"),
    # Uncreate undraws each dash to its own start, the first first: one dash is one range.
    case("Uncreate a shape of one dash", 30, dashed(ARC, num_dashes=1, dashed_ratio=0.6, equal_lengths=False),
         "Uncreate", add=("d",)),
    # Moved after dashing: at construction here; the test also plays them as an animation
    # before the Create, whose end state Manim's steps make.
    case("Create a dashed Rectangle shifted after dashing", 30,
         dashed(RECTANGLE, num_dashes=3) + [["do", "d", "shift", [[2.0, 1.0, 0.0]]]], "Create"),
    case("Create a dashed Rectangle moved, turned and scaled after dashing", 30,
         dashed(RECTANGLE, num_dashes=3) + EDITS, "Create"),
    case("Create a dashed circle of equal length dashes moved, turned and scaled after dashing", 30,
         dashed(CIRCLE, num_dashes=8) + EDITS, "Create"),
    case("Create a dashed open curve of equal length dashes moved, turned and scaled after dashing", 30,
         dashed(CURVE, num_dashes=7) + EDITS, "Create"),
    # A lag of 2 over a square and five dashes: each member drawn alone, a pause between.
    case("Create a square and a DashedLine with a lag of 2, linear", 45,
         SQUARE + DASHED_LINE + LIN + [["new", "g", "VGroup", "$sq", "$d"]], "Create", subject="$g",
         watch=("sq", "d"), run_time=1.5, lag_ratio=2, rate_func="$lin"),
]

if __name__ == "__main__":
    generate("v5_creation_dashed", CASES, __file__)
