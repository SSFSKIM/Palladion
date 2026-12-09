"""What V4's goldens record of a shape (C3 V4; contract Z5), shared by the generators,
which run it on Manim under the pinned release's venv, and the tests, which run it on
Palladion's handles. It imports only numpy; each side passes its own predicates.

A shape's record is one entry per member of `get_family()`, in family order:

- a path: its class name, control points, curve count, the length of each subpath
  (`get_subpaths`), fill and stroke colour and opacity, stroke width and `z_index`;
- a collection (`is_group`): its class name only, since it draws nothing;
- a dashed path (`dashed(m)` gives its dashes): its class name, the control points of
  each dash (less its curves of no extent) and the paint they are drawn in, and none of Manim's dash submobjects, which
  Palladion does not hold (the engine draws the dashes);
- a typeset label (`is_label`): its box (`get_center`, `width`, `height`) and its paint
  (`get_fill_color`, `get_fill_opacity`: what its glyphs are drawn in), and none of its
  own members, whose outlines are the typesetting's, not the shape's.

A step program (`programs.py`) builds the shapes; `ClassRef(name)` there is the class
named, for a constructor that takes a class (`tip_shape=`).
"""

from __future__ import annotations

import numpy as np


def _drawn(points) -> np.ndarray:
    """A dash's curves less those of no extent: a dash that ends a rounding error either
    side of a curve's end holds a curve of zero length or not, by the platform's last
    bit, and draws the same."""
    p = np.asarray(points, dtype=float).reshape(-1, 4, 3)
    keep = np.ptp(p, axis=1).max(axis=1) > 1e-9
    return p[keep].reshape(-1, 3)


def _no_dashes(m):
    return None


def family(mob, is_label, dashed=_no_dashes) -> list:
    """`mob.get_family()` less what is drawn inside a typeset label and a dashed path's
    dash submobjects."""
    members = list(mob.get_family())
    inside: set[int] = set()
    for m in members:
        if is_label(m) and id(m) not in inside:
            inside.update(id(s) for s in m.get_family()[1:])
        d = dashed(m)
        if d is not None:
            inside.update(id(s) for s in d[1])
    return [m for m in members if id(m) not in inside]


def member(m, is_group, is_label, dashed=_no_dashes) -> dict:
    """`dashed(m)` is None for a path drawn whole, else `(dashes, members, paint)`: the
    control points of each dash, the members that hold them (left out of the family),
    and the mobject whose paint they are drawn in."""
    name = type(m).__name__
    d = dashed(m)
    if d is not None:
        dashes, _, paint = d
        return {"class": name, "dashes": [_drawn(p) for p in dashes],
                "fill": paint.get_fill_color(), "fill_opacity": float(paint.get_fill_opacity()),
                "stroke": paint.get_stroke_color(), "stroke_width": float(paint.get_stroke_width()),
                "stroke_opacity": float(paint.get_stroke_opacity())}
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


def record(mob, is_group, is_label, dashed=_no_dashes) -> list:
    return [member(m, is_group, is_label, dashed) for m in family(mob, is_label, dashed)]
