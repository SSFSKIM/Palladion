"""`%`, `//` and `divmod` on traced values (ExprIR's Mod): what they trace to, and the
constant evaluator behind `float()` giving Python's answer bit for bit."""

from __future__ import annotations

import itertools
import math
import struct

import numpy as np
import pytest

from palladion import expr as E
from palladion.expr import Op

INF, NAN = math.inf, math.nan
# Negative operands and divisors, tiny and huge quotients, operands at and next to
# exact multiples (6 of 3, 2.1 of 0.7), integers near 2^53, signed zeros, infinities.
DIVIDENDS = [0.0, -0.0, 1.0, -1.0, 0.1, -0.1, 0.5, 2.5, -2.5, 7.0, -7.0, 6.0, -6.0, math.nextafter(6.0, 7),
             math.nextafter(-6.0, -7), 2.1, math.nextafter(2.1, 3), math.nextafter(2.1, 2), 0.3, 1e-300, 5e-324,
             -5e-324, 1e300, -1e300, 1e22, -1e22, 2.0 ** 52, 2.0 ** 53 - 1, -(2.0 ** 53 - 1), 2.0 ** 53 + 2,
             123456789.123, INF, -INF, NAN]
DIVISORS = [1.0, -1.0, 0.1, -0.1, 0.7, 3.0, -3.0, 2.0, 0.5, 7.0, -7.0, 1e-300, 1e300, 5e-324, 1e-20, -1e-20,
            2.0 ** -30, 3.0 * 2 ** 40, INF, -INF, 0.0, -0.0, NAN]


def bits(v: float) -> bytes:
    return struct.pack("<d", v)


def same(a: float, b: float) -> bool:
    return (math.isnan(a) and math.isnan(b)) or bits(a) == bits(b)


def python(op, a: float, b: float) -> float:
    """Python's float answer; NumPy's where Python raises (a zero divisor)."""
    try:
        return op(a, b)
    except ZeroDivisionError:
        with np.errstate(all="ignore"):
            return float({"mod": np.mod, "floordiv": np.floor_divide}[op.__name__](np.float64(a), np.float64(b)))


def mod(a, b): return a % b
def floordiv(a, b): return a // b


@pytest.mark.parametrize("op", [mod, floordiv])
def test_constants_give_pythons_answer_bit_for_bit(op) -> None:
    bad = []
    for a, b in itertools.product(DIVIDENDS, DIVISORS):
        want = python(op, a, b)
        for got in (float(op(E.const(a), b)), float(op(a, E.const(b)))):
            if not same(got, want):
                bad.append((a, b, got, want))
    assert not bad, bad[:8]


def test_divmod_and_numpy_agree_with_the_operators() -> None:
    for a, b in itertools.product(DIVIDENDS[:20], DIVISORS[:12]):
        q, r = divmod(E.const(a), b)
        q2, r2 = divmod(a, E.const(b))
        wq, wr = divmod(a, b)
        assert all(same(float(v), w) for v, w in [(q, wq), (r, wr), (q2, wq), (r2, wr)]), (a, b)
        assert same(float(np.mod(E.const(a), b)), wr) and same(float(np.remainder(a, E.const(b))), wr)
        assert same(float(np.floor_divide(E.const(a), b)), wq)


def test_floor_division_is_not_the_floor_of_the_quotient() -> None:
    assert float(E.const(1.0) // 0.1) == 9.0
    assert float(E.floor(E.const(1.0) / 0.1)) == 10.0
    assert float(E.const(1.0) % 0.1) == 1.0 % 0.1 == 0.09999999999999995


def test_operators_trace_to_mod() -> None:
    x, y = E.param(0), E.time()
    for e in (x % 2, 2 % x, x % y, np.mod(x, 2), np.remainder(3, x)):
        assert e.op == Op.Mod and e.type == E.Type.F64
    assert (x % 2).args == (x, E.const(2.0)) and (2 % x).args == (E.const(2.0), x)
    q, r = divmod(x, 3)
    assert r is x % 3 and q is x // 3 and q is np.floor_divide(x, 3)
    assert divmod(3, x)[1] is 3 % x
    # A NumPy scalar on the left dispatches through np.divmod, np.remainder, np.floor_divide.
    for left in (np.float64(5), np.int64(5)):
        assert divmod(left, x) == (5 // x, 5 % x)
        assert left % x is 5 % x and left // x is 5 // x
    # Reactive: a time-varying value stays a value, never a Python number.
    with pytest.raises(Exception, match="TIME_VARYING_READ|varies with time"):
        float((y * 7) % 3)


def test_fmod_keeps_its_c_sign_convention_untraced() -> None:
    with pytest.raises(TypeError, match="no ExprIR form"):
        np.fmod(E.param(0), 2.0)
