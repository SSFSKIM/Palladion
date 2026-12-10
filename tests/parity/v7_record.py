"""What V7's goldens record of a mobject (C3 V7; contract Z5), shared by the generators,
which run it on Manim under the pinned release's venv, and the tests, which run it on
Palladion's handles. It imports only numpy; each side passes its own predicates and
the paint of a label.

A record is one entry per member of `get_family()`, in family order, less what is
drawn inside a typeset label:

- a path: its class name, control points, curve count, the length of each subpath,
  fill and stroke colour and opacity, stroke width and `z_index` (as `v4_record.py`);
- a collection or a grouping owner (`is_group`): its class name only;
- a typeset label (`is_label`: on Manim's side a number, a `MathTex` or a `Text`): its
  box as placement reads it (the centre, and the width and height between its left and
  right and its bottom and top critical points) and the paint its glyphs are drawn in.
  The box, not the outlines: Palladion's label is one node whose box the measure
  provider gives, the test's provider giving the boxes the generator measured.
"""

from __future__ import annotations

import numpy as np

LEFT, RIGHT, DOWN, UP = (np.array(v, dtype=float) for v in ((-1, 0, 0), (1, 0, 0), (0, -1, 0), (0, 1, 0)))


def family(mob, is_label) -> list:
    members = list(mob.get_family())
    inside: set[int] = set()
    for m in members:
        if is_label(m) and id(m) not in inside:
            inside.update(id(s) for s in m.get_family()[1:])
    return [m for m in members if id(m) not in inside]


def label_box(m) -> tuple[np.ndarray, float, float]:
    """A label's centre, width and height as placement reads them (its critical points)."""
    left, right = m.get_critical_point(LEFT)[0], m.get_critical_point(RIGHT)[0]
    bottom, top = m.get_critical_point(DOWN)[1], m.get_critical_point(UP)[1]
    return np.asarray(m.get_center(), dtype=float), float(right - left), float(top - bottom)


def member(m, is_group, is_label, paint) -> dict:
    name = type(m).__name__
    if is_label(m):
        center, width, height = label_box(m)
        fill, fill_opacity = paint(m)
        return {"class": "label", "center": center, "width": width, "height": height, "fill": fill,
                "fill_opacity": float(fill_opacity)}
    if is_group(m):
        return {"class": name}
    return {
        "class": name,
        "points": np.asarray(m.points, dtype=float).reshape(-1, 3),
        "curves": int(m.get_num_curves()),
        "subpaths": [int(len(s)) for s in m.get_subpaths()],
        "fill": m.get_fill_color(),
        "fill_opacity": float(m.get_fill_opacity()),
        "stroke": m.get_stroke_color(),
        "stroke_width": float(m.get_stroke_width()),
        "stroke_opacity": float(m.get_stroke_opacity()),
        "z_index": float(m.z_index),
    }


def record(mob, is_group, is_label, paint) -> list:
    return [member(m, is_group, is_label, paint) for m in family(mob, is_label)]


# The functions a curve case names (`["new", "f", "Fn", "<name>"]`): each written with
# numpy's functions only, so it runs on Manim's floats and traces on Palladion's side.
FUNCTIONS = {
    "sin": lambda x: np.sin(x),
    "quarter_square": lambda x: x * x / 4,
    "cubic": lambda x: 0.1 * x * x * x - x,
    "recip": lambda x: 1 / x,
    "tan": lambda x: np.tan(x),
    "line": lambda x: 0.5 * x + 1,
    "lissajous": lambda t: np.array([np.sin(2 * t), np.sin(3 * t), 0.0]),
    "spiral": lambda t: np.array([0.3 * t * np.cos(t), 0.3 * t * np.sin(t), 0.0]),
    "coords_circle": lambda t: np.array([2 * np.cos(t), 1.5 * np.sin(t), 0.0]),
    "rose": lambda th: 2 * np.cos(2 * th),
    "circle": lambda x, y: x * x + y * y - 4,
    "cubic_curve": lambda x, y: x * y * y - x * x * y - 2,
    "hyperbola": lambda x, y: x * y - 1,
}
