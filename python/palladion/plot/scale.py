"""Scalings of an axis: `LinearBase` and `LogBase` (C3 V7; the `scales` family).

Ported from `manim/mobject/graphing/scale.py` of Manim CE 0.20.1 (MIT: the licences of
3Blue1Brown and of the Manim Community developers, MANIM-LICENSE.txt and
MANIM-LICENSE.community.txt beside this file; NOTICE.md). A scaling maps an axis's own
values (what its line is drawn over) to the numbers it shows: `function` there, and
`inverse_function` back. Both take a number, an array or an expression (C3 AD3), so a
coordinate given as an expression stays one: the log of an expression is an expression,
and Manim's refusal of a value at or below zero is made for numbers only, since an
expression's value is the engine's to know."""

from __future__ import annotations

import math

import numpy as np

from palladion import expr as X
from palladion.expr import Expr


class _ScaleBase:
    """The base of scalings; `custom_labels` says whether an axis labels its ticks with
    the scaling's own labels (`get_custom_labels`) rather than its numbers."""

    def __init__(self, custom_labels: bool = False):
        self.custom_labels = custom_labels

    def function(self, value):
        raise NotImplementedError

    def inverse_function(self, value):
        raise NotImplementedError

    def get_custom_labels(self, val_range, **kw_args):
        raise NotImplementedError


class LinearBase(_ScaleBase):
    def __init__(self, scale_factor: float = 1.0):
        super().__init__()
        self.scale_factor = scale_factor

    def function(self, value):
        return self.scale_factor * value

    def inverse_function(self, value):
        return value / self.scale_factor


class LogBase(_ScaleBase):
    """A logarithmic axis: its line is drawn over exponents, and shows `base ** x`."""

    def __init__(self, base: float = 10, custom_labels: bool = True):
        super().__init__()
        self.base = base
        self.custom_labels = custom_labels

    def function(self, value):
        return self.base**value

    def inverse_function(self, value):
        if isinstance(value, Expr):
            return X.log(value) / math.log(self.base)
        if isinstance(value, np.ndarray):
            condition = value.any() <= 0  # Manim's test, as it stands

            def func(value, base):
                return np.log(value) / np.log(base)
        else:
            condition = value <= 0
            func = math.log
        if condition:
            raise ValueError("log(0) is undefined. Make sure the value is in the domain of the function")
        return func(value, self.base)

    def get_custom_labels(self, val_range, unit_decimal_places: int = 0, **base_config) -> list:
        """A label `base^{x}` for each value of `val_range`, as Manim's `Integer` with a unit."""
        from .numbers import integer

        return [integer(self.base, unit="^{%s}" % (f"{self.inverse_function(i):.{unit_decimal_places}f}"),  # noqa: UP031
                        **base_config) for i in val_range]


__all__ = ["LinearBase", "LogBase"]
