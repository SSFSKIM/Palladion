"""Manim's rotation animations (C3 V5): `Rotate`, `Rotating`.

Ported from `manim/animation/rotation.py` of Manim CE 0.20.1 (MIT; licences and what
changed in NOTICE.md beside this file). Manim's `Rotate` is a `Transform` whose points
travel on arcs about the rotation's axis through its centre (`path_arc=angle`,
`path_arc_axis=axis`, `path_arc_centers=about_point`), and `Rotating` turns a copy of
the start by `rate_func(progress) · angle` on every frame: both are a turn of the
object by `angle` times its progress about that axis and point. Here that is a turn of
each node (AD7) from its values when the animation starts: about OUT (or IN) its
translation on the arc and its angle, recorded on the kernel's view (`recorded.py`);
about any other axis its translation on the arc and its rotation, the quaternion of
the turn composed onto the node's own, written directly (`_direct.py`).
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.rate import linear, smooth
from palladion.theme import constants as C
from palladion.timeline.animation import Change

from . import _direct as D
from .recorded import Recorded

_TOL = 1e-12


class _Turn(Recorded):
    """A turn by `angle` about `axis` through a point read when the animation starts:
    `about_point`, else the critical point of the subject's box toward `edge` (its centre
    when that is None too). `staggered`: whether Manim's lag reaches the turn."""

    def __init__(self, mobject, angle, axis, about_point, edge, *, run_time, rate_func, lag_ratio, key,
                 staggered: bool):
        super().__init__(mobject, run_time=run_time, rate_func=rate_func, lag_ratio=lag_ratio if staggered else 0.0,
                         key=key)
        self.lag_ratio = lag_ratio
        self.staggered = staggered
        self.angle, self.axis, self.about_point = angle, axis, about_point
        self._edge = edge
        from palladion.mobject.placement import _direction

        a = _direction(axis)
        # About OUT or IN the recorded chain turns each node's angle; about any other axis
        # the turn is written directly (`changes`).
        self._axis = a / np.linalg.norm(a) if abs(a[0]) > _TOL or abs(a[1]) > _TOL else None

    def _prepare(self) -> None:
        """At the hand-over, on a fresh chain each time: the turn recorded on it, or, out of
        the plane, the pivot (a captured read, AD7) and the nodes the turn writes."""
        h = self.mobjects[0]
        self.target = h.animate(lag_ratio=self.lag_ratio if self.staggered else 0.0)
        self.target.site = self.site
        if self._axis is None:
            self.target.rotate(self.angle, self.axis, about_point=self.about_point, about_edge=self._edge)
            self._prepared = {}
            return
        if self.about_point is not None:
            from palladion.mobject.values import as_point

            centre = list(as_point(self.about_point, "about_point"))
        else:
            centre = D.captured_point(self.target, h, C.ORIGIN if self._edge is None else self._edge)
        members = D.drawn(h, self.lag_ratio if self.staggered else 0)
        self._prepared = {"centre": centre, "nodes": D.placed(h, type(self).__name__, members)}

    def changes(self) -> list[Change]:
        made = D.prepared(self)
        if self._axis is None:
            return super().changes()
        centre, u, theta = made["centre"], self._axis, float(self.angle)
        out = []
        for node, i, n in made["nodes"]:
            def phi(p, i=i, n=n):
                return self.alpha(p, i, n) * theta if self.staggered else self.rate_func(p) * theta

            def translation(p, cur, phi=phi):
                return D.about(D.turn_matrix(u, phi(p)), cur, centre)

            def rotation(p, cur, phi=phi):
                half = 0.5 * phi(p)
                s = X.sin(half)
                return D.compose((s * float(u[0]), s * float(u[1]), s * float(u[2]), X.cos(half)), cur)

            out += [Change(node, "translation", translation), Change(node, "rotation", rotation)]
        return out


class Rotate(_Turn):
    """Turns `mobject` by `angle` about `axis` through `about_point` (its centre when none
    is given).

    As in the pinned release, `about_edge` is taken and not used: the constructor fixes
    the centre as the point when none is given, and a point given wins over an edge."""

    def __init__(self, mobject, angle: float = C.PI, axis=C.OUT, about_point=None, about_edge=None, *,
                 run_time=1.0, rate_func=smooth, lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(mobject, angle, axis, about_point, None, run_time=run_time, rate_func=rate_func,
                         lag_ratio=lag_ratio, key=key, staggered=True)
        self.about_edge = about_edge


class Rotating(_Turn):
    """Turns `mobject` by `angle` about `axis` through `about_point`, else through the
    point of its box toward `about_edge`, else its centre: a whole turn in five seconds
    at a steady rate by default. Manim turns the whole object at the rate function of
    its progress, so a `lag_ratio` is kept and staggers nothing."""

    def __init__(self, mobject, angle: float = C.TAU, axis=C.OUT, about_point=None, about_edge=None, run_time=5,
                 rate_func=linear, *, lag_ratio: float = 0.0, key: str | None = None):
        super().__init__(mobject, angle, axis, about_point, about_edge, run_time=run_time, rate_func=rate_func,
                         lag_ratio=lag_ratio, key=key, staggered=False)
        self.about_edge = about_edge


__all__ = ["Rotate", "Rotating"]
