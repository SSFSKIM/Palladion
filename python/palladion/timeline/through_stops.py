"""A value through stops in time (`P.stops`): what it is at which second, as one formula of the time that whatever takes a
value reads.

**The curve.** Between two stops, `u` from 0 to 1, it is the polynomial of the fifth degree with the slope of each stop and
no acceleration there, so value, slope and acceleration go on through every stop. A slope is 0 at both ends and where the
values turn or stay, else `2ab/(a + b)` of the rises a second `a` and `b` before and after it.

**It never swings past a stop.** Of a rise of 1 with the slopes `p` and `q` at its ends, in units of that rise, the slope is

    30 u²(1-u)² - p (1-u)²(5u+1)(3u-1) - q u²(5(1-u)+1)(3(1-u)-1) = u²(1-u)² (30 - p f(u) - q f(1-u)),  f(u) = 15 - 2/u - 1/u².

`f` grows up to `f(1) = 12` and is concave, so `f(u) + f(1-u)` is at most twice `f(1/2)`, 14. `2ab/(a + b)` has the sign of
both rises and is at most twice the smaller, so `p` and `q` lie from 0 to 2: where `f(u)` and `f(1-u)` are both above 0 what
is taken off is at most 2 · 14, and where one is not, at most 2 · 12. Both are under 30: between two stops it only rises or
only falls. (`ratio=True` is the same of the logarithms.)

**The formula.** The parts are chosen by halves, so hundreds of stops nest as deep as their number has binary digits. What it
holds at a stop, before the first and after the last is the stop's own number, not one that rounding made: a frame that
holds is the same frame.

**Stops at moments of the script.** When an action or a word is, the solve says. Until then such a value is a node of
Python's own (`expr.STOPS`), which `moments.settle` writes out by this same curve (`Course.written`).
"""

from __future__ import annotations

import math
from collections.abc import Mapping
from fractions import Fraction
from typing import NamedTuple

import numpy as np

from palladion import expr as X
from palladion.core.timing import FLICKS_PER_SECOND
from palladion.expr import Expr, call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import fold, point
from palladion.paint.gradients import _TO_LAB, _TO_LMS, MIXES, Paint, _mixing
from palladion.theme.colors import Color, LiveColor, _computed, color, linear_to_srgb, srgb_to_linear

__all__ = ["stops"]

_NUMBERS = int, float, np.integer, np.floating
_LEAST = 1 / FLICKS_PER_SECOND  # seconds: nothing in a film is nearer


def stops(places, *, time=None, ratio: bool = False, mix: str | None = None):
    """A value that is `places[second]` at each second of `places` and goes smoothly between them, as a shot is thought:

        view.distance = P.stops({0: 3, 1.5: 3.2, 5: 90, 8: 80}, ratio=True)
        sun.set(strength=P.stops({0: 1, 5.4: .1}))
        ship.move_to(P.stops({0: (0, 0, 0), 4: (9, 2, 0), 6: (12, 2, 1)}))
        wall.set_fill(P.stops({2: "#1d2026", 3: P.GOLD}))

    It is a value like a tracker's: any property takes it, and so do formulas, `P.stops({0: 0, 3: 90}) * P.DEGREES`. It starts
    and ends at rest, stands still for a moment where the values turn or stay, goes through the other stops without
    stopping, and never swings past one. Before the first stop and after the last it holds. For a shot that moves as it
    begins or ends, put stops outside it: `{-2: ..., 10: ...}`.

    Values are numbers, points or colours, all of one kind; each may follow a value itself. Colours mix as in a gradient,
    `mix="oklab"` unless you say `"srgb"` or `"linear"`. Three plain numbers are a point, unless another stop is a colour or
    `mix=` is given. `ratio=True` goes by equal factors and not by equal steps, as a camera's distance or a size should, from 3
    to 90 say.

    Seconds are the scene's, in rising order. A stop may be a moment of the script instead: `{0: 1, words.end: 3, go.start + 2: 5}`,
    of a narration, a word of it, or what is given to `scene.play(go)`.

    `time=` is what the seconds are read from, `X.time()` unless said: `time=X.time() - row.late` has each copy do the same a
    little later, `time=X.time(since=go)` counts from the action `go`."""
    times, given = _places(places)
    kind, values = _of_one_kind(times, given, mix)
    clock = _clock(time)
    if ratio:
        _by_factors(kind, times, values)
    mix = mix or "oklab"
    moves = kind == "colour" and not all(_same([v[k] for v in values]) for k in range(3))
    if moves:
        values = [_into(v, mix) for v in values]
    course = Course(times, bool(ratio), call_site())
    out = [course.of(clock, [v[k] for v in values]) for k in range(len(values[0]))]
    if kind == "number":
        return out[0]
    return point(out) if kind == "point" else _computed(_out_of(out, mix) if moves else out)


