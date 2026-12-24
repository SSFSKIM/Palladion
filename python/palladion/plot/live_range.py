"""Declared stops on a linear axis. The timeline animates one progress value; the
map, the graduations and the plot all read the same two stored range ends."""

from __future__ import annotations

import math
from fractions import Fraction

import numpy as np

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject import ValueTracker

from . import _fit
from ._ranges import multiple, multiples_of
from .scale import LinearBase


class LiveRange:
    """A route through (low, high) pairs for NumberLine or either range of Axes.

    Declare the stops up front so even the widest numbers have room. Animate with
    view.to((low, high), run_time=...) or view.to(i), in either direction. A move
    spanning several stops passes through them in order. Share the same view to
    move several axes together. low and high are expressions, never Python numbers.

    The axis chooses round numbers for what it shows. A stop may give its step, as an
    ordinary range does, and then every stop does: LiveRange((0, 8, 2), (3, 6, 1)). The steps
    are counted where an ordinary range counts them, from 0 where it holds 0 and else from its
    low end: (1, 9, 2), (1, 5, 1) shows 1 3 5 7 9, then 1 2 3 4 5. Where the stops have no such
    grid in common, as (1, 9, 2), (2, 10, 2), they are counted from 0: 2 4 6 8. The numbers
    are written as `numbers=` says, by a function of the value too:
    numbers=(P.multiples_of(P.PI, r"\\pi"), True).
    """

    def __init__(self, first, *others):
        self.given = None  # the step of each stop, where the author gave them
        try:
            self.stops = tuple(tuple(map(float, pair)) for pair in (first, *others))
        except (TypeError, ValueError):
            raise ValueError(f"LiveRange{(first, *others)}: give (low, high) pairs of numbers") from None
        if any(len(p) == 3 for p in self.stops):
            if not all(len(p) == 3 and p[2] > 0 and (p[1] - p[0]) / p[2] <= 100 for p in self.stops):
                raise ValueError(f"LiveRange{self.stops}: a step is the third number of every stop, (low, high, step), above "
                                 "0 and at most 100 of them; leave all of them out and the axis chooses")
            self.given, self.stops = tuple(p[2] for p in self.stops), tuple(p[:2] for p in self.stops)
        if len(self.stops) < 2 or any(len(p) != 2 or not p[0] < p[1] or not math.isfinite(p[1] - p[0])
                                      for p in self.stops):
            raise ValueError(f"LiveRange{self.stops}: give two or more finite (low, high) pairs, low below high")
        self._progress = ValueTracker(0.)
        self._bounds = Tracker(label="range")
        for (a, b), (c, d) in zip(self.stops, self.stops[1:]):
            if not 1e-12 <= (d - c) / (b - a) <= 1e12:
                raise ValueError(f"LiveRange: the scale changes by over 10¹² from {(a, b)} to {(c, d)}; "
                                 "add an intermediate stop")
        self._bounds.value = self._at(self._progress.value, X)
        self.low, self.high = (self._bounds.read("value", i) for i in (0, 1))

    def _at(self, progress, M):
        """The range at `progress`, an expression (`M` is `expr`) or an array (`M` is numpy)."""
        low, high = self.stops[0]
        for i, ((a, b), (c, d)) in enumerate(zip(self.stops, self.stops[1:])):
            t = progress - i
            # Interpolate about the fixed point of the two maps: a shared end,
            # for example, stays put. Equal spans give a pan.
            ratio = (d - c) / (b - a)
            # Avoid cancellation on a pan between nominally equal decimal spans.
            f = t if abs(ratio - 1.) < 1e-7 else (M.exp(t * math.log(ratio)) - 1) / (ratio - 1)
            low = M.where(t <= 0, low, M.where(t >= 1, c, a + f * (c - a)))
            high = M.where(t <= 0, high, M.where(t >= 1, d, b + f * (d - b)))
        return low, high

    @staticmethod
    def _check(scale):
        if scale is not None and (type(scale) is not LinearBase or scale.scale_factor != 1):
            raise ValueError(f"LiveRange is linear, not {type(scale).__name__}. Leave out scaling=, or use fixed ranges")

    def _plan(self, *args, **kwargs):
        return _RollingPlan(self, *args, **kwargs)

    def to(self, stop, **timing):
        """Move to a declared pair or its zero-based index, with the timing of .animate."""
        if isinstance(stop, (tuple, list)) and tuple(stop)[:2] in self.stops:
            stop = self.stops.index(tuple(stop)[:2])
        if not isinstance(stop, int) or not 0 <= stop < len(self.stops):
            raise ValueError(f"LiveRange.to({stop!r}): choose one of {self.stops}, or declare it in LiveRange")
        return self._progress.animate(**timing).set_value(stop)


