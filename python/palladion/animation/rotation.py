"""Manim's rotation animations (C3 V5): `Rotate`.

Ported from `manim/animation/rotation.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `Rotate` is a `Transform` whose points
travel on arcs about the rotation's centre (`path_arc=angle`,
`path_arc_centers=about_point`), which is a turn of the object by `angle · progress`
about that point; here it is that turn of each node (AD7): its translation on the arc
and its angle, from their values when the animation starts.
"""

from __future__ import annotations

from palladion.rate import smooth
from palladion.theme import constants as C

from .recorded import Recorded


class Rotate(Recorded):
    """Turns `mobject` by `angle` about `about_point` (its centre when none is given).

    As in the pinned release, `about_edge` is taken and not used: the constructor fixes
    the centre as the point when none is given, and a point given wins over an edge."""

    def __init__(self, mobject, angle: float = C.PI, axis=C.OUT, about_point=None, about_edge=None, *,
                 run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio, key=key)
        self.angle, self.axis, self.about_point, self.about_edge = angle, axis, about_point, about_edge
        self.target.rotate(angle, axis, about_point=about_point)


__all__ = ["Rotate"]
