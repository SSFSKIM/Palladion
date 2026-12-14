"""Reads of points on shapes whose geometry only moves, in Manim CE 0.20.1 (the pinned release).

Each shape is built, its points carried by an affine map `p -> A p + b` (Manim's own arithmetic on
its points, `apply_points_function_about_point` with the origin), and read. The SDK's test serves
the same reads on its shape with the map as the node's world transform
(`python/palladion/mobject/tests/test_constant_points.py`). Written to `reads.json` beside this file;
floats are `float.hex`.

    env -i HOME="$HOME" PATH=/usr/bin:/bin:/Library/TeX/texbin PYTHONHASHSEED=0 \\
        ~/.local/share/palladion-spikes/s2/venv/bin/python -P -s reads.py
"""

import json
import math
from pathlib import Path

import numpy as np
from manim import LEFT, RIGHT, UP, DOWN, Arc, Arrow, Circle, Line, NumberLine, Polygon, VMobject

SHAPES = {
    "Line": lambda: Line(LEFT * 1.5 + DOWN * 0.5, RIGHT * 2 + UP),
    "Arc": lambda: Arc(radius=1.3, start_angle=0.4, angle=2.1),
    "Circle": lambda: Circle(radius=0.9).move_to([0.5, 0.2, 0]),
    "Polygon": lambda: Polygon([-1, -1, 0], [2, -0.5, 0], [1, 1.5, 0], [-0.5, 1, 0]),
    "VMobject": lambda: _path(),
    "NumberLine": lambda: NumberLine(x_range=[-3, 3, 1], length=5),
    "Arrow": lambda: Arrow(LEFT, RIGHT * 2 + UP),
}


def _path():
    p = VMobject()
    p.set_points_as_corners([[-2, 0, 0], [-1, 1, 0], [0.5, 0.5, 0]])
    p.add_cubic_bezier_curve_to([1, 2, 0], [2, -1, 0], [2.5, 0, 0])
    return p


def _turn(a):
    return np.array([[math.cos(a), -math.sin(a), 0], [math.sin(a), math.cos(a), 0], [0, 0, 1]])


def _about(A, c):
    c = np.array(c, dtype=float)
    return A, c - A @ c


MAPS = {
    "static": (np.identity(3), np.zeros(3)),
    "shift": (np.identity(3), np.array([1.5, -0.5, 0.0])),
    "rotate": _about(_turn(0.7), [0.3, 0.2, 0]),
    "scale": _about(np.diag([1.8, 1.8, 1.8]), [-0.4, 0.1, 0]),
    "stretch": (np.diag([2.2, 0.6, 1.0]), np.zeros(3)),
}
ALPHAS = (0.0, 0.3, 0.77, 1.0)


def _hex(a):
    return [float(x).hex() for x in np.asarray(a, dtype=float).reshape(-1)]


def reads(m) -> dict:
    out = {
        "get_start": _hex(m.get_start()),
        "get_end": _hex(m.get_end()),
        "get_anchors": _hex(m.get_anchors()),
        "points": _hex(m.points),
        "points[1]": _hex(m.points[1]),
        "points[-2]": _hex(m.points[-2]),
        "get_center_of_mass": _hex(m.get_center_of_mass()),
    }
    for a in ALPHAS:
        out[f"point_from_proportion({a})"] = _hex(m.point_from_proportion(a))
    if isinstance(m, Polygon):
        out["get_vertices"] = _hex(m.get_vertices())
    return out


def main() -> None:
    record = {"maps": {k: [_hex(A), _hex(b)] for k, (A, b) in MAPS.items()}, "reads": {}}
    for name, make in SHAPES.items():
        for how, (A, b) in MAPS.items():
            m = make()
            m.apply_function(lambda p, A=A, b=b: A @ p + b)
            record["reads"][f"{name} {how}"] = reads(m)
    Path(__file__).with_name("reads.json").write_text(json.dumps(record, indent=1) + "\n")


if __name__ == "__main__":
    main()
