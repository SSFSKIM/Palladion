"""Golden: Manim CE 0.20.1's lines, arrows, vectors, elbows and angles
(`manim/mobject/geometry/line.py`; C3 V4, done-means 1). The sweep is registered here:
each constructor parameter at its default and at values that change the construction's
branch (`buff` larger than the line, a curved line, mobjects as ends, an arrow short
enough to shrink its tip and stroke, each tip shape at both ends, each quadrant of an
angle), and the reads and edits the classes define. `DashedLine` is the second
milestone's.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_line.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import built, do, get, let, new, run_cases  # noqa: E402

RED, GREEN = "#FC6255", "#83C167"
TIPS = ["ArrowTriangleTip", "ArrowTriangleFilledTip", "ArrowCircleTip", "ArrowCircleFilledTip", "ArrowSquareTip",
        "ArrowSquareFilledTip", "StealthTip"]
LINE_READS = ("get_start", "get_end", "get_length", "get_vector", "get_unit_vector", "get_angle", "get_slope",
              ("get_projection", [[1.0, 2.0, 0.0]]), "get_arc_length")
A, B = [-1.5, -0.5, 0.0], [2.0, 1.0, 0.0]

CASES = [
    ("Line default", built("Line", reads=LINE_READS)),
    ("Line between points", built("Line", A, B, reads=LINE_READS)),
    ("Line vertical", built("Line", [0.0, -1.0, 0.0], [0.0, 2.0, 0.0], reads=LINE_READS)),
    ("Line pointing left", built("Line", [1.0, 0.5, 0.0], [-2.0, 0.0, 0.0], reads=LINE_READS)),
    ("Line out of the plane", built("Line", [0.0, 0.0, -1.0], [1.0, 2.0, 1.5], reads=("get_start", "get_end"))),
    ("Line with buff", built("Line", A, B, buff=0.4, reads=LINE_READS)),
    ("Line with buff larger than the line", built("Line", [0.0, 0.0, 0.0], [0.5, 0.0, 0.0], buff=0.3,
                                                  reads=("get_start", "get_end"))),
    ("Line with buff of exactly half", built("Line", [0.0, 0.0, 0.0], [1.0, 0.0, 0.0], buff=0.5)),
    ("Line with a path arc", built("Line", A, B, path_arc=1.2, reads=LINE_READS)),
    ("Line with a negative path arc and buff", built("Line", A, B, path_arc=-2.0, buff=0.5, reads=LINE_READS)),
    ("Line of no length", built("Line", [1.0, 1.0, 0.0], [1.0, 1.0, 0.0], reads=("get_start", "get_length"))),
    ("Line styled", built("Line", A, B, color=RED, stroke_width=9, stroke_opacity=0.5, z_index=3)),
    ("Line between mobjects", [
        new("c", "Circle", radius=0.5), do("c", "shift", [[-2.0, 0.0, 0.0]]),
        new("s", "Square", side_length=1.0), do("s", "shift", [[2.0, 1.0, 0.0]]),
        new("m", "Line", "$c", "$s"), new("n", "Line", "$c", [0.0, 2.0, 0.0], buff=0.1),
        new("p", "Line", [0.0, -2.0, 0.0], "$s", path_arc=0.5)]),
    ("Line edits", [
        new("m", "Line", A, B), do("m", "set_angle", [1.0]), get("m", "get_angle"),
        do("m", "set_angle", [-2.0], {"about_point": [0.0, 0.0, 0.0]}), do("m", "set_length", [3.0]),
        get("m", "get_length"), do("m", "put_start_and_end_on", [[0.0, 0.0, 0.0], [1.0, -2.0, 0.0]]),
        get("m", "get_start_and_end"), do("m", "set_path_arc", [0.8]), get("m", "get_num_curves")]),
    ("Line put_start_and_end_on from no length", [
        new("m", "Line", [1.0, 1.0, 0.0], [1.0, 1.0, 0.0]),
        do("m", "put_start_and_end_on", [[0.0, 0.0, 0.0], [2.0, 1.0, 0.0]])]),
    ("Line set_points_by_ends", [new("m", "Line"), do("m", "set_points_by_ends", [A, B], {"buff": 0.2,
                                                                                          "path_arc": 0.4})]),
    ("TangentLine", [new("c", "Circle", radius=2.0), new("m", "TangentLine", "$c", 0.3),
                     new("n", "TangentLine", "$c", 0.0, length=3.0, color=RED),
                     new("p", "TangentLine", "$c", 0.8, d_alpha=0.01)]),
    ("TangentLine on a polygon", [new("t", "Polygon", [0.0, 0.0, 0.0], [3.0, 0.0, 0.0], [1.0, 2.0, 0.0]),
                                  new("m", "TangentLine", "$t", 0.5, length=2.0)]),
    ("Elbow default", built("Elbow")),
    ("Elbow turned", built("Elbow", width=0.5, angle=2.0, color=RED)),
    ("Arrow default", built("Arrow", reads=("get_start", "get_end", "get_length", "get_default_tip_length",
                                            "get_normal_vector", "get_tip"))),
    ("Arrow between points", built("Arrow", A, B, reads=("get_end", "get_angle"))),
    ("Arrow short: tip and stroke shrink", built("Arrow", [0.0, 0.0, 0.0], [0.9, 0.3, 0.0],
                                                 reads=("get_default_tip_length", "get_stroke_width"))),
    ("Arrow shorter than its buff", built("Arrow", [0.0, 0.0, 0.0], [0.3, 0.0, 0.0])),
    ("Arrow buff zero, ratios", built("Arrow", A, B, buff=0.0, max_tip_length_to_length_ratio=0.1,
                                      max_stroke_width_to_length_ratio=1.0)),
    ("Arrow styled", built("Arrow", A, B, stroke_width=3, color=GREEN, tip_length=0.2)),
    ("Arrow curved", built("Arrow", A, B, path_arc=1.5, reads=("get_end",))),
    ("Arrow out of the plane", built("Arrow", [0.0, 0.0, 0.0], [1.0, 1.0, 1.0])),
    ("Arrow scaled, tips kept", [new("m", "Arrow", A, B), do("m", "scale", [0.5]), get("m", "get_stroke_width"),
                                 do("m", "scale", [3.0], {"about_point": [0.0, 0.0, 0.0]})]),
    ("Arrow scaled with its tips", [new("m", "Arrow", A, B), do("m", "scale", [0.5], {"scale_tips": True}),
                                    get("m", "get_stroke_width")]),
    ("Arrow reset_normal_vector", [new("m", "Arrow", A, B), do("m", "reset_normal_vector"),
                                   get("m", "normal_vector")]),
    ("Vector default", built("Vector")),
    ("Vector 2D direction", built("Vector", [1.0, 2.0], reads=("get_end",))),
    ("Vector buff", built("Vector", [-2.0, 1.0, 0.0], buff=0.3, color=RED)),
    ("DoubleArrow default", built("DoubleArrow", A, B, reads=("get_start", "get_end"))),
    ("DoubleArrow short", built("DoubleArrow", [0.0, 0.0, 0.0], [1.0, 0.0, 0.0])),
]
for tip in TIPS:
    CASES.append((f"Arrow tip {tip}", [new("cls", "ClassRef", tip), new("m", "Arrow", A, B, tip_shape="$cls")]))
    CASES.append((f"DoubleArrow tips {tip}", [
        new("cls", "ClassRef", tip), new("m", "DoubleArrow", A, B, tip_shape_start="$cls"),
        new("n", "DoubleArrow", B, A, tip_shape_end="$cls", tip_shape_start="$cls")]))

# The copies Manim's animations take of an arrow with its own `scale` (GrowFromCenter's
# and GrowFromEdge's start, `scale(0)` then a move; Indicate's target): the line scaled,
# its stroke set from its length, the tips kept at their size and put back.
SCALED_COPIES = [(0.0, {}), (0.5, {}), (1.2, {}), (2.5, {"about_point": [1.0, -1.0, 0.0]}),
                 (0.0, {"about_edge": [-1.0, 0.0, 0.0]}), (1.2, {"scale_tips": True})]
for cls, ends in (("Arrow", (A, B)), ("DoubleArrow", (A, B)), ("Arrow", ([0.0, 0.0, 0.0], [0.9, 0.3, 0.0]))):
    for k, kw in SCALED_COPIES:
        if cls == "DoubleArrow" and k == 0:
            # Its second tip reads the point line's length to the first tip as 0 or a rounding,
            # by the platform's arithmetic, and on a rounding pulls the line out to its base:
            # Manim's result is not one answer across machines (`Arrow._scale_parts`).
            continue
        what = ", ".join(f"{key}={val}" for key, val in kw.items())
        short = " short" if ends[1][0] < 1 else ""
        CASES.append((f"{cls}{short} copy scaled by {k}{', ' + what if what else ''}", [
            new("m", cls, *ends), let("c", "m", "copy"), do("c", "scale", [k], kw), get("c", "get_stroke_width"),
            get("c", "get_start"), get("c", "get_end")]))
CASES.append(("Arrow copy scaled by 0, moved to the arrow's centre", [
    new("m", "Arrow", A, B), let("c", "m", "copy"), do("c", "scale", [0.0]), let("p", "m", "get_center"),
    do("c", "move_to", ["$p"])]))

L1 = (["new", "l1", "Line", [-2.0, -1.0, 0.0], [2.0, 1.0, 0.0]],
      ["new", "l2", "Line", [-1.0, 2.0, 0.0], [1.0, -2.0, 0.0]])
for q in ([1, 1], [1, -1], [-1, 1], [-1, -1]):
    CASES.append((f"Angle quadrant {q}", [*L1, new("m", "Angle", "$l1", "$l2", quadrant=q),
                                          new("o", "Angle", "$l1", "$l2", quadrant=q, other_angle=True),
                                          get("m", "get_value"), get("o", "get_value", [], {"degrees": True})]))
CASES += [
    ("Angle radius, dot and style", [*L1, new("m", "Angle", "$l1", "$l2", radius=0.8, dot=True, color=RED),
                                     new("n", "Angle", "$l1", "$l2", dot=True, dot_radius=0.05, dot_distance=0.3,
                                         dot_color=GREEN, quadrant=[-1, 1])]),
    ("Angle of short lines", [new("a", "Line", [0.0, 0.0, 0.0], [0.5, 0.0, 0.0]),
                              new("b", "Line", [0.0, 0.0, 0.0], [0.2, 0.7, 0.0]), new("m", "Angle", "$a", "$b"),
                              get("m", "get_lines")]),
    ("Angle elbow", [*L1, new("m", "Angle", "$l1", "$l2", elbow=True),
                     new("n", "Angle", "$l1", "$l2", elbow=True, radius=0.5, quadrant=[-1, 1])]),
    ("Angle of parallel lines", [new("a", "Line", [0.0, 0.0, 0.0], [1.0, 0.0, 0.0]),
                                 new("b", "Line", [0.0, 1.0, 0.0], [1.0, 1.0, 0.0]), new("m", "Angle", "$a", "$b")]),
    ("Angle from_three_points", [*L1,
                                 new("base", "Angle", "$l1", "$l2"),
                                 let("m", "base", "from_three_points",
                                     [[2.0, 0.0, 0.0], [0.0, 0.0, 0.0], [1.0, 1.5, 0.0]], {"radius": 0.6,
                                                                                            "other_angle": True})]),
    ("RightAngle", [new("a", "Line", [-2.0, 0.0, 0.0], [2.0, 0.0, 0.0]),
                    new("b", "Line", [0.0, -2.0, 0.0], [0.0, 2.0, 0.0]), new("m", "RightAngle", "$a", "$b"),
                    new("n", "RightAngle", "$a", "$b", length=0.6, quadrant=[-1, -1], color=RED)]),
]


if __name__ == "__main__":
    print(run_cases("v4_line", CASES, __file__))
