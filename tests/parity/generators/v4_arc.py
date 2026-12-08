"""Golden: Manim CE 0.20.1's arcs, circles, dots, sectors and the tips of open paths
(`manim/mobject/geometry/arc.py`; C3 V4, done-means 1). The sweep is registered here:
each constructor parameter at its default and at values that change the construction's
branch, the tip behaviour on an arc (each shape, both ends, popped), and the reads the
classes define.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_arc.py
"""

from __future__ import annotations

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import built, do, get, new, run_cases  # noqa: E402

TAU = 2 * math.pi
O, R, U = [0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]
TIPS = ["ArrowTriangleTip", "ArrowTriangleFilledTip", "ArrowCircleTip", "ArrowCircleFilledTip", "ArrowSquareTip",
        "ArrowSquareFilledTip", "StealthTip"]
RED, GREEN = "#FC6255", "#83C167"  # Manim and Palladion both take hex strings


ARC_READS = ("get_arc_center", "stop_angle", "get_start", "get_end", "get_length", "get_first_handle",
             "get_last_handle", "has_tip", "has_start_tip")

CASES = [
    ("Arc default", built("Arc", reads=ARC_READS)),
    ("Arc radius 2.5", built("Arc", radius=2.5, reads=ARC_READS)),
    ("Arc radius None", built("Arc", radius=None, reads=ARC_READS)),
    ("Arc negative radius", built("Arc", radius=-1.5, reads=ARC_READS)),
    ("Arc negative start angle", built("Arc", start_angle=-1.0, angle=2.0, reads=ARC_READS)),
    ("Arc negative angle", built("Arc", angle=-2.0, reads=ARC_READS)),
    ("Arc past a turn", built("Arc", start_angle=0.5, angle=8.0, reads=ARC_READS)),
    ("Arc of a full turn", built("Arc", angle=TAU, reads=ARC_READS)),
    ("Arc of angle zero", built("Arc", angle=0.0, reads=("get_arc_center", "get_start", "get_end"))),
    ("Arc of 3 components", built("Arc", angle=2.5, num_components=3, reads=ARC_READS)),
    ("Arc of 2 components", built("Arc", angle=1.0, num_components=2, reads=ARC_READS)),
    ("Arc of 20 components", built("Arc", angle=-4.0, num_components=20, reads=ARC_READS)),
    ("Arc centred off the origin", built("Arc", radius=0.7, angle=3.0, arc_center=[1.0, -2.0, 0.0],
                                         reads=ARC_READS)),
    ("Arc centred off the plane", built("Arc", arc_center=[0.5, 0.5, 1.5], reads=("get_start", "get_end"))),
    ("Arc styled", built("Arc", color=RED, fill_opacity=0.4, stroke_width=7, z_index=2)),
    ("Arc styled by stroke and fill", built("Arc", fill_color=RED, stroke_color=GREEN, stroke_opacity=0.5,
                                            fill_opacity=1.0)),
    ("Arc tip_length and tip_style", [
        new("m", "Arc", radius=2.0, angle=2.0, tip_length=0.6, tip_style={"fill_opacity": 0.3, "stroke_width": 2}),
        do("m", "add_tip"), get("m", "get_end"), get("m", "get_tip")]),
    ("Arc move_arc_center_to", [new("m", "Arc", angle=2.0), do("m", "move_arc_center_to", [[2.0, 1.0, 0.0]]),
                                get("m", "get_arc_center")]),
    ("ArcBetweenPoints default", built("ArcBetweenPoints", [1.0, 0.0, 0.0], [-0.5, 2.0, 0.0],
                                       reads=("get_arc_center",))),
    ("ArcBetweenPoints negative angle", built("ArcBetweenPoints", [-1.0, -1.0, 0.0], [2.0, 0.5, 0.0], angle=-2.5,
                                             reads=("get_arc_center",))),
    ("ArcBetweenPoints angle past a half turn", built("ArcBetweenPoints", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0],
                                                     angle=5.0)),
    ("ArcBetweenPoints angle zero", built("ArcBetweenPoints", [0.0, 1.0, 0.0], [2.0, -1.0, 0.0], angle=0.0,
                                          reads=("get_start", "get_end"))),
    ("ArcBetweenPoints by radius", built("ArcBetweenPoints", [0.0, 0.0, 0.0], [2.0, 1.0, 0.0], radius=2.0,
                                         reads=("get_arc_center",))),
    ("ArcBetweenPoints by negative radius", built("ArcBetweenPoints", [0.0, 0.0, 0.0], [2.0, 1.0, 0.0],
                                                  radius=-2.0, reads=("get_arc_center",))),
    ("ArcBetweenPoints by radius of half the distance", built("ArcBetweenPoints", [-1.0, 0.0, 0.0],
                                                              [1.0, 0.0, 0.0], radius=1.0)),
    ("ArcBetweenPoints radius too small", built("ArcBetweenPoints", [0.0, 0.0, 0.0], [3.0, 0.0, 0.0], radius=1.0)),
    ("TangentialArc each corner", [
        new("l1", "Line", [-2.0, -1.0, 0.0], [2.0, 1.0, 0.0]), new("l2", "Line", [-1.0, 2.0, 0.0], [1.0, -2.0, 0.0]),
        new("a", "TangentialArc", "$l1", "$l2", 0.5), new("b", "TangentialArc", "$l1", "$l2", 0.5, corner=[-1, 1]),
        new("c", "TangentialArc", "$l1", "$l2", 0.8, corner=[1, -1]),
        new("d", "TangentialArc", "$l1", "$l2", 0.3, corner=[-1, -1])]),
    ("CurvedArrow default", built("CurvedArrow", [0.0, 0.0, 0.0], [2.0, 1.0, 0.0], reads=("get_end", "get_tip"))),
    ("CurvedArrow negative angle, tip shape", [
        new("sq", "ClassRef", "ArrowSquareTip"),
        new("m", "CurvedArrow", [0.0, 0.0, 0.0], [2.0, 1.0, 0.0], angle=-1.2, tip_shape="$sq", color=GREEN)]),
    ("CurvedDoubleArrow default", built("CurvedDoubleArrow", [-1.0, 0.0, 0.0], [1.5, 1.0, 0.0],
                                        reads=("get_start", "get_end"))),
    ("CurvedDoubleArrow tip shapes", [
        new("c", "ClassRef", "ArrowCircleFilledTip"), new("s", "ClassRef", "StealthTip"),
        new("m", "CurvedDoubleArrow", [-1.0, 0.0, 0.0], [1.5, 1.0, 0.0], tip_shape_start="$c", tip_shape_end="$s"),
        new("n", "CurvedDoubleArrow", [-1.0, 0.0, 0.0], [1.5, 1.0, 0.0], tip_shape="$c")]),
    ("Circle default", built("Circle", reads=("get_arc_center", "get_start", "get_end"))),
    ("Circle radius and colour", built("Circle", radius=1.7, color=GREEN, fill_opacity=0.5)),
    ("Circle point_at_angle", [new("m", "Circle", radius=2.0), get("m", "point_at_angle", [1.0]),
                               get("m", "point_at_angle", [-2.5]), get("m", "point_at_angle", [9.0]),
                               get("m", "point_at_angle", [0.0])]),
    ("Circle surround", [new("t", "Rectangle", width=3.0, height=1.0), new("m", "Circle"),
                         do("m", "surround", ["$t"]), new("n", "Circle"),
                         do("n", "surround", ["$t"], {"dim_to_match": 1, "stretch": True, "buffer_factor": 1.0})]),
    ("Circle from_three_points", [new("c", "Circle"), ["let", "m", "c", "from_three_points",
                                   [[0.0, 0.0, 0.0], [2.0, 0.5, 0.0], [1.0, 2.0, 0.0]], {"color": GREEN, "fill_opacity": 0.2}],
                                  get("m", "get_arc_center")]),
    ("Dot default", built("Dot")),
    ("Dot at a point", built("Dot", [1.5, -0.5, 0.0], radius=0.2, color=RED, stroke_width=2)),
    ("AnnotationDot default", built("AnnotationDot")),
    ("AnnotationDot styled", built("AnnotationDot", radius=0.3, stroke_width=2, stroke_color=RED,
                                   fill_color=GREEN, point=[1.0, 1.0, 0.0])),
    ("Ellipse default", built("Ellipse")),
    ("Ellipse tall", built("Ellipse", width=0.5, height=3.0, color=GREEN)),
    ("AnnularSector default", built("AnnularSector")),
    ("AnnularSector negative angle", built("AnnularSector", inner_radius=0.5, outer_radius=1.5, angle=-2.0,
                                           start_angle=1.0)),
    ("AnnularSector inner past outer", built("AnnularSector", inner_radius=2.0, outer_radius=1.0, angle=4.0)),
    ("AnnularSector past a turn", built("AnnularSector", angle=7.0, arc_center=[1.0, 1.0, 0.0])),
    ("Sector default", built("Sector")),
    ("Sector styled", built("Sector", radius=2.0, angle=-1.0, start_angle=0.5, color=RED, fill_opacity=0.5)),
    ("Annulus default", built("Annulus")),
    ("Annulus off centre", built("Annulus", inner_radius=0.3, outer_radius=0.9, arc_center=[1.0, -1.0, 0.0],
                                 mark_paths_closed=True)),
    ("CubicBezier", built("CubicBezier", [0.0, 0.0, 0.0], [0.4, 2.2, 0.0], [1.7, -1.6, 0.0], [2.0, 0.3, 0.0],
                          color=GREEN, stroke_width=3)),
    ("ArcPolygon default", built("ArcPolygon", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 1.5, 0.0])),
    ("ArcPolygon by radius", built("ArcPolygon", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 1.5, 0.0], radius=2.0)),
    ("ArcPolygon angle", built("ArcPolygon", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 1.5, 0.0], angle=-1.0,
                               color=RED)),
    ("ArcPolygon arc_config dict", built("ArcPolygon", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 1.5, 0.0],
                                         arc_config={"angle": 2.0, "stroke_width": 2})),
    ("ArcPolygon arc_config list", built("ArcPolygon", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [2.0, 2.0, 0.0],
                                         [0.0, 2.0, 0.0],
                                         arc_config=[{"radius": 1.5}, {"angle": -0.5}, {"angle": 0.0},
                                                     {"radius": -1.5, "color": GREEN}])),
    ("ArcPolygonFromArcs", [
        new("a", "ArcBetweenPoints", [2.0, 0.0, 0.0], [0.0, 2.0, 0.0], angle=1.0),
        new("b", "Arc", radius=1.0, start_angle=2.0, angle=1.5),
        new("c", "ArcBetweenPoints", [-1.5, -1.0, 0.0], [1.0, -1.0, 0.0], radius=2.0),
        new("m", "ArcPolygonFromArcs", "$a", "$b", "$c", fill_opacity=0.5)]),
    ("ArcPolygonFromArcs joined end to start", [
        new("a", "ArcBetweenPoints", [1.0, 0.0, 0.0], [0.0, 1.0, 0.0]),
        new("b", "ArcBetweenPoints", [0.0, 1.0, 0.0], [1.0, 0.0, 0.0]), new("m", "ArcPolygonFromArcs", "$a", "$b")]),
    ("ArcPolygonFromArcs refuses a line", [new("a", "Line"), new("m", "ArcPolygonFromArcs", "$a")]),
]

