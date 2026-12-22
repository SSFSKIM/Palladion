"""Declared stops on a linear axis. The timeline animates one progress value; the
map, the graduations and the plot all read the same two stored range ends."""

from __future__ import annotations

import math

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject import ValueTracker

from . import _fit
from ._ranges import multiple
from .scale import LinearBase


class LiveRange:
    """A route through (low, high) pairs for NumberLine or either range of Axes.

    Declare the stops up front so even the widest numbers have room. Animate with
    view.to((low, high), run_time=...) or view.to(i), in either direction. A move
    spanning several stops passes through them in order. Share the same view to
    move several axes together. low and high are expressions, never Python numbers.
    """

    def __init__(self, first, *others):
        try:
            self.stops = tuple(tuple(map(float, pair)) for pair in (first, *others))
        except (TypeError, ValueError):
            raise ValueError(f"LiveRange{(first, *others)}: give (low, high) pairs of numbers") from None
        if len(self.stops) < 2 or any(len(p) != 2 or not p[0] < p[1] or not math.isfinite(p[1] - p[0])
                                      for p in self.stops):
            raise ValueError(f"LiveRange{self.stops}: give two or more finite (low, high) pairs, low below high")
        self._progress = ValueTracker(0.)
        self._bounds = Tracker(label="range")
        low, high = self.stops[0]
        for i, ((a, b), (c, d)) in enumerate(zip(self.stops, self.stops[1:])):
            t = self._progress.value - i
            # Interpolate about the fixed point of the two maps: a shared end,
            # for example, stays put. Equal spans give a pan.
            w, v = b - a, d - c
            ratio = v / w
            if not 1e-12 <= ratio <= 1e12:
                raise ValueError(f"LiveRange: the scale changes by over 10¹² from {(a, b)} to {(c, d)}; "
                                 "add an intermediate stop")
            # Avoid cancellation on a pan between nominally equal decimal spans.
            f = t if abs(ratio - 1.) < 1e-7 else (X.exp(t * math.log(ratio)) - 1) / (ratio - 1)
            low = X.where(t <= 0, low, X.where(t >= 1, c, a + f * (c - a)))
            high = X.where(t <= 0, high, X.where(t >= 1, d, b + f * (d - b)))
        self._bounds.value = low, high
        self.low, self.high = (self._bounds.read("value", i) for i in (0, 1))

    @staticmethod
    def _check(scale):
        if scale is not None and (type(scale) is not LinearBase or scale.scale_factor != 1):
            raise ValueError(f"LiveRange is linear, not {type(scale).__name__}. Leave out scaling=, or use fixed ranges")

    def _plan(self, *args, **kwargs):
        return _RollingPlan(self, *args, **kwargs)

    def to(self, stop, **timing):
        """Move to a declared pair or its zero-based index, with the timing of .animate."""
        if isinstance(stop, (tuple, list)) and tuple(stop) in self.stops:
            stop = self.stops.index(tuple(stop))
        if not isinstance(stop, int) or not 0 <= stop < len(self.stops):
            raise ValueError(f"LiveRange.to({stop!r}): choose one of {self.stops}, or declare it in LiveRange")
        return self._progress.animate(**timing).set_value(stop)


__all__ = ["LiveRange"]


def _graduations(stops):
    """Each possible value once, with its coarsest step. Visit only the part
    of a zoom where the step fits. Both bounds are affine in span, so cut
    each segment at twelve steps before enumerating the multiples."""
    values = {}
    for (a, b), (c, d) in zip(stops, stops[1:]):
        if b - a > d - c:
            a, b, c, d = c, d, a, b
        small, large = b - a, d - c
        for power in range(math.ceil(math.log10(large)), math.floor(math.log10(small)) - 3, -1):
            for digit in (5, 2, 1):
                step = digit, power
                unit = multiple(1, step)
                if 12 * unit < small * (1 - 1e-10):
                    continue
                t = 1. if 12 * unit >= large or small == large else max(0., (12 * unit - small) / (large - small))
                lo = min(a, a + t * (c - a))
                hi = max(b, b + t * (d - b))
                i, j = math.ceil(lo / unit - 1e-9), math.floor(hi / unit + 1e-9)
                if j - i > 256 or len(values) > 256:
                    raise ValueError(f"LiveRange{stops} would draw over 256 graduations: zoom out before panning, "
                                     "or turn off the ticks and numbers")
                for k in range(i, j + 1):
                    v = multiple(k, step)
                    if v not in values or unit > values[v][0]:
                        values[v] = unit, step, k
    return values


def _rise(gap, rests, width=.12):
    """Fade in across a clearance, finishing before any declared rest."""
    width = min([width, *(v * .95 for v in rests if v > 1e-8)])
    return X.minimum(1., X.maximum(0., (gap - 1e-9) / width))


