"""palladion.rate — Manim's rate functions (C3 AD1, owner V3).

Each takes progress `t` and returns progress. Given a number it returns a number,
computed with Manim's own arithmetic; given an `Expr` (the core traces a clip's rate
function on one) it returns the same arithmetic as an expression, a branch becoming
`where`. Manim's two decorators are kept as there: under `unit_interval` a function
is 0 below 0 and 1 above 1; under `zero` it is 0 outside [0, 1].
`squish_rate_func` and `not_quite_there` take a rate function and return one.

Ported from `manim/utils/rate_functions.py`, with `sigmoid` from
`manim/utils/simple_functions.py`, of Manim CE 0.20.1 (MIT: the licences of 3Blue1Brown
and of the Manim Community developers, MANIM-LICENSE.txt and MANIM-LICENSE.community.txt
beside this file): every rate function's arithmetic, operation for operation. Checked
against `tests/parity/goldens/rate_functions.json`.
"""

from __future__ import annotations

import math
import sys
from functools import wraps
from types import FunctionType
from weakref import WeakSet

import numpy as np

from palladion import expr as X
from palladion.expr import Expr


def _is(t) -> bool:
    return isinstance(t, Expr)


def _if(cond, then, other):
    """`then()` where `cond` holds, else `other()`: a branch on a number, `where` on an expression."""
    if _is(cond):
        return X.where(cond, then(), other())
    return then() if cond else other()


def _eq(a, b):
    return X.eq(a, b) if _is(a) or _is(b) else a == b


def _either(on_number, on_expr):
    return lambda x: on_expr(x) if _is(x) else on_number(x)


_sin = _either(np.sin, X.sin)
_cos = _either(np.cos, X.cos)
_exp = _either(np.exp, X.exp)
_np_sqrt = _either(np.sqrt, X.sqrt)
_sqrt = _either(math.sqrt, X.sqrt)  # Manim's `from math import sqrt`
_pi = np.pi


def sigmoid(x):
    return 1.0 / (1 + _exp(-x))


def _clip(v, lo, hi):
    """Manim's `min(max(v, lo), hi)`."""
    if _is(v):
        return X.minimum(X.maximum(v, lo), hi)
    return min(max(v, lo), hi)


_PURE: WeakSet = WeakSet()  # this module's rate functions, and what they return of one another


def _is_pure(rate) -> bool:
    """Whether `rate(t)` is known to say the same whenever it is asked: the function itself is one of this module's. An
    author's may draw a random number, count its calls or read what a play sets, one made by the decorators here or
    wrapped as one of these included."""
    return type(rate) is FunctionType and rate in _PURE


def _as_pure(result, func, *numbers):
    """`result`, a function of `func` and `numbers` alone, pure where `func` is."""
    if _is_pure(func) and all(type(v) in (int, float, np.float64, Expr) for v in numbers):
        _PURE.add(result)
    return result


def unit_interval(function):
    @wraps(function)
    def wrapper(t, *args, **kwargs):
        if _is(t):
            inside = (t >= 0) & (t <= 1)
            return X.where(inside, function(t, *args, **kwargs), X.where(t < 0, 0.0, 1.0))
        if 0 <= t <= 1:
            return function(t, *args, **kwargs)
        elif t < 0:
            return 0
        else:
            return 1

    return wrapper


def zero(function):
    @wraps(function)
    def wrapper(t, *args, **kwargs):
        if _is(t):
            return X.where((t >= 0) & (t <= 1), function(t, *args, **kwargs), 0.0)
        if 0 <= t <= 1:
            return function(t, *args, **kwargs)
        else:
            return 0

    return wrapper


@unit_interval
def linear(t):
    return t


@unit_interval
def smooth(t, inflection: float = 10.0):
    error = sigmoid(-inflection / 2)
    return _clip((sigmoid(inflection * (t - 0.5)) - error) / (1 - 2 * error), 0, 1)


@unit_interval
def smoothstep(t):
    return 3 * t**2 - 2 * t**3


@unit_interval
def smootherstep(t):
    return 6 * t**5 - 15 * t**4 + 10 * t**3


@unit_interval
def smoothererstep(t):
    return 35 * t**4 - 84 * t**5 + 70 * t**6 - 20 * t**7


@unit_interval
def rush_into(t, inflection: float = 10.0):
    return 2 * smooth(t / 2.0, inflection)


@unit_interval
def rush_from(t, inflection: float = 10.0):
    return 2 * smooth(t / 2.0 + 0.5, inflection) - 1


@unit_interval
def slow_into(t):
    return _np_sqrt(1 - (1 - t) * (1 - t))


@unit_interval
def double_smooth(t):
    return _if(t < 0.5, lambda: 0.5 * smooth(2 * t), lambda: 0.5 * (1 + smooth(2 * t - 1)))


