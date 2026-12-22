"""Live analytic positions on a traced plot. No Python callback is run again."""

from __future__ import annotations

from dataclasses import dataclass

from palladion import expr as X
from palladion.core import ParametricCurve
from palladion.mobject.values import point

from ._values import constant


@dataclass(frozen=True, eq=False)
class CurveAnchor:
    """A location on the source curve in scene space, before effects such as warps.

    The two properties produce ordinary expressions, so the attachment can feed
    geometry, a label or a camera. A point alone doesn't require differentiability.
    """

    _node: ParametricCurve
    _fraction: X.Expr
    _tip: bool = False

    def __post_init__(self):
        if self._node.cuts and not self._tip:
            t = constant(self._parameter())
            cuts = self._node.cuts
            if t is not None and any(a < t < b for a, b in zip(cuts[::2], cuts[1::2], strict=True)):
                raise ValueError(f"at_fraction: parameter {t} is in a declared gap; choose a point on a retained piece")

    def _parameter(self):
        # Match TrimMode.Proportion: the two authored endpoints are exact even
        # when (lo + (hi - lo)) would round away the last one.
        node, f = self._node, self._fraction
        lo, hi = node.t_range
        inner = X.maximum(min(lo, hi), X.minimum(max(lo, hi), lo + f * (hi - lo)))
        return X.where(f <= 0, lo, X.where(f >= 1, hi, inner))

    def _at(self, components, *, direction=False):
        node, t = self._node, self._parameter()
        if node.cuts:
            # Match the engine's trim at a pen lift. A direct parameter
            # query instead has no value there, even on a constant curve.
            def endpoint(i, j):
                if i == j:
                    return t
                k = (i + j) // 2
                a, b = node.cuts[2*k:2*k+2]
                near = a if node.t_range[0] < node.t_range[1] else b
                return X.where(t <= a, endpoint(i, k), X.where(t >= b, endpoint(k+1, j), near))

            snapped = endpoint(0, len(node.cuts) // 2)
            # Both comparisons in endpoint are false for NaN. A NaN
            # trim has no visible tip, not even on a constant curve.
            valid = X.eq(t, t) if self._tip else X.eq(t, snapped)
            if self._tip:
                t = X.where(valid, snapped, t)
        x, y = X.substitute(components, {0: t})
        if node.cuts:
            x, y = (X.where(valid, v, float("nan")) for v in (x, y))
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
