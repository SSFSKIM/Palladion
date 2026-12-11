"""Golden: Manim CE 0.20.1's planes (`manim/mobject/graphing/coordinate_systems.py`'s
`NumberPlane` and `ComplexPlane`; C3 V7, M3).

The sweep is registered here: `NumberPlane` with no ranges (the frame's), each range
case of the M3 design's table (the axes crossing at zero, at the end of a range without
zero, zero on a range's end, a range that is not a whole number of steps), one range
given alone, ranges that descend or step backwards (Manim's lines there are not a
lattice), lengths given, `faded_line_ratio` 2 and 0, both line styles, an axis config;
`ComplexPlane` with its coordinates, and the methods: `c2p`, `p2c`, `get_vector`,
`n2p` of a real number (a program's JSON holds no
complex number: `test_plane.py` checks the complex conversions against the pinned Manim's), `prepare_for_nonlinear_transform`, and the box placement
reads (width, height, centre, the right edge). Records are of the family (Manim's
members): Palladion's lattice nodes are not members, so a case's record is that of the
fixed lines, which both forms hold.

    ~/.local/share/palladion-spikes/s2/venv/bin/python -I tests/parity/generators/v7_planes.py
"""

from __future__ import annotations

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from _v7 import do, get, new, run_cases  # noqa: E402

RIGHT = [1.0, 0.0, 0.0]
BOX = ("get_width", "get_height", "get_center", ("get_edge_center", [RIGHT]))
READS = (*BOX, ("c2p", [1.0, 2.0]), ("p2c", [[1.0, 1.0, 0.0]]), "get_origin", "get_x_unit_size",
         "get_y_unit_size")


def built(cls, *args, reads=(), x_range=None, y_range=None, **kwargs):
    steps = []
    for key, r in (("x_range", x_range), ("y_range", y_range)):
        if r is not None:
            steps.append(new(key, "List", *r))
            kwargs[key] = "$" + key
    steps.append(new("m", cls, *args, **kwargs))
    return steps + [get("m", *r) if isinstance(r, tuple) else get("m", r) for r in reads]


PLANES = [
    ("NumberPlane default", built("NumberPlane", reads=READS)),
    ("NumberPlane ranges about zero", built("NumberPlane", x_range=[-5, 5, 1], y_range=[-3, 3, 1], reads=READS)),
    ("NumberPlane ranges without zero", built("NumberPlane", x_range=[2, 5, 1], y_range=[-3, -1, 1], reads=READS)),
    ("NumberPlane zero on an end", built("NumberPlane", x_range=[0, 4, 1], y_range=[-2, 0, 1], reads=READS)),
    ("NumberPlane range not a whole number of steps", built("NumberPlane", x_range=[1.5, 5.2, 1],
                                                            y_range=[-2.25, 2.6, 1], reads=READS)),
    ("NumberPlane x range alone", built("NumberPlane", x_range=[-3, 3, 0.5], reads=READS)),
    ("NumberPlane y range alone", built("NumberPlane", y_range=[-2, 2, 1], reads=READS)),
    ("NumberPlane descending", built("NumberPlane", x_range=[5, -5, -1], y_range=[-2, 2, 1], reads=BOX)),
    ("NumberPlane backwards step", built("NumberPlane", x_range=[5, -5, 1], y_range=[-2, 2, 1], reads=BOX)),
    ("NumberPlane lengths", built("NumberPlane", x_range=[-4, 4, 2], y_range=[-2, 2, 0.5], x_length=10,
                                  y_length=6, reads=READS)),
    ("NumberPlane faded lines", built("NumberPlane", x_range=[-3, 3, 1], y_range=[-2, 2, 1], faded_line_ratio=2,
                                      reads=BOX)),
    ("NumberPlane faded ratio 0", built("NumberPlane", x_range=[-3, 3, 1], y_range=[-2, 2, 1], faded_line_ratio=0,
                                        reads=BOX)),
    ("NumberPlane styles", built("NumberPlane", x_range=[-3, 3, 1], y_range=[-2, 2, 1],
                                 background_line_style={"stroke_color": "#FC6255", "stroke_width": 3,
                                                        "stroke_opacity": 0.6},
                                 faded_line_style={"stroke_color": "#83C167", "stroke_width": 1}, faded_line_ratio=3,
                                 axis_config={"stroke_width": 4, "include_ticks": True})),
    ("NumberPlane methods", [*built("NumberPlane", x_range=[-3, 3, 1], y_range=[-2, 2, 1]),
                             get("m", "get_vector", [[1.0, 2.0]]), do("m", "prepare_for_nonlinear_transform", [10])]),
    ("NumberPlane moved", [*built("NumberPlane", x_range=[-3, 3, 1], y_range=[-2, 2, 1]),
                           do("m", "shift", [[1.0, -0.5, 0.0]]), do("m", "rotate", [0.4]), do("m", "scale", [1.5]),
                           *[get("m", *r) if isinstance(r, tuple) else get("m", r) for r in READS]]),
    ("NumberPlane in a corner", [*built("NumberPlane"), do("m", "scale", [0.5]), do("m", "to_corner", [[-1.0, 1.0, 0.0]]),
                                 *[get("m", *r) if isinstance(r, tuple) else get("m", r) for r in BOX]]),
    ("ComplexPlane default", built("ComplexPlane", reads=(*BOX, ("n2p", [2.5])))),
    ("ComplexPlane coordinates", [*built("ComplexPlane", x_range=[-3, 3, 1], y_range=[-2, 2, 1]),
                                  do("m", "add_coordinates")]),
]

GOLDENS = {"v7_number_plane": PLANES}

if __name__ == "__main__":
    for name, cases in GOLDENS.items():
        print(run_cases(name, cases, __file__))