__all__ = ["LiveRange"]


def _decimals(small, large):
    """The round steps that can number a span between these two, coarsest first: each one's name,
    its size, and the value of its k-th tick."""
    for power in range(math.ceil(math.log10(large)), math.floor(math.log10(small)) - 3, -1):
        for digit in (5, 2, 1):
            step = digit, power
            yield step, multiple(1, step), lambda k, step=step: multiple(k, step)


def _multiples(how, stops):
    """The same, of the multiples a `multiples_of` writes, and whether each is a multiple of the next."""
    if not (how.fractions or how.turns):  # decimals of the unit
        return lambda small, large: (
            (step, size * how.unit, lambda k, at=at: at(k) * how.unit)
            for step, size, at in _decimals(small / how.unit, large / how.unit)), False
    spans = [b - a for a, b in stops]
    rungs = how.rungs(min(spans) / 12, max(spans), nested=True)
    return lambda small, large: ((n, float(n) * how.unit, lambda k, n=n: float(k * n) * how.unit) for n in rungs), True


def _graduations(stops, rungs=_decimals):
    """Each possible value once, with its coarsest step. Visit only the part
    of a zoom where the step fits. Both bounds are affine in span, so cut
    each segment at twelve steps before enumerating the multiples."""
    values = {}
    for (a, b), (c, d) in zip(stops, stops[1:]):
        if b - a > d - c:
            a, b, c, d = c, d, a, b
        small, large = b - a, d - c
        for step, unit, at in rungs(small, large):
            if 12 * unit < small * (1 - 1e-10):
                continue
            t = 1. if 12 * unit >= large or small == large else max(0., (12 * unit - small) / (large - small))
            lo = min(a, a + t * (c - a))
            hi = max(b, b + t * (d - b))
            i, j = math.ceil(lo / unit - 1e-9), math.floor(hi / unit + 1e-9)
            _few(stops, j - i, len(values))
            for k in range(i, j + 1):
                v = at(k)
                if v not in values or unit > values[v][0]:
                    values[v] = unit, step, k
    return values


def _few(stops, *counts) -> None:
    if max(counts) > 256:
        raise ValueError(f"LiveRange{stops} would draw over 256 graduations: zoom out before panning, "
                         "or turn off the ticks and numbers")


