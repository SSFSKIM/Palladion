"""Golden: Manim CE 0.20.1's `DashedLine` (`manim/mobject/geometry/line.py`) and
`DashedVMobject` (`manim/mobject/types/vectorized_mobject.py`; C3 V4, M2). The sweep is
registered here: each constructor parameter at its default and at values that change
the construction's branch (a dash length longer than the line and the floor of two
dashes, ratios 0 and 1, one dash and none, offsets inside a period, past one and
negative, equal lengths off, open and closed paths, a path of two subpaths, a path with
tips, which Manim keeps whole), and the reads `DashedLine` answers from its dashes,
before and after tips are added and the line is moved.

Each dashed path is recorded by its dashes' control points (`tests/parity/v4_record.py`):
Palladion's are Manim's placement computed from the path it holds, with the parameters
its node gives the engine (`geometry/dashed.py`).

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_dashed.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import built, do, get, new, run_cases  # noqa: E402

RED, GREEN = "#FC6255", "#83C167"
A, B = [-2.0, -0.5, 0.0], [2.0, 1.0, 0.0]
LINE_READS = ("get_start", "get_end", "get_first_handle", "get_last_handle", "get_length", "get_vector",
              "get_unit_vector", "get_angle", ("get_projection", [[1.0, 2.0, 0.0]]))
STRAIGHT_BOX = ("get_center", "width", "height", "get_left", "get_top")
BOWED = [["new", "s", "VMobject"], ["do", "s", "start_new_path", [[0.0, 0.0, 0.0]]],
         ["do", "s", "add_cubic_bezier_curve_to", [[0.4, 2.2, 0.0], [1.7, -1.6, 0.0], [2.0, 0.3, 0.0]]],
         ["do", "s", "add_cubic_bezier_curve_to", [[2.5, 1.0, 0.0], [3.0, -1.0, 0.0], [3.5, 0.0, 0.0]]]]

CASES = [
    ("DashedLine default", built("DashedLine", reads=LINE_READS + STRAIGHT_BOX)),
    ("DashedLine between points", built("DashedLine", A, B, reads=LINE_READS + STRAIGHT_BOX)),
    ("DashedLine dash length", built("DashedLine", A, B, dash_length=0.3, reads=LINE_READS)),
    ("DashedLine dash length past the line", built("DashedLine", [0.0, 0.0, 0.0], [0.5, 0.0, 0.0],
                                                   dash_length=2.0, reads=LINE_READS)),
    ("DashedLine ratio", built("DashedLine", A, B, dashed_ratio=0.8, reads=LINE_READS)),
    ("DashedLine ratio 0", built("DashedLine", A, B, dashed_ratio=0.0, reads=("get_start", "get_end"))),
    ("DashedLine ratio 1", built("DashedLine", A, B, dashed_ratio=1.0, dash_length=0.5, reads=LINE_READS)),
    ("DashedLine buff", built("DashedLine", A, B, buff=0.5, reads=LINE_READS)),
    ("DashedLine curved", built("DashedLine", A, B, path_arc=1.3, reads=LINE_READS)),
    ("DashedLine curved the other way, buff", built("DashedLine", A, B, path_arc=-2.0, buff=0.3,
                                                    dash_length=0.2, reads=LINE_READS)),
    ("DashedLine out of the plane", built("DashedLine", [0.0, 0.0, -1.0], [1.0, 2.0, 1.5],
                                          reads=("get_start", "get_end", "get_first_handle"))),
    ("DashedLine styled", built("DashedLine", A, B, color=RED, stroke_width=7, stroke_opacity=0.5)),
    ("DashedLine between mobjects", [
        new("c", "Circle", radius=0.5), do("c", "shift", [[-2.0, 0.0, 0.0]]),
        new("q", "Square", side_length=1.0), do("q", "shift", [[2.0, 1.0, 0.0]]),
        new("m", "DashedLine", "$c", "$q", dash_length=0.2), get("m", "get_start"), get("m", "get_end")]),
    ("DashedLine with a tip", [new("m", "DashedLine", A, B), do("m", "add_tip"),
                               *(get("m", r) for r in ("get_start", "get_end", "get_first_handle",
                                                        "get_last_handle", "get_length"))]),
    ("DashedLine with tips at both ends", [
        new("sq", "ClassRef", "ArrowSquareTip"), new("m", "DashedLine", A, B, dash_length=0.25),
        do("m", "add_tip", [], {"tip_shape": "$sq"}), do("m", "add_tip", [], {"at_start": True}),
        get("m", "get_start"), get("m", "get_end"), get("m", "get_last_handle")]),
    ("DashedLine moved", [new("m", "DashedLine", A, B), do("m", "shift", [[0.5, -1.0, 0.0]]),
                          do("m", "rotate", [0.7]), do("m", "scale", [1.5]),
                          *(get("m", r) for r in ("get_start", "get_end", "get_first_handle", "get_angle"))]),
    ("DashedLine put_start_and_end_on", [new("m", "DashedLine", A, B),
                                         do("m", "put_start_and_end_on", [[0.0, 0.0, 0.0], [1.0, 3.0, 0.0]]),
                                         get("m", "get_start"), get("m", "get_end"), get("m", "get_length")]),
    ("DashedLine set_length and set_angle", [new("m", "DashedLine", A, B), do("m", "set_length", [2.0]),
                                             do("m", "set_angle", [-0.4]), get("m", "get_angle"),
                                             get("m", "get_length")]),
]

DVM = [
    ("circle", [new("s", "Circle", radius=1.5)]),
    ("arc", [new("s", "Arc", radius=1.2, angle=2.5, start_angle=0.4)]),
    ("square", [new("s", "Square", side_length=2.0, color=GREEN, fill_opacity=0.5)]),
    ("bowed path", BOWED),
    ("two subpaths", [new("s", "Polygram", [[0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 1.5, 0.0]],
                          [[3.0, 0.0, 0.0], [4.0, 0.0, 0.0], [4.0, 1.0, 0.0]])]),
    ("line", [new("s", "Line", A, B, stroke_width=3)]),
]
PARAMS = [
    ("default", {}),
    ("num_dashes 7", {"num_dashes": 7}),
    ("one dash", {"num_dashes": 1}),
    ("no dash", {"num_dashes": 0}),
    ("ratio 0.8", {"dashed_ratio": 0.8}),
    ("ratio 1", {"dashed_ratio": 1.0, "num_dashes": 4}),
    ("offset 0.3", {"dash_offset": 0.3, "num_dashes": 6}),
    ("offset 0.95", {"dash_offset": 0.95, "num_dashes": 5}),
    ("offset 1.7", {"dash_offset": 1.7}),
    ("negative offset", {"dash_offset": -0.4, "num_dashes": 8}),
    ("unequal lengths", {"equal_lengths": False, "num_dashes": 9}),
    ("unequal lengths, offset", {"equal_lengths": False, "dash_offset": 0.6, "dashed_ratio": 0.3}),
]
for shape, steps in DVM:
    for label, kwargs in PARAMS:
        CASES.append((f"DashedVMobject of a {shape}, {label}", [*steps, new("m", "DashedVMobject", "$s", **kwargs)]))
CASES += [
    ("DashedVMobject colour and style given", [new("s", "Circle"), new("m", "DashedVMobject", "$s", color=RED,
                                                                         stroke_width=9)]),
    ("DashedVMobject of an arrow keeps its tip", [new("s", "Arrow", A, B),
                                                  new("m", "DashedVMobject", "$s", num_dashes=6)]),
    ("DashedVMobject of a double arrow keeps its tips", [new("s", "DoubleArrow", A, B, buff=0.0),
                                                         new("m", "DashedVMobject", "$s", dash_offset=0.5)]),
    # Moved by a similarity about a given point, Manim's placed dashes and dashes placed on
    # the moved path agree (about its centre they differ: the centre of the dashes is not
    # the centre of the path, dashed.py). A stretch of a shape dashed by equal lengths is a
    # named difference (dashed.py); by proportion of curves the two agree.
    ("DashedVMobject moved", [new("s", "Circle"), new("m", "DashedVMobject", "$s"),
                              do("m", "shift", [[1.0, 1.0, 0.0]]),
                              do("m", "rotate", [0.4], {"about_point": [0.0, 0.0, 0.0]}),
                              do("m", "scale", [1.7], {"about_point": [0.5, -0.5, 0.0]})]),
    ("DashedVMobject of unequal lengths stretched", [
        new("s", "Circle"), new("m", "DashedVMobject", "$s", equal_lengths=False),
        do("m", "stretch", [2.0, 0])]),
]


if __name__ == "__main__":
    print(run_cases("v4_dashed", CASES, __file__))
