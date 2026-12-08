"""Golden: Manim CE 0.20.1's surrounding and background rectangles, cross and underline
(`manim/mobject/geometry/shape_matchers.py`), and its screen rectangles
(`manim/mobject/frame.py`; C3 V4, done-means 1). Each sized around composed targets: one
shape, several, a group, with every constructor parameter changed.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_shape_matchers.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import built, do, get, let, new, run_cases  # noqa: E402

RED, GREEN = "#FC6255", "#83C167"
TARGETS = [new("c", "Circle", radius=0.6), do("c", "shift", [[-1.0, 0.5, 0.0]]),
           new("t", "Triangle"), do("t", "rotate", [0.3]), do("t", "shift", [[1.5, -0.5, 0.0]]),
           new("b", "VMobject"), do("b", "start_new_path", [[0.0, 0.0, 0.0]]),
           do("b", "add_cubic_bezier_curve_to", [[0.4, 2.2, 0.0], [1.7, -1.6, 0.0], [2.0, 0.3, 0.0]])]

CASES = [
    ("SurroundingRectangle default", [*TARGETS, new("m", "SurroundingRectangle", "$c")]),
    ("SurroundingRectangle of several", [*TARGETS, new("m", "SurroundingRectangle", "$c", "$t", buff=0.3)]),
    ("SurroundingRectangle of a bowed cubic", [*TARGETS, new("m", "SurroundingRectangle", "$b")]),
    ("SurroundingRectangle of a group", [*TARGETS, new("g", "VGroup", "$c", "$b"),
                                         new("m", "SurroundingRectangle", "$g", buff=[0.1, 0.4])]),
    ("SurroundingRectangle rounded and styled", [*TARGETS, new("m", "SurroundingRectangle", "$t", corner_radius=0.2,
                                                               color=RED, stroke_width=2, fill_opacity=0.2)]),
    ("SurroundingRectangle of nothing", [new("m", "SurroundingRectangle")]),
    ("SurroundingRectangle refuses a point", [new("m", "SurroundingRectangle", [1.0, 0.0, 0.0])]),
    ("BackgroundRectangle default", [*TARGETS, new("m", "BackgroundRectangle", "$c"),
                                     get("m", "original_fill_opacity")]),
    ("BackgroundRectangle styled", [*TARGETS, new("m", "BackgroundRectangle", "$t", "$b", color=GREEN,
                                                  fill_opacity=0.4, buff=0.2, stroke_width=3, stroke_opacity=1)]),
    ("BackgroundRectangle set_style", [*TARGETS, new("m", "BackgroundRectangle", "$c"),
                                       do("m", "set_style", [0.3], {"stroke_color": RED})]),
    ("BackgroundRectangle partial", [*TARGETS, new("m", "BackgroundRectangle", "$c"),
                                     let("p", "m", "get_subcurve", [0, 0.5]), get("p", "original_fill_opacity")]),
    ("Cross default", [new("m", "Cross")]),
    ("Cross over a shape", [*TARGETS, new("m", "Cross", "$t"), new("n", "Cross", "$b", stroke_color=GREEN,
                                                                   stroke_width=2, scale_factor=0.5)]),
    ("Underline", [*TARGETS, new("m", "Underline", "$t"), new("n", "Underline", "$b", buff=0.3, color=RED)]),
    ("ScreenRectangle default", [new("m", "ScreenRectangle"), get("m", "aspect_ratio")]),
    ("ScreenRectangle sized", [new("m", "ScreenRectangle", aspect_ratio=4 / 3, height=2.0, color=RED),
                               ["do", "m", "set", [], {"aspect_ratio": 2.0}], get("m", "aspect_ratio")]),
    ("FullScreenRectangle", built("FullScreenRectangle", reads=("width", "height"))),
    ("FullScreenRectangle styled", built("FullScreenRectangle", color=GREEN, fill_opacity=0.5)),
]


if __name__ == "__main__":
    print(run_cases("v4_shape_matchers", CASES, __file__))
