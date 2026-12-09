"""`Axes`: two number lines and the map between axis and scene coordinates (C3 AD12; V7 owns plots).

Ported from `manim/mobject/graphing/coordinate_systems.py` (`Axes`, `_origin_shift`) and
`manim/mobject/graphing/number_line.py` (`NumberLine`: its length, tip and ticks) of
Manim CE 0.20.1 (MIT: the licences of 3Blue1Brown and of the Manim Community developers,
MANIM-LICENSE.txt and MANIM-LICENSE.community.txt beside this file): the arithmetic that
places the axes, their tips and ticks, and `c2p`/`p2c`, for linear axes. Numbers, labels
and other scalings are V7's.

The axes own their number lines (a grouping owner: its node scopes their identities,
and a base edit reaches their paths, as Manim's `VGroup` does); `c2p` follows the
axes wherever they are moved. `plot(fn)`
returns a handle whose node traces `fn` to a core `ParametricCurve` in scene
coordinates; with `samples=n`, or when `fn` cannot be traced, it samples `fn` at build
into a `SampledCurve`. Like Manim's, a plot is not part of the axes: add it to the
scene.
"""

from __future__ import annotations

import numpy as np

from palladion.core import Group, ParametricCurve, SampledCurve
from palladion.mobject.handle import Mobject
from palladion.mobject.placement import _numbers
from palladion.mobject.owner import Owner
from palladion.mobject.style import apply_style
from palladion.mobject.values import as_point
from palladion.mobject.vmobject import VMobject
from palladion.theme.colors import WHITE

TIP_LENGTH = 0.35  # DEFAULT_ARROW_TIP_LENGTH: a number line's tip_width and tip_height
TICK_SIZE = 0.1
AXIS_STROKE_WIDTH = 2.0
PLOT_STROKE_WIDTH = 4.0
DEFAULT_SAMPLES = 1024


def _origin_shift(lo: float, hi: float) -> float:
    """Where the other axis crosses: 0 when the range holds it, else its nearer end."""
    return 0.0 if lo <= 0 <= hi else (lo if lo > 0 else hi)


def _range(r, what: str) -> tuple[float, float, float]:
    r = tuple(float(v) for v in r)
    if len(r) == 2:
        r = (*r, 1.0)
    if len(r) != 3 or not r[0] < r[1] or not r[2] > 0:
        raise ValueError(f"{what} is (min, max[, step]) with min < max and step > 0, got {r!r}")
    return r


def _tick_range(lo: float, hi: float, step: float, tip: bool) -> np.ndarray:
    """NumberLine.get_tick_range for a linear axis whose origin tick is excluded (as
    Axes sets it): from the lower bound when the range is on one side of zero, else
    outward from zero both ways."""
    if not tip:
        hi += 1e-6
    if lo < hi < 0 or hi > lo > 0:
        return np.arange(lo, hi, step)
    start = step
    below = np.arange(start, np.abs(lo) + 1e-6, step) * -1
    above = np.arange(start, hi, step)
    return np.unique(np.concatenate((below, above)))


class NumberLine(Owner):
    """One axis: its line, tip and ticks as paths (a grouping owner; V7 owns the full class)."""

    RIGID = False

    def __init__(self, line: VMobject, tip: VMobject | None, ticks: VMobject | None, lo: float, line_end: float):
        parts = [p for p in (line, tip, ticks) if p is not None]
        super().__init__(Group(type_name="NumberLine"), *parts)
        self.line, self.tip, self.ticks = line, tip, ticks
        self._lo, self._line_end = lo, line_end

    def number_to_point(self, number):
        """The scene point of `number` on this axis, wherever the axis now is."""
        start, end = self.line.get_start(), self.line.get_end()
        return start + (end - start) * ((number - self._lo) / (self._line_end - self._lo))

    n2p = number_to_point