# -- what an author writes ----------------------------------------------------------------------------------------------
def _places(places) -> tuple[list, list]:
    """The seconds, each a float or a point of the timeline, and the value at each."""
    if not isinstance(places, Mapping):
        raise TypeError(f"stops takes a dict of what the value is at which second, `P.stops({{0: 3, 2: 5}})`, not {_a(places)}")
    if not places:
        raise ValueError("stops({}) has no stop: say what the value is at one second at least, `P.stops({0: 3, 2: 5})`")
    times = [_second(t) for t in places]
    for a, b in zip(times, times[1:]):
        if isinstance(a, float) and isinstance(b, float) and b - a < _LEAST:
            raise ValueError(_disorder(a, b, None, None))
    return times, list(places.values())


def _second(t):
    from .animation import Item, TimePoint, told
    from palladion.narration.narration import NarrationCue

    if isinstance(t, (TimePoint, NarrationCue)):
        told(t)
        return t
    if isinstance(t, Item):
        raise TypeError(f"stops: {_a(t)} is not a point in time; write its `.start` or its `.end`")
    if isinstance(t, Expr):
        t = fold(t)
        if isinstance(t, Expr):
            raise TypeError("stops: a stop's time is fixed, and this one changes. For a later start give the seconds that are read, "
                            "`P.stops({0: 0, 1: 5}, time=X.time() - row.late)`")
    if isinstance(t, (bool, np.bool_)) or not isinstance(t, (*_NUMBERS, Fraction)):
        raise TypeError(f"stops: a stop's time is seconds, or a point of the timeline (`go.start`, `words.end + .5`), not {_a(t)}")
    if not math.isfinite(t):
        raise ValueError(f"stops: a stop's time is a finite number of seconds, not {t}")
    return float(t)


def _said(t, seconds=None) -> str:
    return f"{t:g} s" if isinstance(t, float) else f"{t!r}" + ("" if seconds is None else f" ({seconds:.5g} s)")


def _disorder(a, b, at_a, at_b) -> str:
    same = at_b is not None and abs(at_b - at_a) < _LEAST or at_b is None and abs(b - a) < _LEAST
    if same:
        return (f"stops: two values at one moment, {_said(a, at_a)} and {_said(b, at_b)}. A value goes smoothly from stop to stop; for one that "
                "jumps write `X.where(X.time() < 2, 1, 5)`")
    return f"stops: the times rise from stop to stop, and {_said(b, at_b)} comes after {_said(a, at_a)}"


def _of_one_kind(times: list, given: list, mix) -> tuple[str, list]:
    """What the values are, and each as its numbers: one, two or three, or a colour's red, green and blue."""
    if mix is not None and mix not in MIXES:
        raise ValueError(f"stops: mix is one of {', '.join(map(repr, MIXES))}, not {mix!r}")
    got = [_value(v, t) for t, v in zip(times, given)]
    if any(k == "colour" for k, _ in got) or mix is not None and all(k == "point" for k, _ in got):  # three numbers are a colour among colours
        got = [("colour", tuple(color(v))) if k == "point" and len(v) == 3 else (k, v) for k, v in got]
    kinds = [k for k, _ in got]
    if odd := next((i for i, k in enumerate(kinds) if k != kinds[0]), None):
        raise TypeError(f"stops: the values are of one kind, and there is a {kinds[0]} at {_said(times[0])} and a {kinds[odd]} at {_said(times[odd])}")
    if mix is not None and kinds[0] != "colour":
        raise TypeError(f"stops: mix= says how colours mix, and these are {kinds[0]}s")
    values = [v for _, v in got]
    if kinds[0] == "point" and len({len(v) for v in values}) > 1:  # a place on the plane among those in space
        values = [(*v, 0.0)[:3] for v in values]
    return kinds[0], values


