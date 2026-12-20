"""Directly labelled Cartesian observations with a shared numeric scale.

Pass one mapping per observation. Up to four names per panel in order
of first appearance; missing means absent, not zero. Call advance() for
each revision, or animate phase to an observation index to seek backward.
Labels and markers are keyed by name. Width and height set the grid,
centred at the origin. When arranging panels side by side reserve each
panel's left_margin and right_margin beyond its original grid: these
include the ticks and the lane used to pass another label.
"""

from __future__ import annotations

from collections.abc import Mapping
import math

import numpy as np

from palladion import expr as X
from palladion.geometry import Dot, Line
from palladion.mobject import VMobject, ValueTracker
from palladion.rate import linear
from palladion.tex.matrix import KeyedGroup
from palladion.text import Text

from .ranks import placement, route
from .scale import axis


_COLORS = ("#338ced", "#e76624", "#b6388a", "#12b176")


def _rail(ideals, names, labels, height):
    """Least-squares positions in a fixed order on the right margin.

    Subtract the minimum spacing. The remaining offsets must be nondecreasing;
    pool adjacent out-of-order blocks until they are. Linear interpolation of
    feasible positions preserves clearance even while the marks exchange rows.
    """
    offsets = {}
    cursor = 0.
    for name in names:
        h = labels[name].height
        offsets[name] = cursor + h / 2
        cursor += h + .11
    slack = height - (cursor - .11)
    if slack < 0:
        raise ValueError("direct labels exceed the available height; increase height")
    blocks = []
    for name in names:
        total, count = ideals[name] - offsets[name] + height / 2, 1
        while blocks and blocks[-1][0] / blocks[-1][1] > total / count:
            previous, n = blocks.pop()
            total, count = total + previous, count + n
        blocks.append((total, count))
    shifts = (min(slack, max(0., total / n)) for total, n in blocks for _ in range(n))
    return {name: offsets[name] + x - height / 2 for name, x in zip(names, shifts, strict=True)}


def _label_paths(targets, labels, height, phase):
    """Pack labels near their moving marks, exchanging rows in two clear lanes."""
    poses = [dict(zip(targets, ys)) for ys in zip(*targets.values(), strict=True)]
    orders = [sorted(pose, key=pose.get) for pose in poses]
    if len(poses) == 1:
        rail = _rail(poses[0], orders[0], labels, height)
        return {k: (y, 0.) for k, y in rail.items()}, False

    routes = []
    for i, (start, finish) in enumerate(zip(orders, orders[1:])):
        paths = route(start, finish)
        knots = {k: [] for k in targets}
        steps = len(paths[start[0]]) - 1
        for j in range(steps + 1):
            order = sorted(paths, key=lambda k: paths[k][j][0])
            u = j / steps
            ideals = {k: (1 - u) * poses[i][k] + u * poses[i + 1][k] for k in order}
            rail = _rail(ideals, order, labels, height)
            for k in order:
                knots[k].append((rail[k], paths[k][j][1]))
        routes.append(knots)
    passing = any(order != orders[0] for order in orders)
    return {k: placement(k, routes, phase) for k in targets}, passing


def _track(values, phase):
    if all(x == values[0] for x in values):
        return values[0]
    return X.sampled(X.SampledTable(0, len(values) - 1, values), phase)


def _point(pair):
    x, y = map(float, pair)
    if not math.isfinite(x) or not math.isfinite(y):
        raise ValueError("each coordinate must be finite")
    return x, y


def _line(samples):
    pairs = tuple(_point(p) for p in samples)
    if len(pairs) < 2 or any(a[0] >= b[0] for a, b in zip(pairs, pairs[1:])):
        raise ValueError("each line needs at least two samples in strictly increasing x order")
    return pairs


