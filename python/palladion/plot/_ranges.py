"""Round steps and limits: the arithmetic every axis shares (`data_range`, axes that choose
their own steps, and the charts' scales)."""

from __future__ import annotations

import math
from collections.abc import Callable, Iterable, Mapping
from typing import NamedTuple

import numpy as np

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


def data_range(values, zero: bool = False, *, over=None) -> DataRange:
    """Round `(low, high, step)` that contain the data, for an axis's range.

    `values` is a list of numbers, or several (lists of lists, a dict's values), or a
    function, or a list holding functions, evaluated `over=(low, high)`:

        P.data_range([.32, .35, .36, 1])               # (0.2, 1.0, 0.2)
        P.data_range([.32, .35, .36, 1], zero=True)    # (0.0, 1.0, 0.2)
        P.data_range(lambda t: P.expr.exp(-t), over=(0, 2), zero=True)

    A function's extremes are looked for on a sampled grid: a spike narrower than about
    1/250 of the domain can be missed, so list its value beside the function,
    `data_range([f, 4], over=(0, 1))`.

    `zero=True` takes 0 in. Equal data get room on both sides."""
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
    v = float(value)  # a value that varies raises its own diagnostic here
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
