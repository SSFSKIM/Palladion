"""What V4's goldens record of a shape (C3 V4; contract Z5), shared by the generators,
which run it on Manim under the pinned release's venv, and the tests, which run it on
Palladion's handles. It imports only numpy; each side passes its own predicates.

A shape's record is one entry per member of `get_family()`, in family order:

- a path: its class name, control points, curve count, the length of each subpath
  (`get_subpaths`), fill and stroke colour and opacity, stroke width and `z_index`;
- a collection (`is_group`): its class name only, since it draws nothing;
- a typeset label (`is_label`): its box (`get_center`, `width`, `height`) and its paint
  (`get_fill_color`, `get_fill_opacity`: what its glyphs are drawn in), and none of its
  own members, whose outlines are the typesetting's, not the shape's.

A step program (`programs.py`) builds the shapes; `ClassRef(name)` there is the class
named, for a constructor that takes a class (`tip_shape=`).
"""

from __future__ import annotations

import numpy as np


def family(mob, is_label) -> list:
    """`mob.get_family()` less what is drawn inside a typeset label."""
    members = list(mob.get_family())
    inside: set[int] = set()
    for m in members:
        if is_label(m) and id(m) not in inside:
            inside.update(id(s) for s in m.get_family()[1:])
    return [m for m in members if id(m) not in inside]


def member(m, is_group, is_label) -> dict:
    name = type(m).__name__
    if is_label(m):
        return {"class": "label", "center": np.asarray(m.get_center(), dtype=float), "width": float(m.width),
                "height": float(m.height), "fill": m.get_fill_color(), "fill_opacity": float(m.get_fill_opacity())}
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


def record(mob, is_group, is_label) -> list:
    return [member(m, is_group, is_label) for m in family(mob, is_label)]
