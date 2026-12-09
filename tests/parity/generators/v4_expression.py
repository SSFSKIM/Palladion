"""Golden: Manim CE 0.20.1's shapes at sampled values of each parameter that may be an
expression (C3 V4, M2 B; AD4 item 4, `geometry/_params.py`), and of the targets the
shape matchers and braces are sized from (item 5).

A shape built from an expression gives Manim's points at each value the expression
takes. Each case is one template program with a placeholder, `{"sampled": "v"}`, in
the place of one parameter (or one coordinate of a point), run on Manim once per
sampled value. The golden entry holds the program with the value in place (`steps`,
run as every V4 case is) and `sampled`: the template and the value, from which a test
builds the shape once with an expression there and reads it at each value. The values
run across the arithmetic's range (signs, a full turn, a target smaller and larger
than the shape it sizes, a dashed line's count changing) and avoid the points at which
Manim's construction branches (`_params.py` names those parameters structural), except
an arc's angle of 0, where Manim draws a line and the expression path the line in the
arc's curve count.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_expression.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import new, run_cases  # noqa: E402

V = {"sampled": "v"}


def substitute(steps, value):
    if steps == V:
        return value
    if isinstance(steps, list):
        return [substitute(x, value) for x in steps]
    if isinstance(steps, dict):
        return {k: substitute(x, value) for k, x in steps.items()}
    return steps


def shape(cls, *args, **kwargs):
    return [new("m", cls, *args, **kwargs)]


def at(point_index: int, rest):
    """A point whose coordinate `point_index` is the sampled value, the others `rest`'s."""
    p = list(rest)
    p[point_index] = V
    return p