def _refine(row, xs):
    # Form the dimensionless fraction first: dy / dx can underflow or
    # overflow even when each axis has a perfectly useful plotting range.
    segments = iter(zip(row, row[1:]))
    (x0, y0), (x1, y1) = next(segments)
    for x in xs:
        while x > x1:
            (x0, y0), (x1, y1) = next(segments)
        yield x, y1 if x == x1 else y0 + ((x - x0) / (x1 - x0)) * (y1 - y0)


def _align(rows):
    """Refine the piecewise-linear data at the union of its actual knots.

    An absent mark fades at its observed position, not to a fictitious zero.
    Duplicate each interior observation for its two transitions, so an absent
    series can leave and later reappear at an unrelated position.
    """
    present = [row for row in rows if row]
    if len(present[0]) > 1:
        if len({(row[0][0], row[-1][0]) for row in present}) != 1:
            raise ValueError("a line needs the same x domain across revisions; no implicit extrapolation")
        xs = sorted({x for row in present for x, _ in row})
        rows = [tuple(_refine(row, xs)) if row else None for row in rows]
    if len(rows) == 1:
        return rows
    template = next(row for row in rows if row)
    return [row for a, b in zip(rows, rows[1:]) for row in (a or b or template, b or a or template)]


class _Cartesian(KeyedGroup):
    ONE_OBJECT = True

    def __init__(self, first, *revisions, width=8., height=5., key=None):
        super().__init__(key=key)
        if not all(math.isfinite(x) and x > 0 for x in (width, height)):
            raise ValueError("plot width and height must be finite and positive")
        raw = (first, *revisions)
        if not all(isinstance(state, Mapping) for state in raw):
            raise TypeError("each observation must be a mapping from name to data")
        keys = tuple(dict.fromkeys(k for stage in raw for k in stage))
        if not keys or any(not isinstance(k, str) or not k.strip() for k in keys):
            raise ValueError("a chart needs nonempty names")
        if len(keys) > len(_COLORS):
            raise ValueError("show at most four distinct series per panel; split the data into panels")
        stages = [{k: self._parse(v) for k, v in state.items()} for state in raw]
        samples = [pt for state in stages for row in state.values() for pt in row]
        self.phase = ValueTracker(0., key=self.child_key("phase"))
        self.x_ticks, self.x_tick_labels, self._verticals = self._axis([x for x, _ in samples], width, height, False)
        self.y_ticks, self.y_tick_labels, _ = self._axis([y for _, y in samples], width, height, True)

        def position(x, y):
            return (width * ((x - self.x_ticks[0]) / (self.x_ticks[-1] - self.x_ticks[0]) - .5),
                    height * ((y - self.y_ticks[0]) / (self.y_ticks[-1] - self.y_ticks[0]) - .5))

        self.labels = {k: Text(k, font_size=28, color="#efefef", key=self.child_key(f"label.{k}")) for k in keys}
        series = {k: _align([stage.get(k) for stage in stages]) for k in keys}
        # One label layout per observation, not per transition: even
        # a hidden neighbour has to occupy the same slot on both sides
        # of a cut or it can make a visible label jump. Only the label
        # interpolates across gaps; the data mark fades in place.
        targets = {}
        for k in keys:
            indices = [i for i, row in enumerate(stages) if k in row]
            heights = [position(*stages[i][k][-1])[1] for i in indices]
            targets[k] = np.interp(range(len(stages)), indices, heights)
        t = self.phase.value
        paths, passing = _label_paths(targets, self.labels, height, t)
        widest = max(label.width for label in self.labels.values())
        gutter = widest + .34
        ticks = self.x_tick_labels + self.y_tick_labels
        self.left_margin = max(-width / 2 - label.get_left()[0] for label in ticks)
        self.right_margin = max(.64 + widest + (gutter if passing else 0.),
                                max(label.get_right()[0] - width / 2 for label in ticks))
        # Skip the gap between adjacent pairs at a cut. Both samples
        # coincide there unless the series is absent (zero opacity).
        edge = t + X.minimum(X.maximum(X.floor(t), 0), max(0, len(stages) - 2))
        self.markers, self.lines = {}, {}
        for i, k in enumerate(keys):
            color = _COLORS[i]
            vertices = []
            for column in zip(*series[k], strict=True):
                xs, ys = zip(*(position(*pt) for pt in column))
                vertices.append((_track(xs, edge), _track(ys, edge), 0.))
            x, y, _ = vertices[-1]
            label = self.labels[k]
            level, lane = paths[k]
            right = width / 2
            badge_x = right + .48 + lane * gutter
            label.move_to((badge_x + .16 + label.width / 2, level, 0.))
            badge = Dot((badge_x, level, 0.), radius=.058, color=color, key=self.child_key(f"badge.{k}"))
            dot = self.markers[k] = Dot((x, y, 0.), radius=.077, color=color, key=self.child_key(f"mark.{k}"))
            leader = Line((x, y, 0.), (right + .4, level, 0.), color="#888888", stroke_width=1.3,
                          key=self.child_key(f"leader.{k}"))
            marks = [leader, dot, badge, label]
            if len(vertices) > 1:
                line = VMobject(expression_points=True, color=color, stroke_width=4, key=self.child_key(f"line.{k}"))
                self.lines[k] = line.set_points_as_corners(vertices)
                marks.insert(0, line)
            if not all(k in row for row in stages):
                alpha = _track([float(k in row) for row in stages], t)
                # Sampled can land a fraction of an ulp to either side
                # of a knot. At an observation membership is binary.
                alpha = X.where(X.eq(t, X.floor(t)), X.floor(alpha + .5), alpha)
                for m in marks:
                    m.node.opacity = alpha
                    m.node.visible = X.where(alpha > 0., 1., 0.)
            self.add(*marks)

    def _axis(self, values, width, height, vertical):
        name, size = ("y", height) if vertical else ("x", width)
        ticks, labels = axis(values, size, lambda i: self.child_key(f"{name}.tick.{i}"), vertical=vertical)
        rules = []
        for i, (tick, label) in enumerate(zip(ticks, labels)):
            at = size * ((tick - ticks[0]) / (ticks[-1] - ticks[0]) - .5)
            if vertical:
                ends = ((-width / 2, at, 0), (width / 2, at, 0))
                label.move_to((-width / 2 - .18 - label.width / 2, at, 0))
            else:
                ends = ((at, -height / 2, 0), (at, height / 2, 0))
                label.move_to((at, -height / 2 - .22 - label.height / 2, 0))
            rule = Line(*ends, color="#777777" if tick == 0 else "#333333", stroke_width=1.5,
                        key=self.child_key(f"{name}.rule.{i}"))
            rules.append(rule)
            self.add(rule, label)
        return ticks, labels, rules

    def c2p(self, x, y):
        """Scene point for a data pair on the placed grid. Either value can be live."""
        left, right = self._verticals[0], self._verticals[-1]
        u = (x - self.x_ticks[0]) / (self.x_ticks[-1] - self.x_ticks[0])
        v = (y - self.y_ticks[0]) / (self.y_ticks[-1] - self.y_ticks[0])
        return np.array([a + u * (b - a) + v * (c - a)
                         for a, b, c in zip(left.get_start(), right.get_start(), left.get_end())])

    def advance(self, *, run_time=1., rate_func=linear):
        """Play the next observation. Animating phase in reverse retraces the same path."""
        return self.phase.animate(run_time=run_time, rate_func=rate_func).increment_value(1.)


class ScatterPlot(_Cartesian):
    """One (x, y) per named point per observation, directly labelled at the right."""

    @staticmethod
    def _parse(pair):
        return (_point(pair),)


class LineChart(_Cartesian):
    """Ordered (x, y) samples per named line. Breakpoints may change, x limits may not."""

    _parse = staticmethod(_line)
