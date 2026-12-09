"""Golden: Manim CE 0.20.1's `Mobject.add_background_rectangle` (`manim/mobject/mobject.py`;
C3 V3): the rectangle around a plain shape and around a group, with the defaults and with
every parameter changed, and its place as the first member. Recorded with V4's runner
(`_v4.py`): each shape's family, so the rectangle's corners, fill colour and opacity,
and its order among the members.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v3_background_rectangle.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import do, get, new, run_cases  # noqa: E402

GREEN = "#83C167"
SHAPE = [new("s", "Triangle"), do("s", "rotate", [0.3]), do("s", "shift", [[1.5, -0.5, 0.0]])]
GROUP = [new("c", "Circle", radius=0.6), do("c", "shift", [[-1.0, 0.5, 0.0]]),
         new("b", "VMobject"), do("b", "start_new_path", [[0.0, 0.0, 0.0]]),
         do("b", "add_cubic_bezier_curve_to", [[0.4, 2.2, 0.0], [1.7, -1.6, 0.0], [2.0, 0.3, 0.0]]),
         new("g", "VGroup", "$c", "$b")]

CASES = [
    ("a shape, default", [*SHAPE, do("s", "add_background_rectangle"), get("s", "background_rectangle"),
                          get("s", "submobjects")]),
    ("a shape, styled", [*SHAPE, do("s", "add_background_rectangle", [], {"color": GREEN, "opacity": 0.4,
                                                                          "buff": 0.2, "corner_radius": 0.1}),
                         get("s", "background_rectangle")]),
    ("a group, default", [*GROUP, do("g", "add_background_rectangle"), get("g", "background_rectangle"),
                          get("g", "submobjects")]),
    ("a group, styled, added twice", [*GROUP, do("g", "add_background_rectangle", [], {"buff": [0.1, 0.3]}),
                                      do("g", "add_background_rectangle", [], {"color": GREEN, "opacity": 1.0}),
                                      get("g", "submobjects")]),
]


if __name__ == "__main__":
    print(run_cases("v3_background_rectangle", CASES, __file__))
