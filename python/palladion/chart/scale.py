"""One measured axis for a whole sequence of observations."""

from __future__ import annotations

import math

from palladion.text import Text


def _ticks(low, high, count):
    step = (high - low) / count
    if not math.isfinite(step) or not 1e-300 <= step <= 1e300:
        raise ValueError("rescale the data into a finite plotting range")
    unit = 10. ** math.floor(math.log10(step))
    spacing = next(m * unit for m in (1, 2, 5, 10) if m * unit >= step)
    first, last = math.floor(low / spacing), math.ceil(high / spacing)
    # Avoid extending the axis by a whole interval due to division rounding;
    # never let rounding exclude an actual data point.
    if first * spacing > low:
        first -= 1
    if last * spacing < high:
        last += 1
    return tuple(i * spacing for i in range(first, last + 1))


def _format(value, digits):
    for unit, suffix in ((1e12, "T"), (1e9, "B"), (1e6, "M"), (1e3, "k"), (1., "")):
        if abs(value) >= unit or not suffix:
            return f"{value / unit:.{digits}g}{suffix}"


def axis(values, length, key, *, vertical=False, zero=False):
    """Return ticks and their text handles. Reserve actual ink for each neighbour."""
    low, high = min(values), max(values)
    if zero:
        low, high = min(0., low), max(0., high)
    if low == high:
        if zero:
            high = 1.
        else:
            pad = max(1., .05 * abs(low))
            low, high = low - pad, high + pad
    for count in range(max(2, min(10, int(length / (0.75 if vertical else 1.1)))), 0, -1):
        ticks = _ticks(low, high, count)
        if len(ticks) < 2 or any(a >= b for a, b in zip(ticks, ticks[1:])):
            continue
        for digits in (6, 9, 12, 15, 17):
            texts = [_format(tick, digits) for tick in ticks]
            if len(set(texts)) == len(texts):
                break
        else:
            continue
        gap = length / (len(ticks) - 1)
        labels = []
        prev = None
        for i, text in enumerate(texts):
            label = Text(text, font_size=26, color="#efefef", key=key(i))
            size = label.height if vertical else label.width
            if prev is not None and .5 * (prev + size) + .08 > gap:
                break
            labels.append(label)
            prev = size
        else:
            return ticks, tuple(labels)
    raise ValueError("tick labels do not fit; increase height or width, or rescale the values")
