"""Golden: Manim CE 0.20.1's `ReplacementTransform` of single paths, frame by frame (C3
V5's morph pilot; the runner and the golden's fields are `_v5.py`'s).

Each case watches the source `a` and the target `b`: Manim interpolates the source's
points and style in place (`Transform.interpolate_submobject`, after `align_data` with a
copy of the target), then `clean_up_from_scene` puts the target in its place.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v5_transform_morph.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v5 import generate  # noqa: E402
from _v5_subjects import rate  # noqa: E402

BLUE, RED, YELLOW, GREEN = ({"color": c} for c in ("#58C4DD", "#FC6255", "#FFFF00", "#83C167"))

SQUARE_CIRCLE = [["new", "a", "Square"], ["new", "b", "Circle"]]
# A target that stands elsewhere and has another fill and stroke than the source.
DRESSED = [["new", "a", "Square", {"side_length": 1.5, "fill_opacity": 0.5, "stroke_width": 6}],
           ["do", "a", "set_fill", [BLUE]], ["do", "a", "set_stroke", [RED]], ["do", "a", "shift", [[-1.5, 0.5, 0.0]]],
           ["new", "b", "Circle", {"radius": 0.75, "fill_opacity": 1.0, "stroke_width": 2}],
           ["do", "b", "set_fill", [YELLOW]], ["do", "b", "set_stroke", [GREEN]],
           ["do", "b", "shift", [[1.5, -1.0, 0.0]]]]
# Eight curves into three: Manim subdivides the triangle's curves unevenly, by index.
CIRCLE_TRIANGLE = [["new", "a", "Circle", {"radius": 1.2}], ["do", "a", "shift", [[0.5, 0.25, 0.0]]],
                   ["new", "b", "Triangle"], ["do", "b", "shift", [[-1.0, -0.5, 0.0]]]]


def case(name, frames, steps, kwargs=None):
    return dict(name=name, frames=frames, play="f", watch=["a", "b"], add=["a"],
                steps=steps + [["new", "f", "ReplacementTransform", "$a", "$b", kwargs or {}]])


CASES = [
    case("a square into a circle by the defaults", 30, SQUARE_CIRCLE),
    case("along an arc of a quarter turn", 30, DRESSED, {"path_arc": 1.5707963267948966}),
    case("along an arc clockwise, of more than half a turn", 30, DRESSED, {"path_arc": -2.5}),
    case("along an arc of half a turn exactly", 30, DRESSED, {"path_arc": 3.141592653589793}),
    case("linear, in two seconds", 60, SQUARE_CIRCLE + rate("linear"), {"rate_func": "$linear", "run_time": 2}),
    case("there and back: ends where it began, then the target", 30, DRESSED + rate("there_and_back"),
         {"rate_func": "$there_and_back"}),
    case("into a target elsewhere with another fill and stroke", 30, DRESSED),
    case("a circle into a triangle: curves subdivided unevenly", 30, CIRCLE_TRIANGLE),
    # Manim takes the straight path below its threshold before it reads the axis.
    case("no arc, about RIGHT: the straight path, the axis unread", 30, DRESSED,
         {"path_arc": 0, "path_arc_axis": [1.0, 0.0, 0.0]}),
]

if __name__ == "__main__":
    generate("v5_transform_morph", CASES, __file__)
