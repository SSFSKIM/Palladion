"""Golden: Manim CE 0.20.1's polygons, stars and rectangles
(`manim/mobject/geometry/polygram.py`; C3 V4, done-means 1). The sweep is registered
here: each constructor parameter at its default and at values that change the
construction's branch (several vertex groups, degenerate polygons, a regular polygram
that splits into several polygons, a star with and without an explicit inner radius
and with an impossible density, grid lines, a list of corner radii, negative and zero
radii, evenly distributed anchors), and the reads the classes define. `ConvexHull` is in
`v4_convex_hull.py`.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v4_polygram.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v4 import built, do, get, new, run_cases  # noqa: E402

RED, GREEN = "#FC6255", "#83C167"
PENTA = [[0.0, 0.0, 0.0], [1.5, -0.2, 0.0], [2.1, 1.0, 0.0], [0.9, 1.9, 0.0], [-0.4, 1.1, 0.0]]
CONCAVE = [[0.0, 0.0, 0.0], [2.0, 0.0, 0.0], [1.0, 0.6, 0.0], [2.0, 2.0, 0.0], [0.0, 2.0, 0.0]]
READS = ("get_vertices", "get_vertex_groups", "get_direction")
# In `programs.py` a list of lists, or of three numbers, is an array: a list of radii is
# given as a keyword of another length.

CASES = [
    ("Polygram two groups", built("Polygram", PENTA, [[3.0, 0.0, 0.0], [4.0, 0.0, 0.0], [3.5, 1.0, 0.0]],
                                  reads=READS)),
    ("Polygram group already closed", built("Polygram", [*PENTA, PENTA[0]], reads=READS)),
    ("Polygon pentagon", built("Polygon", *PENTA, reads=READS)),
    ("Polygon styled", built("Polygon", *PENTA, color=GREEN, fill_opacity=0.5, stroke_width=2, z_index=1)),
    ("Polygon of two vertices", built("Polygon", [0.0, 0.0, 0.0], [1.0, 1.0, 0.0], reads=READS)),
    ("Polygon of one vertex", built("Polygon", [1.0, 1.0, 0.0], reads=READS)),
    ("Polygon collinear", built("Polygon", [0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [2.0, 0.0, 0.0], reads=READS)),
    ("Polygon repeated vertex", built("Polygon", [0.0, 0.0, 0.0], [1.0, 0.0, 0.0], [1.0, 0.0, 0.0],
                                      [0.0, 1.0, 0.0], reads=READS)),
    ("Polygon out of the plane", built("Polygon", [0.0, 0.0, 0.0], [1.0, 0.0, 1.0], [0.0, 1.0, 2.0])),
    ("round_corners", [new("m", "Polygon", *PENTA), do("m", "round_corners", [0.3])]),
    ("round_corners concave", [new("m", "Polygon", *CONCAVE), do("m", "round_corners", [0.2])]),
    ("round_corners negative radius", [new("m", "Polygon", *PENTA), do("m", "round_corners", [-0.25])]),
    ("round_corners zero radius", [new("m", "Polygon", *PENTA), do("m", "round_corners", [0.0])]),
    ("round_corners list of radii", [new("m", "Polygon", *PENTA[:4]), do("m", "round_corners", [], {"radius": [0.1, 0.4]})]),
    ("round_corners list that does not divide", [new("m", "Polygon", *PENTA[:4]),
                                                 do("m", "round_corners", [], {"radius": [0.1, 0.4, 0.2, 0.3, 0.5]})]),
    ("round_corners evenly distributed", [new("m", "Polygon", *PENTA),
                                          do("m", "round_corners", [0.3], {"evenly_distribute_anchors": True})]),
    ("round_corners evenly distributed, radius larger than the sides", [
        new("m", "Polygon", [0.0, 0.0, 0.0], [0.3, 0.0, 0.0], [0.0, 0.3, 0.0]),
        do("m", "round_corners", [1.0], {"evenly_distribute_anchors": True})]),
    ("round_corners components", [new("m", "Polygon", *PENTA),
                                  do("m", "round_corners", [0.3], {"components_per_rounded_corner": 5})]),
    ("round_corners two groups", [new("m", "Polygram", PENTA, [[3.0, 0.0, 0.0], [4.0, 0.0, 0.0], [3.5, 1.0, 0.0]]),
                                  do("m", "round_corners", [0.15])]),
    ("RegularPolygram default", built("RegularPolygram", 5, reads=READS)),
    ("RegularPolygram splitting into polygons", built("RegularPolygram", 6, reads=READS)),
    ("RegularPolygram density, radius, start angle", built("RegularPolygram", 8, density=3, radius=1.5,
                                                           start_angle=0.3, reads=READS)),
    ("RegularPolygram density 4 of 8", built("RegularPolygram", 8, density=4)),
    ("RegularPolygon default", built("RegularPolygon", reads=READS)),
    ("RegularPolygon odd", built("RegularPolygon", 5, radius=2.0, color=RED)),
    ("RegularPolygon start angle", built("RegularPolygon", 4, start_angle=0.25)),
    ("Star default", built("Star", reads=READS)),
    ("Star seven", built("Star", 7, outer_radius=2.0, density=3)),
    ("Star inner radius given", built("Star", 6, inner_radius=0.4, density=5)),
    ("Star impossible density", built("Star", 5, density=3)),
    ("Star start angle None", built("Star", 4, start_angle=None, density=1)),
    ("Triangle default", built("Triangle", reads=READS)),
    ("Triangle styled", built("Triangle", radius=2.0, start_angle=0.0, color=GREEN, fill_opacity=1)),
    ("Rectangle default", built("Rectangle", reads=READS)),
    ("Rectangle sized", built("Rectangle", width=1.0, height=3.0, color=RED, fill_opacity=0.3)),
    ("Rectangle grid", built("Rectangle", width=3.0, height=2.0, grid_xstep=0.5, grid_ystep=0.7)),
    ("Rectangle negative grid step", built("Rectangle", grid_xstep=-1.5, color=GREEN)),
    ("Rectangle grid step larger than it", built("Rectangle", grid_xstep=5.0, grid_ystep=0.4)),
    ("Square default", built("Square", reads=READS + ("side_length",))),
    ("Square side", built("Square", side_length=0.5, color=RED, fill_opacity=0.8)),
    ("Square side_length set", [new("m", "Square"), ["do", "m", "set", [], {"side_length": 3.0}],
                                get("m", "side_length")]),
    ("RoundedRectangle default", built("RoundedRectangle")),
    ("RoundedRectangle radii", built("RoundedRectangle", corner_radius=[0.1, 0.3, 0.5, 0.2], width=3.0,
                                     height=1.5)),
    ("RoundedRectangle radius zero", built("RoundedRectangle", corner_radius=0.0)),
    ("RoundedRectangle radius past the sides", built("RoundedRectangle", corner_radius=1.5, height=1.0)),
    ("Cutout", [new("s", "Square", side_length=4.0), new("c", "Circle", radius=0.5),
                new("t", "Triangle"), do("t", "shift", [[1.0, 1.0, 0.0]]),
                new("m", "Cutout", "$s", "$c", "$t", fill_opacity=1, color=GREEN)]),
    ("Cutout of a clockwise shape", [new("s", "Square", side_length=4.0), do("s", "reverse_direction"),
                                     new("c", "Circle", radius=0.5), new("m", "Cutout", "$s", "$c")]),
]


if __name__ == "__main__":
    print(run_cases("v4_polygram", CASES, __file__))