class _Given:
    """The steps the author gave the stops of a route. `levels`, coarsest first, are every step
    drawn on it, as whole numbers of their greatest common part.

    At a stop its own step stands and nothing finer. Between two, the step passes through round
    multiples where the coarser is four or more of the finer. A level hands over to the next where
    the density of the numbers, going evenly from that of the one stop to that of the other, is
    half way between the two, or as soon as its numbers would touch."""

    FADE = .1  # of a move
    GRID = np.linspace(0, 1, 97)

    def __init__(self, view, numbers):
        self.view, first = view, view.given[0]
        given = [Fraction(s / first).limit_denominator(1000) for s in view.given]
        if any(abs(float(r) * first - s) > 1e-9 * s for r, s in zip(given, view.given)):
            raise ValueError(f"LiveRange: the steps {view.given} have no common part: give steps that are simple multiples "
                             "of one another")
        rungs = sorted({r for pair in zip(given, given[1:]) for r in _between(*sorted(pair))}, reverse=True)
        den = math.lcm(*(r.denominator for r in rungs))
        part = Fraction(math.gcd(*(int(r * den) for r in rungs)), den)
        self.levels = [int(r / part) for r in rungs]
        self.size = {m: float(r) * first for m, r in zip(self.levels, rungs)}
        self.at = [int(r / part) for r in given]  # the level of each stop
        self.part = Fraction(repr(first)) * part  # exact in decimals, as the author wrote them
        self.origin = self._origin(numbers)

    def _origin(self, numbers) -> Fraction:
        """The value the steps are counted from: one that each stop's would be counted from were it a range
        that stays (`_fit.Plan._stepped`), as numbers in multiples of a unit can write it; else 0."""
        steps = [Fraction(repr(s)) for s in self.view.given]
        bases = [Fraction(0) if a <= 0 <= b else Fraction(repr(a)) for a, b in self.view.stops]
        turns = min(1000, math.lcm(*self.at) // self.at[0])  # of the first step, until all meet again
        for v in (Fraction(0), *bases, *(bases[0] + k * steps[0] for k in range(1, turns))):
            if not all(_whole(float((v - base) / step)) for base, step in zip(bases, steps)):
                continue
            if isinstance(numbers, multiples_of) and not _whole(float(v) / numbers.unit, 64 if numbers.fractions else 1000):
                continue
            return v
        return Fraction(0)

    def values(self) -> dict:
        """Each value drawn on the route: `(size, level, k)`, of its coarsest level."""
        out = {}
        for i in range(len(self.at) - 1):
            lo, hi = self.view._at(i + self.GRID, np)
            for m in self.levels:
                on = self._stands(i, m)
                if m > max(self.at[i:i + 2]) or not on.any():
                    continue
                first = math.ceil((lo[on].min() - float(self.origin)) / self.size[m] - 1e-9)
                last = math.floor((hi[on].max() - float(self.origin)) / self.size[m] + 1e-9)
                _few(self.view.stops, last - first, len(out))
                for k in range(first * m, last * m + 1, m):
                    level = next(n for n in self.levels if k % n == 0)
                    out[float(self.origin + self.part * k)] = self.size[level], level, k
        return out

    def _stands(self, i: int, m: int, length: float = 0., room=None) -> np.ndarray:
        """Whether level `m` may be drawn, over the move from stop `i`: a coarser one always may, as
        part of the finer or in its place."""
        a, b = self.at[i:i + 2]
        lo, hi = self.view._at(i + self.GRID, np)
        spans, finest, coarsest = hi - lo, min(a, b), max(a, b)
        if m >= coarsest or m < finest:
            return np.full(97, m >= coarsest)
        dense = [math.log(self.size[n] / spans[k]) for n, k in ((a, 0), (b, -1))]
        want = np.exp((1 - self.GRID) * dense[0] + self.GRID * dense[1]) * spans
        coarser = min(n for n in self.levels if n > m)
        on = want < math.sqrt(self.size[m] * self.size[coarser])
        if room is not None:
            on &= self.size[m] * length / spans >= room[m]
        on = on if a < b else on[::-1]  # from the stop where it is drawn: up to the first point where it is not
        on[0], on[-1] = True, False
        on = np.logical_and.accumulate(on)
        return on if a < b else on[::-1]

    def shown(self, M, progress, length: float, room: dict) -> dict:
        """How much of each level is drawn at `progress`."""
        out = {}
        for m in self.levels:
            much = float(m >= self.at[0])
            for i in range(len(self.at) - 1):
                on = self._stands(i, m, length, room)
                if on[0] == on[-1]:
                    continue
                turns = int(np.flatnonzero(on != on[0])[0])  # faded within the points where it may be drawn
                a, b = (turns - 1) / 96 if on[0] else turns / 96, self.FADE * (-1 if on[0] else 1)
                a, b = sorted((a, min(max(a + b, 0.), 1.)))
                a, b = (a, max(b, a + 1 / 96)) if a < .5 else (min(a, b - 1 / 96), b)  # at the very end of the move
                change = M.minimum(1., M.maximum(0., (progress - (i + a)) / (b - a)))
                much = much + change if on[-1] else much - change
            out[m] = much
        return out

    def strength(self, M, on: dict, k: int):
        """How much of the `k`-th part from the origin is drawn: all that the finest level drawn holds, evenly
        spaced. Where that level does not hold the last one's, one goes before the other comes."""
        visible = float(k % self.levels[0] == 0)
        for last, m in zip(self.levels, self.levels[1:]):
            if isinstance(on[m], float) and on[m] == 0.:
                continue
            if k % m:
                visible = visible * M.maximum(0., 1 - 2 * on[m])
            else:
                visible = M.maximum(visible, on[m] if last % m == 0 else M.maximum(0., 2 * on[m] - 1))
        return visible


def _whole(v: float, parts: int = 1) -> bool:
    """Whether `v` is a whole number, or one over at most `parts`."""
    return abs(v - Fraction(v).limit_denominator(parts)) < 1e-9 * max(1., abs(v))


def _between(fine: Fraction, coarse: Fraction) -> list[Fraction]:
    """The steps from one to the other, by twos and fives in turn while the ratio holds them."""
    left = coarse / fine
    if left.denominator > 1 or left < 4:
        return [fine, coarse]
    out, left, last = [fine], int(left), 1
    while left > 1:
        order = (5, 2, 3) if last == 2 else (2, 5, 3)
        last = next((p for p in order if left % p == 0), None) or next(p for p in range(7, left + 1) if left % p == 0)
        out.append(out[-1] * last)
        left //= last
    return out


def _rise(M, gap, rests, width=.12):
    """Fade in across a clearance, finishing before any declared rest."""
    width = min([width, *(v * .95 for v in rests if v > 1e-8)])
    return M.minimum(1., M.maximum(0., (gap - 1e-9) / width))


class _RollingPlan(_fit.Plan):
    """Hang the envelope of the moving numbers at both ends for the ordinary
    fit. Once it has fixed the line, each number moves inside that reservation."""

    def __init__(self, view, says, name, dim, terms, config, numbers, **kwargs):
        if not isinstance(numbers, bool) and not callable(numbers):
            raise ValueError(f"{says}: LiveRange chooses the values to number, not {numbers!r}. Give True, False or how to "
                             'write a value (lambda v: f"{v:g} s", or P.multiples_of(P.PI, r"\\pi")), and to choose them the '
                             "step of each stop, LiveRange((0, 8, 2), (3, 6, 1))")
        kwargs["choose"] = True
        super().__init__(says, name, dim, terms, config, numbers, **kwargs)
        self.view = view
        self.chosen = False
        self._steps = iter(())
        self.ticks, self.ticked = [], []
        self.given = _Given(view, numbers) if view.given else None
        self.nested, rungs = False, _decimals
        if isinstance(numbers, multiples_of):
            rungs, self.nested = _multiples(numbers, view.stops)
        self.plain = bool(self.length and (says == "NumberLine" or not numbers)) and not self.given and rungs is _decimals
        drawn = numbers or config.get("include_ticks", True)
        self.steps = {} if not drawn else self.given.values() if self.given else _graduations(view.stops, rungs)
        self.marks = {v: self._label(v, self._written([v - self.steps[v][0], v]))
                      for v in self._numbered(numbers)}

    def _numbered(self, numbers) -> list:
        """The values that can get a number, none of which the author's decimals would round."""
        values = [v for v in sorted(self.steps) if numbers and v not in self.exclude]
        given = (self.config.get("decimal_number_config") or {}).get("num_decimal_places")
        if given is not None and self.write is None and (wrong := [v for v in values if _fit._places([v], self.steps[v][0]) > given]):
            v = min(wrong, key=lambda v: (-self.steps[v][0], abs(v)))
            raise ValueError(f"{self.says}: num_decimal_places={given} would write {v:.12g} as {v:.{given}f}, and a move "
                             f"through {self.view.stops} can number it: leave num_decimal_places out, and each number "
                             "is written in full")
        return values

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
        if self.given:
            pitches = self._rooms(n, d)
        obstacles = list(self._obstacles(fit))
        tip = 0. if self.over else self.tip
        angle = line.get_angle()
        ticks, numbers = [], []
        progress = np.concatenate([np.linspace(i, i + 1, 97) for i in range(len(self.view.stops) - 1)])
        with np.errstate(over="ignore", invalid="ignore"):  # a segment's formula far outside it, not taken there
            ever = _Shown(self, np, progress, n, tip, pitches, levels, obstacles)
        shown = _Shown(self, X, self.view._progress.value, n, tip, pitches, levels, obstacles)

        def plain(strength) -> bool:
            """Whether a mark is past half its strength at a stop, or for a twentieth of a
            move. One that is not would be a flicker, or in no frame at all: it is not made."""
            strong = np.broadcast_to(strength, progress.shape).reshape(-1, 97) > .5
            return bool(strong[:, [0, -1]].any() or (strong.sum(axis=1) >= 5).any())

        for v in sorted(self.steps):
            show_tick = line.include_ticks and not (line.exclude_origin_tick and not v) and plain(ever.tick(v))
            show_number = v in self.marks and plain(ever.number(v))
            if not show_tick and not show_number:
                continue
            point = line.n2p(X.maximum(shown.lo, X.minimum(shown.hi, v)))
            if show_tick:
                size = line.tick_size * (line.longer_tick_multiple if v in line.numbers_with_elongated_ticks else 1)
                tick = line._tick(v, size, line._part_key("tick"), angle, point=point)
                tick.node.opacity = shown.tick(v)
                ticks.append(tick)
            if show_number:
                l = self.marks[v]
                l.mob.shift(point - l.point)
                l.mob.node.key = line._part_key("number")
                l.mob.node.opacity = shown.number(v)
                numbers.append(l.mob)
        if ticks:
            line.ticks.add(*ticks)
        if numbers:
            getattr(line, "numbers" if self.write is None else "labels").add(*numbers)

    def _rooms(self, length: float, d: int) -> dict:
        """What the numbers of each level the author gave need between them, where they stand at
        rest; refused where they touch there."""
        out = {}
        for m in self.given.levels:
            boxes = [label.box for v, label in self.marks.items() if self.steps[v][2] % m == 0]
            out[m] = max((-b[d] for b in boxes), default=0.) + max((b[d + 2] for b in boxes), default=0.) + _fit.TOUCH
        for (a, b), step, m in zip(self.view.stops, self.view.given, self.given.at):
            here = [label.box for v, label in self.marks.items() if self.steps[v][2] % m == 0 and a - 1e-9 <= v <= b + 1e-9]
            if len(here) < 2:
                continue
            need = max(-b[d] for b in here) + max(b[d + 2] for b in here) + _fit.TOUCH
            if step * length / (b - a) < need - 1e-9:
                raise ValueError(f"{self.says}: at the stop {(a, b, step)} the numbers touch, {step * length / (b - a):.2f} apart "
                                 f"on a line {length:.2f} long: give that stop a larger step, or leave the steps out of "
                                 f"every stop, or make the numbers smaller ({self.smaller})")
        return out


class _Shown:
    """How much of each tick and number shows at `progress`: expressions to draw with (`M` is
    `expr`), or arrays over the whole route (`M` is numpy)."""

    def __init__(self, plan, M, progress, length, tip, pitches, levels, obstacles):
        self.plan, self.M, self.progress = plan, M, progress
        self.n, self.tip, self.obstacles = length, tip, obstacles
        stops = plan.view.stops
        self.lo, self.hi = (plan.view.low, plan.view.high) if M is X else plan.view._at(progress, M)
        spans = [b - a for a, b in stops]
        self.on = plan.given.shown(M, progress, length, pitches) if plan.given else {
            scale: _rise(M, step * length / (self.hi - self.lo) - pitches[scale],
                         [step * length / s - pitches[scale] for s in spans])
            for step, scale in levels if step * length > min(spans) * pitches[scale]}
        self.bare = plan.plain and plan.low.is_integer()

    def _places(self, v):
        n = self.n
        return n * (v - self.lo) / (self.hi - self.lo), [n * (v - a) / (b - a) for a, b in self.plan.view.stops]

    def tick(self, v):
        M, on, (_, scale, k) = self.M, self.on, self.plan.steps[v]
        if scale not in on:
            return 0.
        at, positions = self._places(v)
        visible = on[scale]
        if self.plan.given:
            visible = self.plan.given.strength(M, on, k)
        # 1, 2, 5 nest except at the handoff from halves to fifths. The .5s go
        # before any fifth comes, so what stands on the line is evenly spaced at
        # every instant: .5 beside .2 and .8 reads as steps of a quarter with
        # wrong numbers. The .5s come back with the tenths.
        digit, power = (1, 0) if self.plan.given or self.plan.nested else scale
        if digit == 5 and k % 2:
            visible = visible * M.maximum(1 - 2 * on.get((2, power), 0.), on.get((1, power), 0.))
        elif digit == 2:
            visible = M.maximum(0., 2 * visible - 1.)
        # A bare line starts with Manim's unit step. Blend in finer
        # graduations once the first move has begun.
        if self.bare and not v.is_integer():
            visible = visible * M.minimum(1., M.maximum(0., self.progress * 4.))
        # Keep an endpoint fully visible. Just beyond the end it fades
        # in place rather than encroaching on the neighbouring area.
        n, tip = self.n, self.tip
        return visible * (1 - _rise(M, M.maximum(-at, at - n + tip), [max(-p, p - n + tip) for p in positions], .08))

    def number(self, v):
        visible = self.tick(v)
        at, positions = self._places(v)
        for a, b in self.obstacles:
            visible = visible * _rise(self.M, self.M.maximum(a - at, at - b), [max(a - p, p - b) for p in positions])
        return visible
