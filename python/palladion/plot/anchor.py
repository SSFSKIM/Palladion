"""Live analytic positions on a traced plot. No Python callback is run again."""

from __future__ import annotations

from dataclasses import dataclass

from palladion import expr as X
from palladion.core import ParametricCurve
from palladion.mobject.values import point


@dataclass(frozen=True, eq=False)
class CurveAnchor:
    """A location on the source curve in scene space, before effects such as warps.

    The two properties produce ordinary expressions, so the attachment can feed
    geometry, a label or a camera. A point alone doesn't require differentiability.
    """

    _node: ParametricCurve
    _fraction: X.Expr

    def _at(self, components, *, direction=False):
        # Match TrimMode.Proportion: the two authored endpoints are exact even
        # when (lo + (hi - lo)) would round away the last one.
        node, f = self._node, self._fraction
        lo, hi = node.t_range
        inner = X.maximum(min(lo, hi), X.minimum(max(lo, hi), lo + f * (hi - lo)))
        t = X.where(f <= 0, lo, X.where(f >= 1, hi, inner))
        x, y = X.substitute(components, {0: t})
        # World reads over screen content are framed at the camera's view group
        # by the timeline. Apply its transform only when the follower is drawn.
        return tuple(node.read_world(i) * x + node.read_world(4 + i) * y
                     + (0. if direction else node.read_world(12 + i)) for i in (0, 1))

    @property
    def point(self):
        """The mathematical point (x, y, 0), independent of tessellation."""
        return point((*self._at(self._node.components), 0.))

    @property
    def tangent(self):
        """Unit tangent along the authored range. Zero for a stationary point."""
        from ._derivative import derivative

        lo, hi = self._node.t_range
        if hi == lo:
            return point((0., 0., 0.))
        x, y = self._at(derivative(self._node.components), direction=True)
        # Scale before squaring: a steep but finite slope can overflow x*x+y*y.
        scale = X.maximum(abs(x), abs(y))
        divisor = X.where(scale > 0, scale, 1.)
        x, y = x / divisor, y / divisor
        norm = X.where(scale > 0, X.sqrt(x*x + y*y), 1.)
        if hi < lo:
            norm = -norm
        return point((x / norm, y / norm, 0.))
