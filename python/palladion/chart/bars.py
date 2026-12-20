"""Ranked bars: a stable set of marks over a finite sequence of keyed observations."""

from __future__ import annotations

from collections.abc import Mapping
import math

from palladion import expr as X
from palladion.geometry import Line, Polygon
from palladion.mobject import STROKE_WIDTH_UNIT, ValueTracker
from palladion.rate import linear
from palladion.tex.matrix import KeyedGroup
from palladion.text import Text

from .ranks import route


def _ticks(values, count):
    low, high = min(0., min(values)), max(0., max(values))
    if low == high:
        high = 1.
    step = (high - low) / count
    if not math.isfinite(step) or step < 1e-300 or step > 1e300:
        raise ValueError("rescale the bar values into a finite plotting range")
    scale = 10. ** math.floor(math.log10(step))
    spacing = next(m * scale for m in (1, 2, 5, 10) if m * scale >= step)
    return tuple(i * spacing for i in range(math.floor(low / spacing), math.ceil(high / spacing) + 1))


def _sample(knots, t):
    if len(knots) == 1:
        return knots[0]
    return X.sampled(X.SampledTable(0, len(knots) - 1, knots), t)


def _placement(key, routes, phase):
    result = None
    for i, paths in enumerate(routes):
        table = paths.get(key)
        if table is None:
            pose = (0., 0., 0.)
        else:
            layout = X.SampledTable(i, i + 1, table)
            pose = tuple(X.sampled(layout, phase, j) for j in range(3))
        result = pose if result is None else tuple(X.where(phase >= i, a, b) for a, b in zip(pose, result))
    return result


class RankedBars(KeyedGroup):
    """Horizontal bars. Pass ordered mappings of unique names to signed values.

    The first mapping is the initial display; play chart.advance() once
    per revision. Labels travel with their categories, not their ranks.
    Width and height describe the plot area, excluding labels and ticks.
    A label moves one column left to pass a neighbour. Its bar then
    crosses in front as a narrow ribbon, with matching diamonds at
    the name and value. Reserve two label widths plus .6 on the left.
    The focus color belongs to a name, not a rank. Edit the handles
    in bars and labels by that name.

    Layout knots exist only at exchanges and entrances, not at render
    frames. The value scale is shared, always includes zero, and does
    not change when a series enters or leaves.
    """

    ONE_OBJECT = True

    def __init__(self, first, *revisions, width=7., height=4., focus=None, key=None):
        super().__init__(key=key)
        stages = (first, *revisions)
        if not all(isinstance(stage, Mapping) for stage in stages):
            raise TypeError("each RankedBars revision must be an ordered mapping of category to value")
        keys = tuple(dict.fromkeys(k for stage in stages for k in stage))
        if not keys or any(not isinstance(k, str) or not k.strip() for k in keys):
            raise ValueError("RankedBars needs nonempty category names")
        if focus is not None and focus not in keys:
            raise ValueError(f"unknown category: {focus!r}")
        if not all(math.isfinite(x) and x > 0 for x in (width, height)):
            raise ValueError("plot dimensions must be finite and positive")
        values = [x for stage in stages for x in stage.values()]
        if not all(math.isfinite(x) for x in values):
            raise ValueError("bar values must be finite")
        self.phase = ValueTracker(0., key=self.child_key("phase"))
        t = self.phase.value
        self.ticks, self.tick_labels = self._axis(values, width)
        unit = width / (self.ticks[-1] - self.ticks[0])
        zero = -width / 2 - self.ticks[0] * unit
        for i, (value, tick) in enumerate(zip(self.ticks, self.tick_labels)):
            x = zero + value * unit
            self.add(Line((x, -height / 2, 0), (x, height / 2, 0), color="#9c9c9c" if value == 0 else "#414141",
                          stroke_width=2 if value == 0 else 1, key=self.child_key(f"rule.{i}")))
            self.add(tick.move_to((x, -height / 2 - .28, 0)))
        routes = [route(a, b) for a, b in zip(stages, stages[1:])]
        pitch = height / max(map(len, stages))
        self.labels = {k: Text(k, font_size=30, color="#efefef", key=self.child_key(f"name.{k}")) for k in keys}
        if max(m.height for m in self.labels.values()) >= pitch:
            raise ValueError("category labels exceed the row height; increase height")
        radius = min(.11, .16 * pitch)
        gutter = max(m.width for m in self.labels.values()) + .18 + 2 * radius
        passing = {k for paths in routes for k, knots in paths.items() if any(lane for _, lane, _ in knots)}
        self.bars = {}
        for rank, k in enumerate(keys):
            row, lane, alpha = _placement(k, routes, t) if routes else (rank, 0., 1.)
            level = _sample([stage.get(k, 0.) for stage in stages], t)
            y = height / 2 - pitch * (row + .5)
            # The outer lane is fully open before the rows start moving.
            # Only disjoint pairs pass, so a single foreground layer works
            # whatever the original paint order, even on the return trip.
            half = .32 * pitch * (1 - lane) + .52 * radius * lane
            y0, y1 = y - half, y + half
            x = zero + level * unit
            color = "#e76624" if k == focus else "#338ced"
            bar = Polygon((zero, y0, 0.), (x, y0, 0.), (x, y1, 0.), (zero, y1, 0.),
                          color=color, stroke_width=0, fill_opacity=1., key=self.child_key(f"bar.{k}"))
            label = self.labels[k]
            right = -width / 2 - .2 - lane * gutter
            label.move_to((right - label.width / 2, y, 0.))
            label.node.opacity = bar.node.opacity = alpha
            if routes:
                label.node.visible = bar.node.visible = X.where(alpha > 0., 1., 0.)
            self.bars[k] = bar
            self.add(bar, label)
            if k in passing:
                # A dark seam separates even two equal, same-colour values.
                # The diamond marks the measured x, not a padded bar end.
                r = lane * radius
                seam = .22 * r / STROKE_WIDTH_UNIT
                bar.set_stroke("#161616", width=seam)
                bar.z_index = lane
                for role, cx in (("pin", x), ("badge", right + .09 + radius)):
                    mark = Polygon((cx - r, y, 0.), (cx, y + r, 0.), (cx + r, y, 0.), (cx, y - r, 0.),
                                   color=color, fill_opacity=1., stroke_color="#161616", stroke_width=seam,
                                   key=self.child_key(f"{role}.{k}"))
                    mark.z_index = lane
                    mark.node.visible = X.where(lane > 0., 1., 0.)
                    self.add(mark)

    def _axis(self, values, width):
        # Test the actual ink, not the formatted character count. The
        # scale belongs to all revisions, so labels never move to make
        # room for a wider number during a transition.
        for count in range(max(2, min(10, int(width / 1.1))), 0, -1):
            ticks = _ticks(values, count)
            gap = width / (len(ticks) - 1)
            labels = []
            for i, value in enumerate(ticks):
                for unit, suffix in ((1e12, "T"), (1e9, "B"), (1e6, "M"), (1e3, "k"), (1., "")):
                    if abs(value) >= unit or not suffix:
                        break
                text = f"{value / unit:g}{suffix}"
                label = Text(text, font_size=26, color="#efefef", key=self.child_key(f"tick.{i}"))
                if labels and .5 * (labels[-1].width + label.width) + .08 > gap:
                    break
                labels.append(label)
            else:
                return ticks, tuple(labels)
        raise ValueError("tick labels do not fit; increase width or rescale the values")

    def advance(self, *, run_time=1., rate_func=linear):
        """Play the next revision. Reverse by animating phase back to a previous index."""
        return self.phase.animate(run_time=run_time, rate_func=rate_func).increment_value(1.)