@zero
def there_and_back(t, inflection: float = 10.0):
    new_t = _if(t < 0.5, lambda: 2 * t, lambda: 2 * (1 - t))
    return smooth(new_t, inflection)


@zero
def there_and_back_with_pause(t, pause_ratio: float = 1.0 / 3):
    a = 2.0 / (1.0 - pause_ratio)
    return _if(t < 0.5 - pause_ratio / 2, lambda: smooth(a * t),
               lambda: _if(t < 0.5 + pause_ratio / 2, lambda: 1, lambda: smooth(a - a * t)))


@unit_interval
def running_start(t, pull_factor: float = -0.5):
    t2 = t * t
    t3 = t2 * t
    t4 = t3 * t
    t5 = t4 * t
    t6 = t5 * t
    mt = 1 - t
    mt2 = mt * mt
    mt3 = mt2 * mt
    mt4 = mt3 * mt
    return 15 * t2 * mt4 * pull_factor + 20 * t3 * mt3 * pull_factor + 15 * t4 * mt2 + 6 * t5 * mt + t6


def not_quite_there(func=smooth, proportion: float = 0.7):
    def result(t, *args, **kwargs):
        return proportion * func(t, *args, **kwargs)

    return _as_pure(result, func, proportion)


@zero
def wiggle(t, wiggles: float = 2):
    return there_and_back(t) * _sin(wiggles * _pi * t)


def _varies(v) -> bool:
    return _is(v) and (v.has_time or v.has_param or v.has_loop)


def squish_rate_func(func, a: float = 0.4, b: float = 0.6):
    def result(t, *args, **kwargs):
        if a is b or not (_varies(a) or _varies(b)):  # bounds known now: Manim's branch, as a number
            if a is b or a == b:
                return a
            new_t = _if(t < a, lambda: 0.0, lambda: _if(t > b, lambda: 1.0, lambda: (t - a) / (b - a)))
            return func(new_t, *args, **kwargs)
        # bounds that vary can coincide on a frame: there Manim's value is `a`, and the
        # normalisation's divisor is kept off 0 so no NaN is computed beside it
        same = X.eq(a, b)
        new_t = _if(t < a, lambda: 0.0, lambda: _if(t > b, lambda: 1.0,
                                                     lambda: (t - a) / X.where(same, 1.0, b - a)))
        return X.where(same, a, func(new_t, *args, **kwargs))

    return _as_pure(result, func, a, b)


@unit_interval
def lingering(t):
    def identity(t):
        return t

    return squish_rate_func(identity, 0, 0.8)(t)


@unit_interval
def exponential_decay(t, half_life: float = 0.1):
    return 1 - _exp(-t / half_life)


@unit_interval
def ease_in_sine(t):
    return 1 - _cos((t * _pi) / 2)


@unit_interval
def ease_out_sine(t):
    return _sin((t * _pi) / 2)


@unit_interval
def ease_in_out_sine(t):
    return -(_cos(_pi * t) - 1) / 2


@unit_interval
def ease_in_quad(t):
    return t * t


@unit_interval
def ease_out_quad(t):
    return 1 - (1 - t) * (1 - t)


@unit_interval
def ease_in_out_quad(t):
    return _if(t < 0.5, lambda: 2 * t * t, lambda: 1 - pow(-2 * t + 2, 2) / 2)


@unit_interval
def ease_in_cubic(t):
    return t * t * t


@unit_interval
def ease_out_cubic(t):
    return 1 - pow(1 - t, 3)


@unit_interval
def ease_in_out_cubic(t):
    return _if(t < 0.5, lambda: 4 * t * t * t, lambda: 1 - pow(-2 * t + 2, 3) / 2)


@unit_interval
def ease_in_quart(t):
    return t * t * t * t


@unit_interval
def ease_out_quart(t):
    return 1 - pow(1 - t, 4)


@unit_interval
def ease_in_out_quart(t):
    return _if(t < 0.5, lambda: 8 * t * t * t * t, lambda: 1 - pow(-2 * t + 2, 4) / 2)


@unit_interval
def ease_in_quint(t):
    return t * t * t * t * t


@unit_interval
def ease_out_quint(t):
    return 1 - pow(1 - t, 5)


@unit_interval
def ease_in_out_quint(t):
    return _if(t < 0.5, lambda: 16 * t * t * t * t * t, lambda: 1 - pow(-2 * t + 2, 5) / 2)


@unit_interval
def ease_in_expo(t):
    return _if(_eq(t, 0), lambda: 0, lambda: pow(2, 10 * t - 10))


@unit_interval
def ease_out_expo(t):
    return _if(_eq(t, 1), lambda: 1, lambda: 1 - pow(2, -10 * t))


@unit_interval
def ease_in_out_expo(t):
    return _if(_eq(t, 0), lambda: 0,
               lambda: _if(_eq(t, 1), lambda: 1,
                           lambda: _if(t < 0.5, lambda: pow(2, 20 * t - 10) / 2,
                                       lambda: (2 - pow(2, -20 * t + 10)) / 2)))