class Axes(Owner):
    RIGID = False

    def __init__(self, x_range=(-7, 7, 1), y_range=(-4, 4, 1), *, x_length: float = 12.0, y_length: float = 6.0,
                 tips: bool = True, key: str | None = None):
        self.x_range, self.y_range = _range(x_range, "x_range"), _range(y_range, "y_range")
        self.x_length, self.y_length = float(x_length), float(y_length)
        self.tips = bool(tips)
        x0, x1, _ = self.x_range
        y0, y1, _ = self.y_range
        self._unit = (self.x_length / (x1 - x0), self.y_length / (y1 - y0))
        self._mid = ((x0 + x1) / 2, (y0 + y1) / 2)
        cy = self._c2p0(0, _origin_shift(y0, y1))[1]
        cx = self._c2p0(_origin_shift(x0, x1), 0)[0]
        x_axis = self._axis(self.x_range, lambda v: (self._c2p0(v, 0)[0], cy), (1.0, 0.0), self._unit[0])
        y_axis = self._axis(self.y_range, lambda v: (cx, self._c2p0(0, v)[1]), (0.0, 1.0), self._unit[1])
        super().__init__(Group(key=key, type_name="Axes"), x_axis, y_axis)
        self.x_axis, self.y_axis = x_axis, y_axis

    def _axis(self, r, at, d, unit) -> NumberLine:
        lo, hi, step = r
        a, b = np.array((*at(lo), 0.0)), np.array((*at(hi), 0.0))
        d3 = np.array((*d, 0.0))
        n = np.array((-d[1], d[0], 0.0))  # the normal, to the left of the direction
        end = b - TIP_LENGTH * d3 if self.tips else b
        line = VMobject(stroke_width=AXIS_STROKE_WIDTH).set_points_as_corners([a, end])
        tip = None
        if self.tips:
            base = b - TIP_LENGTH * d3
            tip = VMobject(color=WHITE, fill_opacity=1.0, stroke_width=AXIS_STROKE_WIDTH).set_points_as_corners(
                [b, base + n * TIP_LENGTH / 2, base - n * TIP_LENGTH / 2, b])
        values = _tick_range(lo, hi, step, self.tips)
        ticks = None
        if values.size:
            ticks = VMobject(stroke_width=AXIS_STROKE_WIDTH)
            for v in values:
                p = np.array((*at(v), 0.0))
                ticks.start_new_path(p - n * TICK_SIZE)
                ticks.add_line_to(p + n * TICK_SIZE)
        line_end = hi - TIP_LENGTH / unit if self.tips else hi
        return NumberLine(line, tip, ticks, lo, line_end)

    def _c2p0(self, x, y):
        return np.array([(x - self._mid[0]) * self._unit[0], (y - self._mid[1]) * self._unit[1], 0.0])

    def c2p(self, x, y):
        """The scene point of axis coordinates (x, y), wherever the axes now are (Manim's
        `coords_to_point`: the origin plus each axis's step from it)."""
        x0, x1, _ = self.x_range
        y0, y1, _ = self.y_range
        origin = self.x_axis.number_to_point(_origin_shift(x0, x1))
        y_origin = self.y_axis.number_to_point(_origin_shift(y0, y1))
        return origin + (self.x_axis.number_to_point(x) - origin) + (self.y_axis.number_to_point(y) - y_origin)

    coords_to_point = c2p

    def p2c(self, point):
        """The axis coordinates (x, y) of a scene point."""
        o = _numbers(self.c2p(0, 0), "p2c")
        ex = _numbers(self.c2p(1, 0), "p2c") - o
        ey = _numbers(self.c2p(0, 1), "p2c") - o
        p = _numbers(as_point(point), "p2c") - o
        (x, y), *_ = np.linalg.lstsq(np.column_stack([ex, ey]), p, rcond=None)
        return (float(x), float(y))

    point_to_coords = p2c

    def plot(self, fn, x_range=None, *, samples: int | None = None, key: str | None = None, **style) -> Mobject:
        """The graph of y = fn(x) over `x_range` (the axes' by default) in scene coordinates,
        where the axes are when it is made (as in Manim, a plot is not part of the axes)."""
        x0, x1 = (self.x_range[0], self.x_range[1]) if x_range is None else (float(x_range[0]), float(x_range[1]))
        o = _numbers(self.c2p(0, 0), "plot")
        ex, ey = _numbers(self.c2p(1, 0), "plot") - o, _numbers(self.c2p(0, 1), "plot") - o
        if ex[1] != 0 or ex[2] != 0 or ey[0] != 0 or ey[2] != 0:
            raise NotImplementedError("a plot on turned axes is V7's")
        ux, uy = ex[0], ey[1]
        mx, my = (self._mid if (ux, uy) == self._unit and np.array_equal(o, self._c2p0(0, 0)) else
                  (-o[0] / ux, -o[1] / uy))
        style = {"color": WHITE, "stroke_width": PLOT_STROKE_WIDTH, **style}
        curve = None
        if samples is None:
            try:
                curve = ParametricCurve(lambda t: ((t - mx) * ux, (fn(t) - my) * uy), (x0, x1), key=key)
            except Exception:  # fn needs a number (float(), math, .real, ...): sample it; a real error shows there
                curve = None
        if curve is None:
            sx = ((x0 - mx) * ux, (x1 - mx) * ux)
            # fn is called inside its authored domain: the map back from scene x is clamped
            # to it, so rounding cannot step past an endpoint (sqrt at -2e-16).
            lo, hi = min(x0, x1), max(x0, x1)
            curve = SampledCurve(lambda X: (float(fn(min(max(X / ux + mx, lo), hi))) - my) * uy, sx,
                                 DEFAULT_SAMPLES if samples is None else int(samples), key=key)
        return Mobject(apply_style(curve, **style))