ANGLES = [-2.0, 0.5, 3.0, 6.0]
LENGTHS = [0.3, 1.0, 2.5]
A, B = [-2.0, -0.5, 0.0], [2.0, 1.0, 0.0]
SQUARE = [new("sq", "Square", side_length=1.0), ]
SAMPLED: list[tuple[str, list, list]] = [
    ("Arc radius", shape("Arc", radius=V, angle=2.0), [0.3, 1.0, 2.5, -1.0]),
    ("Arc start_angle", shape("Arc", start_angle=V), [-1.0, 0.0, 0.7, 4.0]),
    ("Arc angle", shape("Arc", angle=V), [-2.0, 0.0, 0.5, 3.0, 6.5]),
    ("Arc arc_center", shape("Arc", arc_center=at(0, [0.0, 0.5, 0.0])), [-2.0, 0.0, 1.5]),
    ("ArcBetweenPoints start", shape("ArcBetweenPoints", at(0, A), B), [-3.0, -1.0, 0.5]),
    ("ArcBetweenPoints end", shape("ArcBetweenPoints", A, at(1, B)), [-2.0, 1.0, 3.0]),
    # 0 is Manim's straight line; near it the arc's construction is checked for conditioning.
    ("ArcBetweenPoints angle", shape("ArcBetweenPoints", A, B, angle=V), [*ANGLES, 0.0, 1e-3, -1e-3, 1e-6]),
    ("CurvedArrow end_point", shape("CurvedArrow", A, at(0, B)), [0.5, 2.0, 4.0]),
    ("CurvedDoubleArrow start_point", shape("CurvedDoubleArrow", at(1, A), B), [-1.5, 0.0, 2.5]),
    ("Circle radius", shape("Circle", radius=V), LENGTHS),
    ("Dot point", shape("Dot", at(0, [0.0, 1.0, 0.0])), [-1.0, 0.0, 2.0]),
    ("Dot radius", shape("Dot", radius=V), [0.04, 0.08, 0.3]),
    ("AnnotationDot radius", shape("AnnotationDot", radius=V), [0.05, 0.2]),
    ("Ellipse width", shape("Ellipse", width=V), [0.5, 2.0, 5.0]),
    ("Ellipse height", shape("Ellipse", height=V), [0.5, 1.0, 3.0]),
    ("AnnularSector inner_radius", shape("AnnularSector", inner_radius=V), [0.0, 0.5, 1.5]),
    ("AnnularSector outer_radius", shape("AnnularSector", outer_radius=V), [1.2, 2.0, 3.0]),
    ("AnnularSector angle", shape("AnnularSector", angle=V), ANGLES),
    ("AnnularSector start_angle", shape("AnnularSector", start_angle=V), [-1.0, 0.0, 2.0]),
    ("Sector radius", shape("Sector", radius=V), LENGTHS),
    ("Annulus inner_radius", shape("Annulus", inner_radius=V), [0.2, 1.0, 1.8]),
    ("Annulus outer_radius", shape("Annulus", outer_radius=V), [1.5, 2.0, 3.0]),
    ("CubicBezier start_handle", shape("CubicBezier", [0.0, 0.0, 0.0], at(1, [1.0, 0.0, 0.0]), [2.0, 1.0, 0.0],
                                       [3.0, 0.0, 0.0]), [-2.0, 0.0, 2.0]),
    ("CubicBezier end_anchor", shape("CubicBezier", [0.0, 0.0, 0.0], [1.0, 1.0, 0.0], [2.0, 1.0, 0.0],
                                     at(0, [3.0, 0.0, 0.0])), [1.0, 3.0, 5.0]),
    ("ArcPolygon vertex", shape("ArcPolygon", [0.0, 0.0, 0.0], at(0, [2.0, 0.0, 0.0]), [1.0, 1.5, 0.0]),
     [1.0, 2.0, 3.5]),
    ("ArcPolygon angle", shape("ArcPolygon", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 1.5, 0.0], angle=V),
     [-1.0, 0.4, 1.5]),
    ("Line start", shape("Line", at(0, A), B), [-3.0, 0.0, 1.0]),
    ("Line end", shape("Line", A, at(1, B)), [-2.0, 0.5, 3.0]),
    ("Arrow end", shape("Arrow", A, at(0, B)), [0.0, 2.0, 4.0]),
    ("Arrow start", shape("Arrow", at(1, A), B), [-3.0, 0.0, 0.8]),
    ("Arrow max_tip_length_to_length_ratio", shape("Arrow", A, B, max_tip_length_to_length_ratio=V),
     [0.02, 0.25, 0.5]),
    ("Vector direction", shape("Vector", at(0, [1.0, 2.0, 0.0])), [-2.0, 0.5, 3.0]),
    ("DoubleArrow end", shape("DoubleArrow", A, at(1, B)), [-2.0, 1.0, 3.0]),
    ("Elbow width", shape("Elbow", width=V), [0.1, 0.2, 1.0]),
    ("Elbow angle", shape("Elbow", angle=V), [-1.0, 0.0, 2.5]),
    ("Angle radius", [new("l1", "Line", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0]),
                      new("l2", "Line", [0.0, 0.0, 0.0], [1.0, 1.5, 0.0]),
                      new("m", "Angle", "$l1", "$l2", radius=V)], [0.2, 0.5, 1.2]),
    ("Angle dot_distance", [new("l1", "Line", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0]),
                            new("l2", "Line", [0.0, 0.0, 0.0], [1.0, 1.5, 0.0]),
                            new("m", "Angle", "$l1", "$l2", dot=True, dot_distance=V)], [0.3, 0.55, 0.9]),
    ("RightAngle length", [new("l1", "Line", [0.0, 0.0, 0.0], [2.0, 0.0, 0.0]),
                           new("l2", "Line", [0.0, 0.0, 0.0], [0.0, 2.0, 0.0]),
                           new("m", "RightAngle", "$l1", "$l2", length=V)], [0.2, 0.5, 1.0]),
    ("Polygon vertex", shape("Polygon", [0.0, 0.0, 0.0], at(1, [2.0, 0.0, 0.0]), [1.0, 1.5, 0.0]),
     [-1.0, 0.0, 2.0]),
    ("RegularPolygon radius", shape("RegularPolygon", 5, radius=V), LENGTHS),
    ("RegularPolygon start_angle", shape("RegularPolygon", 5, start_angle=V), [-1.0, 0.0, 2.0]),
    ("Star outer_radius", shape("Star", 5, outer_radius=V), [0.5, 1.0, 2.0]),
    ("Star inner_radius", shape("Star", 5, inner_radius=V), [0.2, 0.5, 1.5]),
    ("Star start_angle", shape("Star", 5, start_angle=V), [-1.0, 0.0, 2.0]),
    ("Rectangle width", shape("Rectangle", width=V), [0.5, 4.0, 7.0]),
    ("Rectangle height", shape("Rectangle", height=V), [0.5, 2.0, 5.0]),
    ("Square side_length", shape("Square", side_length=V), LENGTHS),
    ("RoundedRectangle width", shape("RoundedRectangle", width=V, corner_radius=0.3), [1.0, 4.0, 7.0]),
    ("ScreenRectangle aspect_ratio", shape("ScreenRectangle", aspect_ratio=V), [1.0, 16 / 9, 2.4]),
    ("ScreenRectangle height", shape("ScreenRectangle", height=V), [1.0, 4.0, 8.0]),
    ("StealthTip length", shape("StealthTip", length=V), [0.1, 0.35]),
    ("ArrowTriangleTip length", shape("ArrowTriangleTip", length=V), [0.1, 0.35, 0.8]),
    ("ArrowTriangleTip width", shape("ArrowTriangleTip", width=V), [0.1, 0.35, 0.8]),
    ("ArrowTriangleTip start_angle", shape("ArrowTriangleTip", start_angle=V), [0.0, 1.0, 3.14159]),
    ("ArrowCircleTip length", shape("ArrowCircleTip", length=V), [0.1, 0.35]),
    ("ArrowSquareTip length", shape("ArrowSquareTip", length=V), [0.1, 0.35]),
    # The count, max(2, ceil(length / dash_length · ratio)), crosses several values.
    # Lengths 2.0 and 3.0, and the diagonal's 3.0 (1.8, 2.4), sit exactly on a count change,
    # where the engine's chord and numpy's can differ in the last bit.
    ("DashedLine end", shape("DashedLine", [0.0, 0.0, 0.0], at(0, [1.0, 0.0, 0.0]), dash_length=0.5),
     [0.3, 1.5, 2.0, 2.2, 2.9, 3.0, 3.6, 5.5]),
    ("DashedLine diagonal end", shape("DashedLine", [0.0, 0.0, 0.0], at(1, [1.8, 0.0, 0.0]), dash_length=0.5),
     [1.0, 2.4, 3.5]),
    ("DashedLine start", shape("DashedLine", at(1, A), B, dash_length=0.3), [-3.0, -0.5, 1.0]),
    ("DashedVMobject dash_offset", [new("c", "Circle", radius=1.5), new("m", "DashedVMobject", "$c", dash_offset=V)],
     [-0.3, 0.0, 0.25, 1.7]),
    ("SurroundingRectangle buff", [*SQUARE, new("m", "SurroundingRectangle", "$sq", buff=V)], [0.0, 0.1, 0.5]),
    ("BackgroundRectangle buff", [*SQUARE, new("m", "BackgroundRectangle", "$sq", buff=V)], [0.0, 0.2]),
    ("Cross scale_factor", [*SQUARE, new("m", "Cross", "$sq", scale_factor=V)], [0.5, 1.0, 1.5]),
    ("Underline buff", [*SQUARE, new("m", "Underline", "$sq", buff=V)], [0.0, 0.1, 0.4]),
    ("Brace buff", [*SQUARE, new("m", "Brace", "$sq", buff=V)], [0.0, 0.2, 0.6]),
    ("Brace sharpness", [*SQUARE, new("m", "Brace", "$sq", sharpness=V)], [0.5, 2.0, 4.0]),
    ("BraceBetweenPoints point_2", shape("BraceBetweenPoints", [0.0, 0.0, 0.0], at(0, [2.0, 0.0, 0.0])),
     [0.3, 2.0, 5.0]),
    # The target sampled: the shape follows a target that moves or resizes (item 5).
    *((f"{cls} of a square resized", [new("sq", "Square", side_length=V), new("m", cls, "$sq")], [0.2, 1.0, 3.0])
      for cls in ("SurroundingRectangle", "BackgroundRectangle", "Cross", "Underline", "Brace")),
    *((f"{cls} of a square moved", [new("sq", "Square", side_length=1.0),
                                     ["do", "sq", "shift", [at(0, [0.0, 0.5, 0.0])], {}], new("m", cls, "$sq")],
       [-2.0, 0.0, 1.5]) for cls in ("SurroundingRectangle", "BackgroundRectangle", "Cross", "Underline", "Brace")),
    ("Brace of a rectangle stretched", [new("r", "Rectangle", width=V, height=1.0),
                                        new("m", "Brace", "$r", direction=[1.0, 0.0, 0.0])], [0.5, 2.0, 6.0]),
]

CASES = [(f"{name} = {value:g}", substitute(steps, value), {"sampled": {"template": steps, "value": value}})
         for name, steps, values in SAMPLED for value in values]
# A dashed line's dash length is a constant of its dash (the engine counts by it): swept
# as constants, beside the sampled cases.
CASES += [(f"DashedLine dash_length {v:g}", shape("DashedLine", A, B, dash_length=v))
          for v in (0.2, 0.35, 0.6, 1.5, 3.0)]

if __name__ == "__main__":
    print(run_cases("v4_expression", CASES, "tests/parity/generators/v4_expression.py"))
