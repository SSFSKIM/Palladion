"""The straight lines a graph has at a place that may move: its tangent, and the secant through two of
its points (`axes.get_tangent_line`, `axes.get_secant_line`).

A line is drawn from its contact and its direction on screen, which is the graph's own there: the
derivative of what it was plotted from (`graphing._tangent`: the formula's, or the drawn chord of a
sampled plot), carried through the axes' map, whatever their units and scales. A tangent on a log axis
is therefore the straight line that touches the drawn curve.
"""

from __future__ import annotations

import math

from palladion import expr as X
from palladion.geometry.line import Line
from palladion.mobject.values import fold, is_expr, point

from ._derivative import derivative

STEEP = 1e9    # a slope past this is upright on any screen
MEET = 1e-7    # two points of a secant nearer than this share of 1 are one, and the secant the tangent there
SHARE = .4     # of the x axis: the length of a line that is given none


class GraphLine(Line):
    """A tangent or a secant of a graph, a `Line` that goes where its places on the graph go.

    `slope` is its slope in the axes' units, a number or an expression to show as it changes:
    `P.DecimalNumber(line.slope, value_range=(-3, 3))`. `get_slope()` is the same, where another
    `Line`'s is its slope on screen."""

    def __init__(self, start, end, slope, **kwargs):
        super().__init__(start, end, **kwargs)
        self.slope = slope

    def get_slope(self):
        return self.slope


def where(c, a, b):
    """`a` where `c`, else `b`, for numbers as for expressions."""
    return fold(X.where(c, a, b)) if any(isinstance(v, X.Expr) for v in (c, a, b)) else a if c else b


def at(roots, x) -> list:
    """Traced `roots` at `x`, for their parameter."""
    return [fold(v) for v in X.substitute(tuple(map(X.lift, roots)), {0: X.lift(x)})]


def lies(reader, x) -> tuple:
    """The data coordinates of the graph's point at input `x`."""
    return tuple(map(fold, reader.xy(x)[:2]))


def heads(reader, x, slope_of) -> tuple:
    """The graph's direction at input `x` in data coordinates, `(run, rise)`."""
    if not reader.path:
        return tuple(map(fold, slope_of(x)))
    try:  # a path of a parameter: each coordinate's own derivative
        return tuple(at(derivative(tuple(map(X.lift, reader.xy(X.param())[:2]))), x))
    except (NotImplementedError, TypeError, ValueError):
        a, b = sorted(map(float, (reader.graph.t_min, reader.graph.t_max)))
        h = 1e-4 * (b - a)
        lo, hi = where(x - h < a, a, x - h), where(x + h > b, b, x + h)
        return tuple(fold(v - u) for u, v in zip(reader.xy(lo), reader.xy(hi)))


def on_screen(reader, x, y, run, rise) -> tuple:
    """The direction `(run, rise)` of data at `(x, y)` as the axes draw it, of length 1, and the way
    their x runs there."""
    u = X.param()
    try:
        ex, ey = (at(derivative(tuple(map(X.lift, reader.map(*p)[:2]))), v) for p, v in (((u, y), x), ((x, u), y)))
    except NotImplementedError as e:
        raise NotImplementedError(f"a tangent or secant line needs the axes' scales as formulas: {e}") from None
    upright = abs(rise) > STEEP * abs(run)
    sign, rise = where(rise < 0, -1., 1.), where(upright, 0., rise)
    return unit([where(upright, sign * b, a * run + b * rise) for a, b in zip(ex, ey)]), ex


def unit(d) -> tuple:
    size = length_of(d)
    return tuple(fold(v / size) if is_expr(size) or size else math.nan for v in d)


def length_of(d):
    return fold(X.sqrt(d[0] * d[0] + d[1] * d[1])) if any(map(is_expr, d)) else math.hypot(*d)