def _value(v, t) -> tuple[str, tuple]:
    where = f"stops: the value at {_said(t)}"
    if isinstance(v, Paint):
        raise TypeError(f"{where} is {v!r}, and a list of stops takes a number, a point or one colour. Give the gradient's colours stops of their own")
    if isinstance(v, (str, Color, LiveColor)):
        c = color(v)
        if getattr(c, "_alpha", 1.0) != 1.0:
            raise ValueError(f"{where} is a colour that lets light through, {v!r}: give the colour alone, and stops for the opacity beside it")
        return "colour", tuple(c)
    if isinstance(v, np.ndarray) and v.ndim == 0:
        v = v.item()
    if _numeric(v):
        return "number", (_finite(v, where),)
    if isinstance(v, (tuple, list, np.ndarray)) and np.ndim(v) == 1 and len(v) in (2, 3) and all(map(_numeric, v)):
        return "point", tuple(_finite(x, where) for x in v)
    how = ": write its `.get_value()`" if hasattr(v, "get_value") else ": for its place write `.get_center()`" if hasattr(v, "get_center") else ""
    raise TypeError(f"{where} is {_a(v)}, not a number, a point of 2 or 3 numbers or a colour{how}")


def _numeric(v) -> bool:
    if isinstance(v, Expr):
        return v.type == X.Type.F64
    return isinstance(v, _NUMBERS) and not isinstance(v, bool)


def _finite(v, where: str):
    v = fold(v)
    if not isinstance(v, Expr) and not math.isfinite(v):
        raise ValueError(f"{where} is {v}, not a finite number")
    return v


def _a(v) -> str:
    if v is None or isinstance(v, (bool, np.bool_)):
        return repr(v)
    if isinstance(v, (tuple, list)):
        return f"a {type(v).__name__} of {len(v)}"
    name = type(v).__name__
    return f"{'an' if name[0] in 'AEIOUaeiou' else 'a'} {name}"


def _by_factors(kind: str, times: list, values: list) -> None:
    if kind != "number":
        raise TypeError(f"stops(ratio=True) goes by equal factors, as a distance or a size does, and these are {kind}s: leave ratio= out")
    for t, (v,) in zip(times, values):
        if isinstance(v, Expr):
            raise TypeError(f"stops(ratio=True) goes by equal factors between numbers, and the value at {_said(t)} follows a value: "
                            "give stops for the factor, and multiply")
        if v == 0:
            raise ValueError(f"stops(ratio=True) goes by equal factors, and no factor leads to the 0 at {_said(t)}: give a small number, or leave ratio= out")
        if (v > 0) != (values[0][0] > 0):
            raise ValueError(f"stops(ratio=True) goes by equal factors, and none leads from {values[0][0]:g} at {_said(times[0])} to {v:g} at {_said(t)}: leave ratio= out")


def _clock(time):
    from .animation import Item, TimePoint
    from palladion.narration.narration import NarrationCue

    if time is None:
        return X.time()
    if isinstance(time, (Item, TimePoint, NarrationCue)):
        raise TypeError("stops: time= is the seconds that are read; from a moment on write `time=X.time(since=go)`")
    if not _numeric(time):
        raise TypeError(f"stops: time= is the seconds that are read, a number or a formula (`X.time() - row.late`), not {_a(time)}"
                        + (": write its `.get_value()`" if hasattr(time, "get_value") else ""))
    time = fold(time)
    if isinstance(time, float) and math.isnan(time):
        raise ValueError("stops: time= is the seconds that are read, not nan")
    return time


# -- colours ------------------------------------------------------------------------------------------------------------
_LMS, _LINEAR = np.linalg.inv(_TO_LAB), np.linalg.inv(_TO_LMS)


def _times(m: np.ndarray, v) -> list:
    return [sum(float(k) * x for k, x in zip(row, v)) for row in m]


def _into(c, mix: str) -> list:
    """A colour's three numbers in the space where it is mixed."""
    if not any(isinstance(x, Expr) for x in c):
        return [float(x) for x in _mixing(c, mix)]
    if mix == "srgb":
        return list(c)
    linear = srgb_to_linear(LiveColor(c))
    return list(linear) if mix == "linear" else _times(_TO_LAB, [X.maximum(x, 0.0) ** (1 / 3) for x in _times(_TO_LMS, linear)])


def _out_of(v, mix: str) -> list:
    """The colour of three numbers of that space, red, green and blue each from 0 to 1: between two colours that a screen
    has, OKLab passes some that it hasn't."""
    if mix != "srgb":
        v = linear_to_srgb(v if mix == "linear" else _times(_LINEAR, [x * x * x for x in _times(_LMS, v)]))
    return [fold(X.clip(x, 0.0, 1.0)) for x in v]


# -- the curve ----------------------------------------------------------------------------------------------------------
class _Part(NamedTuple):
    """From one stop to the next: when it begins, 1 over its seconds, the value there, how far it goes, and the slopes at both
    ends over its whole length. The first two are None where it stands still and nobody asks."""

    begin: object
    rate: object
    value: object
    way: object
    first: object
    last: object


def _same(values: list) -> bool:
    return all(type(v) is float and v == values[0] for v in values)


