"""palladion.rate — Manim's rate functions (C3 AD1, owner V3).

Each is a function of progress `t` that returns progress. Given a number it returns a
number, as Manim's do; given an `Expr` (the core traces a clip's rate function with
one) it returns the same arithmetic as an expression. Manim's `unit_interval`
decorator is kept: outside [0, 1] a function returns its value at the nearer end.

Ported from `manim/utils/rate_functions.py` and `manim/utils/simple_functions.py`
(`sigmoid`) of Manim CE 0.20.1 (MIT, licence in MANIM-LICENSE.txt beside this file):
the arithmetic of `linear` and `smooth`. V3's M2 ports the other 45.
"""

from __future__ import annotations

import math

from palladion import expr as X
from palladion.expr import Expr


def _clip01(t):
    if isinstance(t, Expr):
        return X.minimum(X.maximum(t, 0.0), 1.0)
    return min(max(t, 0.0), 1.0)


def _sigmoid(x):
    return 1.0 / (1.0 + (X.exp(-x) if isinstance(x, Expr) else math.exp(-x)))


def linear(t):
    return _clip01(t)


def smooth(t, inflection: float = 10.0):
    t = _clip01(t)
    error = _sigmoid(-inflection / 2)
    v = (_sigmoid(inflection * (t - 0.5)) - error) / (1 - 2 * error)
    return _clip01(v)


__all__ = ["linear", "smooth"]