def drawn(axes, reader, middle, d, ex, y, length, x_range, least, slope, style) -> GraphLine:
    """The line through screen point `middle` along `d`: `length` long about it, but `least` at least,
    or between two places in x."""
    if x_range is None:
        if length is None:
            length = SHARE * float(getattr(axes, "x_length", None) or 7.5)
        length = fold(length)
        if not is_expr(length) and not 0 < length < math.inf:
            raise ValueError(f"length is how long the line is on screen, in scene units, not {length!r}")
        if is_expr(least) or least > 0:
            length = X.maximum(length, least) if is_expr(length) or is_expr(least) else max(length, least)
        ends = -length / 2, length / 2
    else:
        if length is not None:
            raise TypeError("give length=, how long the line is on screen, or x_range=, where it starts and ends in x, "
                            "not both")
        if len(x_range) != 2:
            raise ValueError(f"x_range is where the line starts and ends in x, (low, high), not {x_range!r}")
        along = d[0] * ex[0] + d[1] * ex[1]  # what it goes along the x axis for each unit of its own
        flat = where(abs(along) > 1 / STEEP, along, math.nan)
        ends = []
        for p in (reader.map(v, y) for v in x_range):
            ends.append(((p[0] - middle[0]) * ex[0] + (p[1] - middle[1]) * ex[1]) / flat)
    if getattr(axes, "_live_ranges", False):
        ends = in_view(axes, middle, d, *ends)
    return GraphLine(*(point([middle[0] + s * d[0], middle[1] + s * d[1], 0.]) for s in ends), slope, **style)


def in_view(axes, middle, d, first, last) -> tuple:
    """Of the line from `first` to `last` along `d` from screen point `middle`, what is between the ends of
    the axes, which stand still while their ranges move: as the curve is cut. Where none of it is, a point."""
    corners, low, high = axes._window_corners(), X.minimum(first, last), X.maximum(first, last)
    for a, b in (corners[:2], corners[2:]):
        way = [fold(b[i] - a[i]) for i in (0, 1)]
        size = length_of(way)
        at, along = (fold(sum(v * w for v, w in zip(p, way)) / size) for p in ([middle[i] - a[i] for i in (0, 1)], d))
        runs = abs(along) > 1 / STEEP
        inside = [where(runs, (edge - at) / where(runs, along, 1.), far) for edge, far in ((0., -STEEP), (size, STEEP))]
        low, high = X.maximum(low, X.minimum(*inside)), X.minimum(high, X.maximum(*inside))
    return fold(X.minimum(low, high)), fold(high)


def over(rise, run):
    """A slope, infinite where the line is upright."""
    if is_expr(rise) or is_expr(run):
        return fold(rise / run)
    return rise / run if run else math.copysign(math.inf, rise) if rise else math.nan


def tangent(axes, reader, x, slope_of, length, x_range, style) -> GraphLine:
    x = fold(x)
    a, b = lies(reader, x)
    run, rise = heads(reader, x, slope_of)
    middle = reader.map(a, b)
    line = drawn(axes, reader, middle, *on_screen(reader, a, b, run, rise), b, length, x_range, 0., over(rise, run), style)
    line._at_plot_point(middle)
    return line


def secant(axes, reader, x1, x2, slope_of, length, x_range, style) -> GraphLine:
    x1, x2 = fold(x1), fold(x2)
    apart = fold(abs(x2 - x1) > MEET * (1. + abs(x1)))
    if not is_expr(apart) and not apart:
        return tangent(axes, reader, x1, slope_of, length, x_range, style)
    (a, b), (c, e) = lies(reader, x1), lies(reader, x2)
    p, q = reader.map(a, b), reader.map(c, e)
    way = where(x2 < x1, -1., 1.)
    gap = [fold(q[i] - p[i]) for i in (0, 1)]
    chord, slope = length_of(gap), over(e - b, c - a)
    d = [fold(way * v / chord) for v in gap]
    run, rise = heads(reader, x1, slope_of)
    there, ex = on_screen(reader, a, b, run, rise)
    if is_expr(apart):  # where the two meet, the tangent
        d, slope = [where(apart, u, v) for u, v in zip(d, there)], where(apart, slope, over(rise, run))
    middle = [fold((p[i] + q[i]) / 2) for i in (0, 1, 2)]
    line = drawn(axes, reader, middle, d, ex, b, length, x_range, chord, slope, style)
    line._at_plot_point(p)
    return line


__all__ = ["GraphLine"]