class _RollingPlan(_fit.Plan):
    """Hang the envelope of the moving numbers at both ends for the ordinary
    fit. Once it has fixed the line, each number moves inside that reservation."""

    def __init__(self, view, says, name, dim, terms, config, numbers, **kwargs):
        if not isinstance(numbers, bool):
            raise ValueError(f"{says}: LiveRange chooses the values to number. Give True or False, not {numbers!r}")
        kwargs["choose"] = True
        super().__init__(says, name, dim, terms, config, numbers, **kwargs)
        self.view = view
        self.chosen = False
        self._steps = iter(())
        self.ticks, self.ticked = [], []
        self.plain = bool(self.length and (says == "NumberLine" or not numbers))
        self.steps = _graduations(view.stops) if numbers or config.get("include_ticks", True) else {}
        self.marks = {v: self._label(v, self._written([v - self.steps[v][0], v]))
                      for v in sorted(self.steps) if numbers and v not in self.exclude}

    def make_labels(self, covered):
        pass  # the axis builds its graduations once its length is fixed

    def crowding(self):
        return ()  # clearance follows the current span

    @property
    def ends(self):
        return self.marks.values()

    def _reserve(self, parts, dim):
        for p in parts:
            for l in self.ends:
                p.before = max(p.before, -l.box[dim])
                p.after = max(p.after, l.box[dim + 2])
        return parts

    def along(self):
        return self._reserve(super().along(), self.dim)

    def aside(self, at):
        return self._reserve([super().aside(at)], 1 - self.dim)[0]

    def _obstacles(self, fit):
        """Intervals along this line where a number could touch a name, the
        perpendicular line or its numbers. If both move, y leaves room for x."""
        if not self.marks or not isinstance(fit, _fit.AxesFit):
            return
        i, j = self.dim, 1 - self.dim
        base = fit._at(i, 0.)
        boxes = [fit._named(n) for n in (0, 1) if fit.names[n] is not None]
        a, b = fit._at(j, 0.), fit._at(j, 1.)
        boxes.append((*a, *b))
        other = fit.plans[j]
        boxes.extend(box for p, _, box in fit._boxes() if p is other)
        if i == 1 and isinstance(other, _RollingPlan) and other.marks:
            for l in other.ends:
                boxes.append((a[0] + l.box[0], a[1] + l.box[1], b[0] + l.box[2], b[1] + l.box[3]))
        room = _fit.TOUCH
        # Project only obstacles which reach this row of labels.
        intervals = []
        for box in boxes:
            for l in self.ends:
                if box[j] < base[j] + l.box[j + 2] + room and box[j + 2] > base[j] + l.box[j] - room:
                    intervals.append((box[i] - base[i] - l.box[i + 2] - room, box[i + 2] - base[i] - l.box[i] + room))
        end = -math.inf
        for lo, hi in sorted(intervals):
            if lo > end:
                if end > -math.inf:
                    yield start, end
                start = lo
            end = max(end, hi)
        if end > -math.inf:
            yield start, end

    def draw(self, line, fit):
        n, d = self.length, self.dim
        pitch = max(n / 12, min(.55, n * .65))
        before = after = 0.
        levels = sorted({(step, scale) for step, scale, _ in self.steps.values()}, reverse=True)
        pitches = {}
        for _, scale in levels:
            for v, label in self.marks.items():
                if self.steps[v][1] == scale:
                    before = max(before, -label.box[d])
                    after = max(after, label.box[d + 2])
            pitches[scale] = max(pitch, before + after + _fit.TOUCH + .1)
        obstacles = list(self._obstacles(fit))
        spans = [b - a for a, b in self.view.stops]
        lo, hi = self.view.low, self.view.high
        tip = 0. if self.over else self.tip
        angle = line.get_angle()
        ticks, numbers = [], []
        on = {scale: _rise(step * n / (hi - lo) - pitches[scale], [step * n / s - pitches[scale] for s in spans])
              for step, scale in levels if step * n > min(spans) * pitches[scale]}
        for v, (_, scale, k) in sorted(self.steps.items()):
            if scale not in on:
                continue
            at = n * (v - lo) / (hi - lo)
            positions = [n * (v - a) / (b - a) for a, b in self.view.stops]
            visible = on[scale]
            # 1, 2, 5 nest except at the handoff from halves to fifths.
            # Retire .5 before .4 and .6 arrive. It rejoins the tenths.
            digit, power = scale
            if digit == 5 and k % 2:
                visible *= X.maximum(1 - 2 * on.get((2, power), 0.), on.get((1, power), 0.))
            elif digit == 2 and k % 5 in (2, 3):
                visible = X.maximum(0., 2 * visible - 1.)
            # A bare line starts with Manim's unit step. Blend in finer
            # graduations once the first move has begun.
            if self.plain and self.low.is_integer() and not v.is_integer():
                visible *= X.minimum(1., X.maximum(0., self.view._progress.value * 4.))
            # Keep an endpoint fully visible. Just beyond the end it fades
            # in place rather than encroaching on the neighbouring area.
            visible *= 1 - _rise(X.maximum(-at, at - n + tip), [max(-p, p - n + tip) for p in positions], .08)
            point = line.n2p(X.maximum(lo, X.minimum(hi, v)))
            if line.include_ticks and not (line.exclude_origin_tick and not v):
                size = line.tick_size * (line.longer_tick_multiple if v in line.numbers_with_elongated_ticks else 1)
                tick = line._tick(v, size, line._part_key("tick"), angle, point=point)
                tick.node.opacity = visible
                ticks.append(tick)
            if v in self.marks:
                l = self.marks[v]
                for a, b in obstacles:
                    visible *= _rise(X.maximum(a - at, at - b), [max(a - p, p - b) for p in positions])
                l.mob.shift(point - l.point)
                l.mob.node.key = line._part_key("number")
                l.mob.node.opacity = visible
                numbers.append(l.mob)
        if ticks:
            line.ticks.add(*ticks)
        if numbers:
            line.numbers.add(*numbers)
