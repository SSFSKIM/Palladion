"""Round steps and limits: the arithmetic every axis shares (`data_range`, axes that choose
their own steps, and the charts' scales)."""

from __future__ import annotations

import bisect
import math
from collections.abc import Callable, Iterable, Mapping
from typing import NamedTuple

import numpy as np

from ._values import varies

STEPS = 5       # a data range holds at least its data in about this many steps
_SAMPLES = 257  # where a function's extremes are looked for, before they are narrowed down


def round_step(size: float) -> tuple[int, int]:
    """The smallest 1, 2, 5 or 10 times a power of ten that is `size` or more, as
    `(digit, exponent)`."""
    if not math.isfinite(size) or not 1e-300 <= size <= 1e300:
        raise ValueError("rescale the data into a finite plotting range")
    exponent = math.floor(math.log10(size))
    unit = 10. ** exponent
    return next(m for m in (1, 2, 5, 10) if m * unit >= size), exponent


def around(low: float, high: float, at: Callable[[int], float], spacing: float) -> tuple[int, int]:
    """The first and last step to hold `low` and `high`, step `i` standing at `at(i)`."""
    first, last = math.floor(low / spacing), math.ceil(high / spacing)
    # Rounding in the division never leaves a data point outside.
    if at(first) > low:
        first -= 1
    if at(last) < high:
        last += 1
    return first, last


def multiple(i: int, step: tuple[int, int]) -> float:
    """`i` round steps, as the number its decimal digits name (3 steps of 0.1 are 0.3)."""
    return float(f"{i * step[0]}e{step[1]}")


class DataRange(NamedTuple):
    """Round limits and a step, usable as `x_range` or `y_range`. The step was chosen for
    the data and not by the author, so axes that number themselves may choose another."""

    low: float
    high: float
    step: float


class BarRange(DataRange):
    """The range of an axis that bars stand along (`bar_range`): half a bar of room at each end,
    ticks at bars, and the names of the bars where they have names. The other axis stands at
    its low end, clear of the first bar."""

    at: tuple[float, ...] = ()           # where the bars in it stand, of every set
    first = 0.0                          # the first bar of the set that is widest apart, by `step`
    names: dict[float, str] | None = None
    places: dict[str, float] | None = None  # where each name stands, those the range leaves out too
    sets: tuple = ()                     # the places of each set of bars that stand at numbers, and its spacing
    trim = 0.0                           # how low the bars left out at the ends are, of the highest

    def steps(self):
        """Each step an axis can tick bars at, finest first, and its ticks."""
        # From zero, as numbers are read (10, 20, 30), where bars stand on whole steps from it.
        whole = abs(self.first / self.step - round(self.first / self.step)) < 1e-6
        base, last = 0.0 if whole else self.first, []
        a, b = ((v - base) / self.step for v in (self.low, self.high))
        even = all(self._bar_at(base + k * self.step) for k in range(math.ceil(a - 1e-9), math.floor(b + 1e-9) + 1))
        for power in range(18):
            for digit in (1, 2, 5):
                every = digit * 10**power
                i, j = math.ceil(a / every - 1e-9), math.floor(b / every + 1e-9)
                step, ticks = every * self.step, [base + k * every * self.step for k in range(i, min(j, i + 13) + 1)]
                if not even and (len(ticks) < 2 or not all(map(self._bar_at, ticks))):  # some have no bar
                    ticks = self._apart(step)
                    step = min((q - p for p, q in zip(ticks, ticks[1:])), default=step)
                if len(ticks) > 13 or ticks == last:
                    continue
                if not ticks or len(ticks) == 1 and every > 1:
                    return
                last = ticks
                yield step, [_tidy(v, self.step) for v in ticks]

    def _bar_at(self, v: float) -> bool:
        i = bisect.bisect_left(self.at, v - 1e-6 * self.step)
        return i < len(self.at) and self.at[i] <= v + 1e-6 * self.step

    def _apart(self, room: float) -> list[float]:
        """Bars at least `room` from each other, from the first on."""
        out = [self.at[0]]
        for v in self.at[1:]:
            if v - out[-1] >= room - 1e-6 * self.step:
                out.append(v)
        return out


def _tidy(v: float, step: float) -> float:
    """`v` as its first twelve digits name it, where they place it among steps of `step`."""
    short = float(f"{v:.12g}") + 0.0
    return short if abs(short - v) <= 1e-6 * step else v


