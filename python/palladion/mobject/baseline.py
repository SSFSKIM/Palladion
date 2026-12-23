"""The line that words stand on, by which `next_to(..., align="baseline")` puts one thing beside another.

A box of words is as high as the letters in it: "up" and "gap" with their middles level do not stand
on one line. A typeset is made with its first baseline at height 0 of its own coordinates (a number's is
where its digits stand), so where that line is in the scene is a point of it mapped as every read is."""

from __future__ import annotations

import numpy as np

from .frame import add
from .membership import member_read, members_now, to_scene

MIDDLE = .34  # of an em above the baseline: where a drawing beside words has its middle


def words_of(handle) -> tuple | None:
    """The first text, equation or number in `handle`, the height its first line has in its own
    coordinates, and its em there; None where it holds none. A part of an equation stands on its line."""
    from palladion.tex.numbers import DecimalNumber

    from .typeset import Typeset

    stack = [handle.__dict__.get("_real", handle)]
    while stack:
        h = stack.pop()
        if isinstance(of := getattr(h, "_equation", None), Typeset):
            h = of
        if isinstance(h, DecimalNumber):
            return h, h._digits_bottom() if h.value_tracker is None else h._line_base(), h.node.style.font_size
        if isinstance(h, Typeset):
            return h, 0., h.node.style.font_size
        stack += reversed(members_now(h))
    return None


def height_in_scene(handle, y: float):
    """How high the point (0, `y`) of `handle`'s own coordinates is in the scene."""
    member_read(handle)
    (at, moving), = to_scene(handle, handle._typeset_frame().map_groups([(np.array([[0., y, 0.]]), (None, None, None))]))
    return at[0, 1] if moving[1] is None else add(at[0, 1], moving[1])


def level(aligner, target) -> tuple:
    """The heights of `aligner` and of `target` that are to be one: of words their first baseline, of a
    drawing beside words its middle, which then is where the small letters have theirs."""
    both = [words_of(h) is not None for h in (aligner, target)]
    if not any(both):
        raise ValueError(f"next_to(align=\"baseline\"): neither {aligner!r} nor {target!r} holds words that stand on a line: "
                         "leave `align` out, which puts their middles level, or say an edge, `aligned_edge=P.DOWN`")
    rise = 0. if all(both) else MIDDLE
    return tuple(h._words_height(rise) if words else h.get_center()[1] for h, words in zip((aligner, target), both))


__all__ = ["MIDDLE", "height_in_scene", "level", "words_of"]