def _slope(a, b):
    """At a stop, from the rises a second before and after it."""
    if type(a) is float and type(b) is float:
        return 2 * a * (b / (a + b)) if a > 0 and b > 0 or a < 0 and b < 0 else 0.0
    goes_on = a * b > 0
    return X.where(goes_on, 2 * a * b / X.where(goes_on, a + b, 1.0), 0.0)


def _chosen(column: list, begins: list, clock, low: int, high: int):
    """The one of `column[low:high]` whose part `clock` is in."""
    if high - low == 1:
        return column[low]
    middle = (low + high) // 2
    a, b = _chosen(column, begins, clock, low, middle), _chosen(column, begins, clock, middle, high)
    if b is None or a is b or type(a) is float and type(b) is float and a == b:
        return a
    return b if a is None else X.where(clock < begins[middle], a, b)


def _curve(t: list[float], v: list, clock, ratio: bool):
    """The value at `clock` of the curve through `v` at the seconds `t`, which rise; numbers in `v` are floats."""
    if _same(v):
        return v[0]
    steps = [b - a for a, b in zip(t, t[1:])]
    way = [math.log(abs(b)) - math.log(abs(a)) if ratio else b - a for a, b in zip(v, v[1:])]
    rise = [w / d for w, d in zip(way, steps)]
    slope = [0.0, *map(_slope, rise, rise[1:]), 0.0]
    parts = [_Part(None, None, v[i], 0.0, 0.0, 0.0) if type(way[i]) is float and way[i] == 0
             else _Part(t[i], 1 / d, v[i], way[i], slope[i] * d, slope[i + 1] * d) for i, d in enumerate(steps)]
    parts.append(_Part(None, None, v[-1], 0.0, 0.0, 0.0))
    begin, rate, value, way, first, last = (_chosen(list(c), t, clock, 0, len(parts)) for c in zip(*parts))
    u = X.clip((clock - begin) * rate, 0.0, 1.0)
    cube = u * u * u
    out = way * (cube * (10.0 + u * (6.0 * u - 15.0)))
    if type(first) is not float:
        out = out + first * (u - cube * (6.0 + u * (3.0 * u - 8.0)))
    if type(last) is not float:
        out = out - last * (cube * (4.0 + u * (3.0 * u - 7.0)))
    out = value * X.exp(out) if ratio else value + out
    return X.clip(out, min(v), max(v)) if all(type(x) is float for x in v) else out  # rounding ends at the outermost stops


class NotYet(NotImplementedError):
    """What a value is hangs on when something plays, and that isn't known yet."""


class Course:
    """When the stops of one `P.stops` are, and how it goes between them."""

    __slots__ = ("times", "ratio", "site")

    def __init__(self, times: list, ratio: bool, site):
        self.times, self.ratio, self.site = times, ratio, site

    def __repr__(self) -> str:
        return ", ".join(map(_said, self.times))

    def of(self, clock, values: list):
        """The number that is `values` at the stops: a formula, or, while only the build knows when they are, a node that
        stands for it."""
        if all(isinstance(t, float) for t in self.times):
            return fold(_curve(self.times, values, clock, self.ratio))
        if _same(values):
            return values[0]
        X.moments_made = True
        return Expr(X.STOPS, X.Type.F64, (X.lift(clock), *map(X.lift, values)), 0.0, 0, self)

    def written(self, clock, values: list, seconds_of):
        """The formula, once `seconds_of(point)` says when a point of the timeline is."""
        t = [x if isinstance(x, float) else seconds_of(x) for x in self.times]
        for i, (a, b) in enumerate(zip(t, t[1:])):
            if b - a < _LEAST / 2:
                raise DiagnosticError("TIMING_CONFLICT", _disorder(self.times[i], self.times[i + 1], a, b), *self.site,
                                      fix="Give the stops in the order in which they come, each at a moment of its own.")
        return _curve(t, [fold(v) for v in values], clock, self.ratio)

    def before(self, clock: float, first: float) -> float:
        """What it is at `clock` where that is known before the film is built: at its first stop or before that. A moment lies
        at 0 s or later, one with seconds taken from it (`go.start - 1`) maybe earlier."""
        t = self.times[0]
        if clock <= (t if isinstance(t, float) else 0.0 if t.later >= 0 else -math.inf):
            return first
        raise NotYet(f"P.stops({{...}}) at {self.site[0]}:{self.site[1]}: what it is at {clock:g} s is needed before the film is built, and its "
                     f"stops are at {self!r}: only the build knows when those are. Give what it starts as as the first stop, "
                     "`{0: 5, go.end: 9}`")
