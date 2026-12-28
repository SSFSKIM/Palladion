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
the turn composed onto the node's own (`mobject.spin`), as `.animate.rotate` writes it.
"""

from __future__ import annotations

import numpy as np

from palladion.core import PLACING
from palladion.mobject import spin
from palladion.rate import linear
from palladion.theme import constants as C
from palladion.timeline.animation import Change, moved

from . import _direct as D
from ._base import ScoreValue
from .recorded import Recorded

_TOL = 1e-12


class _Turn(Recorded):
    """A turn by `angle` about `axis` through a point read when the animation starts:
    `about_point`, else the critical point of the subject's box toward `edge` (its centre
    when that is None too). `reverses`: whether `reverse_rate_function` reaches the turn."""

    _mapped_props = PLACING
    axis = ScoreValue(vector=True)
    about_point = ScoreValue(vector=True)
    about_edge = ScoreValue(vector=True)
    _edge = ScoreValue(vector=True)

    def __init__(self, mobject, angle, axis, about_point, edge, *, reverses: bool, **kwargs):
        super().__init__(mobject, **kwargs)
        if about_point is None and edge is None and (why := getattr(mobject, "_no_turn", None)) is not None:
            raise NotImplementedError(why)
        self.reverses = reverses
        self._translation_offset = about_point is None
        self.angle, self.axis, self.about_point = angle, axis, about_point
        self._edge = edge
        from palladion.mobject.placement import _direction

        a = _direction(axis)
        # About OUT or IN the recorded chain turns each node's angle; about any other axis
        # the turn is written directly (`changes`).
        self._axis = a / np.linalg.norm(a) if abs(a[0]) > _TOL or abs(a[1]) > _TOL else None
        if self._axis is not None and not getattr(mobject, "__dict__", {}).keys().isdisjoint(("_stands", "_restood")):
            from palladion.mobject.planes import is_card

            if is_card(mobject):
                raise NotImplementedError(f"{type(self).__name__}({mobject!r}, axis=...): what stands at a distance turns there as a card by "
                                          "`x.animate.rotate(angle, axis=P.UP, about_edge=P.LEFT)`")

    def _record(self, target) -> None:
        if self._axis is None:  # about OUT or IN: the turn on the chain
            target.rotate(self.angle, self.axis, about_point=self.about_point, about_edge=self._edge)

    def _set_up(self) -> dict:
        """At the hand-over, on a fresh chain each time: the turn recorded on it, or, out of
        the plane, the pivot (a captured read, AD7) and the nodes the turn writes."""
        super()._set_up()
        h = self.mobjects[0]
        if self._axis is None:
            return {}
        if self.about_point is not None:
            from palladion.mobject.values import as_point

            centre = list(as_point(self.about_point, "about_point"))
        else:
            centre = D.captured_point(self.target, h, C.ORIGIN if self._edge is None else self._edge)
        members = D.drawn(h, self.lag_ratio)
        return {"centre": centre, "nodes": D.placed(h, type(self).__name__, members)}

    def _turns_in_space(self) -> list:
        return [] if self._axis is None else self.mobjects[:1]

    def changes(self) -> list[Change]:
        made = self._ready()
        if self._axis is None:
            return super().changes()
        centre, u, theta = made["centre"], self._axis, float(self.angle)
        out = []
        for node, i, n, frame in made["nodes"]:
            def phi(p, i=i, n=n):
                lag = self.lag_ratio
                return self._shape(p * ((n - 1) * lag + 1) - i * lag if lag and n > 1 else p) * theta

            out += spin.changes(node, frame.read, u, centre, phi)
        self._moved = moved(out, self)
        return out


class Rotate(_Turn):
    """Turns `mobject` by `angle` about `axis` through `about_point` (its centre when none
    is given).

    As in the pinned release, `about_edge` is taken and not used: the constructor fixes
    the centre as the point when none is given, and a point given wins over an edge."""

    def __init__(self, mobject, angle: float = C.PI, axis=C.OUT, about_point=None, about_edge=None, **kwargs):
        super().__init__(mobject, angle, axis, about_point, None, reverses=True, **kwargs)
        self.about_edge = about_edge


class Rotating(_Turn):
    """Turns `mobject` by `angle` about `axis` through `about_point`, else through the
    point of its box toward `about_edge`, else its centre: a whole turn in five seconds
    at a steady rate by default. A `lag_ratio` starts the members' turns one after another
    about that one point (Manim turns the whole object and ignores its lag); a
    `reverse_rate_function` is kept and reverses nothing, as there."""

    def __init__(self, mobject, angle: float = C.TAU, axis=C.OUT, about_point=None, about_edge=None, run_time=5,
                 rate_func=linear, **kwargs):
        super().__init__(mobject, angle, axis, about_point, about_edge, run_time=run_time, rate_func=rate_func,
                         reverses=False, **kwargs)
        self.about_edge = about_edge

    def _shape(self, t):
        """Manim's `Rotating` turns by `rate_func(alpha)` itself: `reverse_rate_function`
        reaches nothing."""
        return self.rate_func(t)


__all__ = ["Rotate", "Rotating"]
