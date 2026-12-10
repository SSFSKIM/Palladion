"""Golden: Manim CE 0.20.1's growing animations, frame by frame (C3 V5; the runner and
the golden's fields are `_v5.py`'s).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_growing.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402

# A square with a fill at half opacity and a coloured stroke: a point colour blends both.
SQUARE = [["new", "sq", "Square", {"side_length": 1.5, "fill_opacity": 0.5, "stroke_width": 6}],
          ["do", "sq", "set_fill", [{"color": "#58C4DD"}]], ["do", "sq", "set_stroke", [{"color": "#FC6255"}]],
          ["do", "sq", "shift", [[1.0, 0.5, 0.0]]]]
# Members on different objects, of different colours: one centre, one edge for the group.
PAIR = [["new", "a", "Square", {"side_length": 1.0, "fill_opacity": 1.0}], ["do", "a", "shift", [[-2.0, 0.5, 0.0]]],
        ["new", "b", "Triangle"], ["do", "b", "shift", [[1.5, -1.0, 0.0]]],
        ["new", "g", "VGroup", "$a", "$b"]]
DOT = [["new", "d", "Dot", {"point": [-3.0, 2.0, 0.0]}]]
ARROW = [["new", "ar", "Arrow", [-1.0, -1.0, 0.0], [2.0, 1.0, 0.0]]]
# Short enough that its stroke is thinned by its length (5 x 0.6 = 3 < 6).
SHORT = [["new", "ar", "Arrow", [0.5, -0.5, 0.0], [0.5, 0.1, 0.0], {"buff": 0}]]
LINEAR = [["new", "lin", "rate_linear"]]
YELLOW = {"color": "#FFFF00"}


def grow(name, cls, *args, frames=15, steps=SQUARE, subject="$sq", watch=("sq",), add=(), **kw):
    kw.setdefault("run_time", frames / 30)
    return dict(name=name, frames=frames, play="go", watch=list(watch), add=list(add),
                steps=steps + [["new", "go", cls, subject, *args, kw]])


CASES = [
    dict(name="GrowFromPoint from a point", frames=30, play="go", watch=["sq"],
         steps=SQUARE + [["new", "go", "GrowFromPoint", "$sq", [-2.0, 1.0, 0.0]]]),
    grow("GrowFromPoint from a mobject's place, from a point colour, linear", "GrowFromPoint", "$d",
         steps=SQUARE + DOT + LINEAR, add=["d"], point_color=YELLOW, rate_func="$lin"),
    grow("GrowFromPoint of a group under a lag", "GrowFromPoint", [0.0, -2.0, 0.0], frames=30, steps=PAIR,
         subject="$g", watch=("g",), lag_ratio=0.5),
    dict(name="GrowFromCenter by its defaults", frames=30, play="go", watch=["sq"],
         steps=SQUARE + [["new", "go", "GrowFromCenter", "$sq"]]),
    grow("GrowFromCenter of a group: one centre, from a point colour", "GrowFromCenter", steps=PAIR, subject="$g",
         watch=("g",), point_color=YELLOW),
    grow("GrowFromEdge from the bottom", "GrowFromEdge", [0.0, -1.0, 0.0]),
    grow("GrowFromEdge of a group from a corner, linear", "GrowFromEdge", [1.0, 1.0, 0.0], steps=PAIR + LINEAR,
         subject="$g", watch=("g",), rate_func="$lin"),
    dict(name="GrowArrow by its defaults", frames=30, play="go", watch=["ar"],
         steps=ARROW + [["new", "go", "GrowArrow", "$ar"]]),
    grow("GrowArrow of a short arrow, from a point colour", "GrowArrow", steps=SHORT, subject="$ar", watch=("ar",),
         point_color=YELLOW),
    dict(name="SpinInFromNothing by its defaults", frames=30, play="go", watch=["sq"],
         steps=SQUARE + [["new", "go", "SpinInFromNothing", "$sq"]]),
    grow("SpinInFromNothing a full turn back, from a point colour", "SpinInFromNothing", frames=30,
         angle=-6.283185307179586, point_color=YELLOW),
    grow("SpinInFromNothing of a group: one centre, linear", "SpinInFromNothing", steps=PAIR + LINEAR, subject="$g",
         watch=("g",), angle=2.0, rate_func="$lin"),
    grow("SpinInFromNothing of a group under a lag", "SpinInFromNothing", frames=30, steps=PAIR, subject="$g",
         watch=("g",), lag_ratio=0.5),
    grow("SpinInFromNothing by an angle under Manim's straight threshold", "SpinInFromNothing", angle=0.005),
]

if __name__ == "__main__":
    generate("v5_growing", CASES, __file__)