@unit_interval
def ease_in_circ(t):
    return 1 - _sqrt(1 - pow(t, 2))


@unit_interval
def ease_out_circ(t):
    return _sqrt(1 - pow(t - 1, 2))


@unit_interval
def ease_in_out_circ(t):
    return _if(t < 0.5, lambda: (1 - _sqrt(1 - pow(2 * t, 2))) / 2,
               lambda: (_sqrt(1 - pow(-2 * t + 2, 2)) + 1) / 2)


@unit_interval
def ease_in_back(t):
    c1 = 1.70158
    c3 = c1 + 1
    return c3 * t * t * t - c1 * t * t


@unit_interval
def ease_out_back(t):
    c1 = 1.70158
    c3 = c1 + 1
    return 1 + c3 * pow(t - 1, 3) + c1 * pow(t - 1, 2)


@unit_interval
def ease_in_out_back(t):
    c1 = 1.70158
    c2 = c1 * 1.525
    return _if(t < 0.5, lambda: (pow(2 * t, 2) * ((c2 + 1) * 2 * t - c2)) / 2,
               lambda: (pow(2 * t - 2, 2) * ((c2 + 1) * (t * 2 - 2) + c2) + 2) / 2)


@unit_interval
def ease_in_elastic(t):
    c4 = (2 * _pi) / 3
    return _if(_eq(t, 0), lambda: 0,
               lambda: _if(_eq(t, 1), lambda: 1,
                           lambda: -pow(2, 10 * t - 10) * _sin((t * 10 - 10.75) * c4)))


@unit_interval
def ease_out_elastic(t):
    c4 = (2 * _pi) / 3
    return _if(_eq(t, 0), lambda: 0,
               lambda: _if(_eq(t, 1), lambda: 1,
                           lambda: pow(2, -10 * t) * _sin((t * 10 - 0.75) * c4) + 1))


@unit_interval
def ease_in_out_elastic(t):
    c5 = (2 * _pi) / 4.5
    return _if(_eq(t, 0), lambda: 0,
               lambda: _if(_eq(t, 1), lambda: 1,
                           lambda: _if(t < 0.5,
                                       lambda: -(pow(2, 20 * t - 10) * _sin((20 * t - 11.125) * c5)) / 2,
                                       lambda: (pow(2, -20 * t + 10) * _sin((20 * t - 11.125) * c5)) / 2 + 1)))


@unit_interval
def ease_in_bounce(t):
    return 1 - ease_out_bounce(1 - t)


@unit_interval
def ease_out_bounce(t):
    n1 = 7.5625
    d1 = 2.75
    return _if(t < 1 / d1, lambda: n1 * t * t,
               lambda: _if(t < 2 / d1, lambda: n1 * (t - 1.5 / d1) * (t - 1.5 / d1) + 0.75,
                           lambda: _if(t < 2.5 / d1, lambda: n1 * (t - 2.25 / d1) * (t - 2.25 / d1) + 0.9375,
                                       lambda: n1 * (t - 2.625 / d1) * (t - 2.625 / d1) + 0.984375)))


@unit_interval
def ease_in_out_bounce(t):
    return _if(t < 0.5, lambda: (1 - ease_out_bounce(1 - 2 * t)) / 2,
               lambda: (1 + ease_out_bounce(2 * t - 1)) / 2)


RATE_FUNCTIONS = (
    "linear", "smooth", "smoothstep", "smootherstep", "smoothererstep", "rush_into", "rush_from", "slow_into",
    "double_smooth", "there_and_back", "there_and_back_with_pause", "running_start", "not_quite_there", "wiggle",
    "squish_rate_func", "lingering", "exponential_decay", "ease_in_sine", "ease_out_sine", "ease_in_out_sine",
    "ease_in_quad", "ease_out_quad", "ease_in_out_quad", "ease_in_cubic", "ease_out_cubic", "ease_in_out_cubic",
    "ease_in_quart", "ease_out_quart", "ease_in_out_quart", "ease_in_quint", "ease_out_quint", "ease_in_out_quint",
    "ease_in_expo", "ease_out_expo", "ease_in_out_expo", "ease_in_circ", "ease_out_circ", "ease_in_out_circ",
    "ease_in_back", "ease_out_back", "ease_in_out_back", "ease_in_elastic", "ease_out_elastic",
    "ease_in_out_elastic", "ease_in_bounce", "ease_out_bounce", "ease_in_out_bounce",
)

_PURE.update(f for name, f in list(globals().items()) if name in RATE_FUNCTIONS and hasattr(f, "__wrapped__"))

# Manim's module name for these, as authors write it (`rate_functions.smooth`): this module.
rate_functions = sys.modules[__name__]

__all__ = [*RATE_FUNCTIONS, "sigmoid", "rate_functions"]
