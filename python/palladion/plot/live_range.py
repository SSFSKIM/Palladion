"""Declared stops on a linear axis. The timeline animates one progress value; the
map, the graduations and the plot all read the same two stored range ends."""

from __future__ import annotations

import math

from palladion import expr as X
from palladion.core import Tracker
from palladion.mobject import ValueTracker


class LiveRange:
    """A route through (low, high) pairs for NumberLine or either range of Axes.

    Declare the stops up front so even the widest numbers have room. Animate with
    view.to((low, high), run_time=...) or view.to(i), in either direction. A move
    spanning several stops passes through them in order. Share the same view to
    move several axes together. low and high are expressions, never Python numbers.
    """

    def __init__(self, first, *others):
        self.stops = tuple(tuple(map(float, pair)) for pair in (first, *others))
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
            f = t if v == w else (X.exp(t * math.log(v / w)) - 1) / (v / w - 1)
            low = X.where(t <= 0, low, X.where(t >= 1, c, a + f * (c - a)))
            high = X.where(t <= 0, high, X.where(t >= 1, d, b + f * (d - b)))
        self._bounds.value = low, high
        self.low, self.high = (self._bounds.read("value", i) for i in (0, 1))

    def to(self, stop, **timing):
        """Move to a declared pair or its zero-based index, with the timing of .animate."""
        if not isinstance(stop, int) and tuple(stop) in self.stops:
            stop = self.stops.index(tuple(stop))
        if not isinstance(stop, int) or not 0 <= stop < len(self.stops):
            raise ValueError(f"LiveRange.to({stop!r}): choose one of {self.stops}, or declare it in LiveRange")
        return self._progress.animate(**timing).set_value(stop)


__all__ = ["LiveRange"]
