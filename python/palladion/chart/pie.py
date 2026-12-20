"""Small keyed compositions with one persistent sector per category."""

from __future__ import annotations

from collections.abc import Mapping
import math

from palladion import expr as X
from palladion.geometry import Dot, Line, Sector
from palladion.mobject import STROKE_WIDTH_UNIT, ValueTracker
from palladion.rate import linear
from palladion.tex.matrix import KeyedGroup
from palladion.text import Text

from .cartesian import _COLORS, _track


def _normalize(row):
    if not all(math.isfinite(x) and x >= 0 for x in row.values()):
        raise ValueError("a pie needs finite, nonnegative parts")
    peak = max(row.values(), default=0.)
    if peak == 0:
        raise ValueError("each pie needs a positive total")
    # Even finite inputs can overflow when added.
    scaled = {k: v / peak for k, v in row.items()}
    total = math.fsum(scaled.values())
    return {k: v / total for k, v in scaled.items()}


def _visible(value):
    return X.where(value > 0., 1., 0.) if isinstance(value, X.Expr) else float(value > 0.)


class PieChart(KeyedGroup):
    """Up to four named parts, clockwise from twelve in first-appearance order.

    Pass one mapping per observation. Call advance() for each revision or
    animate phase to a previous index. Interpolation is between shares of
    each whole, not raw counts. Missing parts shrink to zero and their
    legend entries fade out; explicit zeros keep their names.

    The disk is centred at the origin. The legend to its right reserves
    a fixed row per name; the length under each name repeats its share
    on a common scale. Address slices, labels, badges and shares by name.
    """

    ONE_OBJECT = True

    def __init__(self, first, *revisions, radius=2.25, key=None):
        super().__init__(key=key)
        raw = (first, *revisions)
        if not all(isinstance(row, Mapping) for row in raw):
            raise TypeError("each PieChart observation must map category names to values")
        if not math.isfinite(radius) or radius <= 0:
            raise ValueError("radius must be finite and positive")
        keys = tuple(dict.fromkeys(k for row in raw for k in row))
        if any(not isinstance(k, str) or not k.strip() for k in keys):
            raise ValueError("pie categories need nonempty names")
        if len(keys) > len(_COLORS):
            raise ValueError("show at most four distinct parts; group small parts or use RankedBars")
        rows = tuple(_normalize(row) for row in raw)
        self.phase = ValueTracker(0., key=self.child_key("phase"))
        t = self.phase.value
        self.shares = {k: _track([row.get(k, 0.) for row in rows], t) for k in keys}
        self.labels = {k: Text(k, font_size=30, color="#efefef", key=self.child_key(f"label.{k}")) for k in keys}
        pitch = max(.78, max(label.height for label in self.labels.values()) + .4)
        left = radius + .55
        width = max(2.5, .38 + max(label.width for label in self.labels.values()))

        self.slices, self.badges = {}, {}
        angle = math.pi / 2
        for i, k in enumerate(keys):
            share, color = self.shares[k], _COLORS[i]
            sweep = math.tau * share
            angle = angle - sweep
            part = self.slices[k] = Sector(radius=radius, start_angle=angle, angle=sweep, color=color,
                                            key=self.child_key(f"slice.{k}"))
            # Taper the seam for thin wedges; a full disk has no divider.
            seam = X.minimum(2.8, .2 * math.tau * radius / STROKE_WIDTH_UNIT * X.minimum(share, 1 - share))
            part.set_stroke("#191919", width=seam)
            # A wider neighbour's centred stroke could completely cover
            # this sliver. Paint smaller sectors over larger ones.
            part.z_index = 1 - share
            part.node.visible = _visible(share)
            self.add(part)

            y = ((len(keys) - 1) / 2 - i) * pitch
            label = self.labels[k]
            label.move_to((left + .38 + label.width / 2, y + .1, 0.))
            badge = self.badges[k] = Dot((left + .11, y + .1, 0.), radius=.11, color=color,
                                         key=self.child_key(f"badge.{k}"))
            base = y - pitch / 2 + .16
            start = (left, base, 0.)
            track = Line(start, (left + width, base, 0.), stroke_width=5, color="#414141",
                         key=self.child_key(f"track.{k}"))
            fill = Line(start, (left + width * share, base, 0.), stroke_width=5, color=color,
                        key=self.child_key(f"fill.{k}"))
            fill.node.visible = _visible(share)
            if not all(k in row for row in rows):
                alpha = _track([float(k in row) for row in rows], t)
                for item in (label, badge, track):
                    item.node.opacity = alpha
                    item.node.visible = _visible(alpha)
                fill.node.opacity = alpha
            self.add(label, badge, track, fill)

    def advance(self, *, run_time=1., rate_func=linear):
        """Animate to the next observation."""
        return self.phase.animate(run_time=run_time, rate_func=rate_func).increment_value(1.)