# The tip behaviour of an open path, on an arc: each shape at each end.
for i, tip in enumerate(TIPS):
    CASES.append((f"tip {tip} at the end", [
        new("cls", "ClassRef", tip), new("m", "Arc", radius=2.0, angle=1.5, start_angle=0.3),
        do("m", "add_tip", [], {"tip_shape": "$cls"}), get("m", "get_end"), get("m", "get_start"),
        get("m", "has_tip"), get("m", "get_tip"), get("m", "get_tips")]))
    CASES.append((f"tip {tip} at the start", [
        new("cls", "ClassRef", tip), new("m", "Arc", radius=1.5, angle=-2.0),
        do("m", "add_tip", [], {"tip_shape": "$cls", "at_start": True, "tip_length": 0.2 + 0.05 * i}),
        get("m", "get_start"), get("m", "has_start_tip"), get("m", "has_tip")]))
CASES += [
    ("tips at both ends, sized, then popped", [
        new("m", "Arc", radius=2.0, angle=2.0), do("m", "add_tip", [], {"tip_width": 0.5}),
        do("m", "add_tip", [], {"at_start": True, "tip_length": 0.15, "tip_width": 0.1}),
        get("m", "get_start_and_end"), ["let", "popped", "m", "pop_tips", []], get("m", "get_start_and_end"),
        get("m", "has_tip"), get("m", "get_tips")]),
    ("a tip given", [new("t", "ArrowCircleTip", length=0.4), new("m", "Arc", angle=-1.0),
                     do("m", "add_tip", [], {"tip": "$t"}), get("m", "get_end")]),
    ("create_tip and get_unpositioned_tip", [
        new("m", "Arc", radius=2.0), ["let", "t1", "m", "create_tip", [], {"at_start": True}],
        ["let", "t2", "m", "get_unpositioned_tip", [], {"tip_length": 0.2}], get("m", "get_default_tip_length")]),
    ("a tip on a path out of the plane", [
        new("m", "Arc", angle=1.0), do("m", "rotate", [0.6, [1.0, 0.0, 0.0]]), do("m", "add_tip"),
        get("m", "get_end")]),
    ("no tip to get", [new("m", "Arc"), get("m", "get_tip")]),
]


if __name__ == "__main__":
    print(run_cases("v4_arc", CASES, __file__))