def data_range(values, zero: bool = False, *, over=None, headroom: float = 0., margin: float = 0.) -> DataRange:
    """Round `(low, high, step)` that contain the data, for an axis's range.

    `values` is a list of numbers, or several (lists of lists, a dict's values), or a
    function, or a list holding functions, evaluated `over=(low, high)`:

        P.data_range([.32, .35, .36, 1])               # (0.2, 1.0, 0.2)
        P.data_range([.32, .35, .36, 1], zero=True)    # (0.0, 1.0, 0.2)
        P.data_range(lambda t: P.expr.exp(-t), over=(0, 2), zero=True)

    A function's extremes are looked for on a sampled grid: a spike narrower than about
    1/250 of the domain can be missed, so list its value beside the function,
    `data_range([f, 4], over=(0, 1))`.

    `zero=True` takes 0 in. Equal data get room on both sides.

    `headroom=.1` leaves at least a tenth of the data's extent free above the greatest value,
    for a label over it, and with `zero=True` below the least too where that is negative:

        P.data_range([3.92], zero=True)                 # (0.0, 4.0, 1.0)
        P.data_range([3.92], zero=True, headroom=.1)    # (0.0, 5.0, 1.0)

    `margin=.1` leaves that much at both ends, for a curve whose least value is labelled as
    its greatest is, or data with labels on both sides:

        P.data_range(P.expr.sin, over=(0, 6), headroom=.1)   # (-1.0, 1.5, 0.5), and a label under -1 is on the axis
        P.data_range(P.expr.sin, over=(0, 6), margin=.1)     # (-1.5, 1.5, 0.5)

    With `zero=True` neither passes 0 where no value does: bars stand on it."""
    for name, share in (("headroom", headroom), ("margin", margin)):
        if isinstance(share, bool) or not (isinstance(share, (int, float)) and 0 <= share < math.inf):
            raise ValueError(f"data_range({name}={share!r}): the share of the data's extent to leave free, as .1")
    if headroom and margin:
        raise ValueError(f"data_range(headroom={headroom:g}, margin={margin:g}): headroom= leaves room over the data and "
                         "margin= over and under them: give one")
    found, functions = [], []
    _collect(values, found, functions)
    if over is not None:
        if not functions:
            raise TypeError("data_range(values, over=...): over= is the domain of a function, and values holds "
                            "none: leave it out")
        try:
            a, b = (float(v) for v in over)
        except (TypeError, ValueError):
            raise TypeError(f"data_range(f, over={over!r}): over= is the function's domain, (low, high)") from None
        if not (math.isfinite(a) and math.isfinite(b) and a < b):
            raise ValueError(f"data_range(f, over={over!r}): over= is (low, high), finite and with low below high")
    elif functions:
        raise TypeError("data_range(f): a function needs its domain: data_range(f, over=(low, high))")
    for f in functions:
        found += _extremes(f, a, b)
    if not found:
        raise ValueError("data_range(values): there are no values to contain")
    low, high = min(found), max(found)
    if zero:
        low, high = min(0., low), max(0., high)
    if low == high:
        if zero:
            high = 1.
        else:
            size = abs(low)
            pad = max(min(1., size), .05 * size) or 1.
            low, high = low - pad, high + pad
    room = (headroom or margin) * (high - low)
    low = low - room if low < 0 and zero or margin and not zero else low
    high = high + room if high > 0 or not zero else high
    try:
        step = round_step((high - low) / STEPS)
        while True:
            first, last = around(low, high, lambda i: multiple(i, step), multiple(1, step))
            out = DataRange(multiple(first, step), multiple(last, step), multiple(1, step))
            if out.low + out.step > out.low and out.high - out.step < out.high:
                return out
            step = (step[0], step[1] + 1)  # finer than floats at this size can tell apart
    except (ValueError, OverflowError):
        raise ValueError(f"data_range(values): values from {low:g} to {high:g} are outside what an axis can show: "
                         "rescale them") from None


def _collect(values, found: list, functions: list) -> None:
    """The numbers and the functions in `values`, however they are nested."""
    if callable(values):
        functions.append(values)
    elif isinstance(values, Mapping):
        _collect(list(values.values()), found, functions)
    elif isinstance(values, np.ndarray) and values.ndim == 0:
        _collect(values.item(), found, functions)
    elif isinstance(values, Iterable) and not isinstance(values, (str, bytes)):
        for v in values:
            _collect(v, found, functions)
    else:
        if isinstance(values, (str, bytes, bool, complex)) or not hasattr(values, "__float__"):
            raise TypeError(f"data_range(values): {values!r} is not a number: give numbers, lists of numbers or "
                            "functions with over=(low, high)")
        found.append(_finite(values, ""))


def _finite(value, where: str) -> float:
    if varies(value):
        raise ValueError("data_range(values): a value moves, and the range of an axis stays: give the least and the "
                         "greatest it reaches, data_range([0, 15])")
    v = float(value)
    if not math.isfinite(v):
        raise ValueError(f"data_range(values): the data hold {v}{where}, which has no place on an axis: leave it out")
    return v


def _extremes(f, a: float, b: float) -> list[float]:
    """The least and greatest `f` found on [a, b]: samples, then finer ones about each extreme."""
    def at(x: float) -> float:
        try:
            return _finite(f(x), f" (the function at {x:g})")
        except (ZeroDivisionError, OverflowError):
            raise ValueError(f"data_range(f, over=...): the function has no finite value at {x:g}: give a domain "
                             "without that point") from None

    first = [(at(x), x) for x in np.linspace(a, b, _SAMPLES).tolist()]
    out = []
    for best in (min, max):
        y, x = best(first)
        half = (b - a) / (_SAMPLES - 1)
        for _ in range(6):
            y, x = best((at(t), t) for t in np.linspace(max(a, x - half), min(b, x + half), 17).tolist())
            half /= 8
        out.append(best(y, best(first)[0]))
    return out


__all__ = ["data_range"]
