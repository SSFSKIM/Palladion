"""`np.degrees` / `np.radians` and `np.linspace` of expressions (C3 V11): numpy's own arithmetic,
traced, so a constant one evaluates to numpy's bits and one that varies stays an expression."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import expr as E
from palladion.ir.diagnostics import DiagnosticError


def _bits(v: float) -> int:
    return np.float64(v).view(np.int64).item()


@pytest.mark.parametrize("x", [0.0, -0.0, 0.7, -3.25, 1e-300, 123456.789, math.pi])
def test_degrees_and_radians_are_numpys_bits(x) -> None:
    for f in (np.degrees, np.rad2deg, np.radians, np.deg2rad):
        e = f(E.const(x))
        assert isinstance(e, E.Expr)
        assert _bits(float(e)) == _bits(f(x)), (f, x)


def test_degrees_of_a_value_that_varies_is_an_expression() -> None:
    d = np.degrees(E.time())
    assert isinstance(d, E.Expr) and d.has_time
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        float(d)
    for f in (np.degrees, np.rad2deg, np.radians, np.deg2rad):  # an object array of them: each, by its method
        v = f(np.array([E.time(), E.const(1.0)], dtype=object))
        assert isinstance(v[0], E.Expr) and v[0].has_time and _bits(float(v[1])) == _bits(f(1.0))


@pytest.mark.parametrize("start, stop, num, endpoint", [
    (0.0, 1.0, 5, True), (0.0, 3.3, 7, True), (-2.5, 1.25, 11, False), (0.0, 5e-324, 3, True),
    (1.0, 1.0, 4, True), (0.0, 2.0, 1, True), (0.0, 2.0, 1, False), (0.0, 2.0, 0, True), (2.0, -7.1, 9, True),
])
def test_linspace_of_constant_expressions_is_numpys_bits(start, stop, num, endpoint) -> None:
    want = np.linspace(start, stop, num, endpoint=endpoint)
    for a, b in ((E.const(start), stop), (start, E.const(stop)), (E.const(start), E.const(stop))):
        got = np.linspace(a, b, num, endpoint=endpoint)
        assert got.dtype == object and len(got) == len(want)
        assert [_bits(float(g)) for g in got] == [_bits(w) for w in want], (a, b)
    got, step = np.linspace(E.const(start), E.const(stop), num, endpoint=endpoint, retstep=True)
    _, want_step = np.linspace(start, stop, num, endpoint=endpoint, retstep=True)
    assert (math.isnan(step) and math.isnan(want_step)) or _bits(float(step)) == _bits(want_step)


def test_linspace_to_a_value_that_varies_is_expressions_and_its_count_a_number() -> None:
    th = E.time()
    xs = np.linspace(0, th, 5)
    assert all(isinstance(x, E.Expr) and x.has_time for x in xs)
    assert xs[-1] is th
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        np.linspace(0, 1, E.floor(th) + 2)  # a count that varies has no number
    with pytest.raises(TypeError, match="not an array"):
        np.linspace(np.array([0.0, 1.0]), th, 3)
