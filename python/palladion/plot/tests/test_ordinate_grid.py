"""A grid of trapezoid inputs must read the scalar evaluator's numbers."""

import numpy as np
import pytest

from palladion import expr as X
from palladion.plot import graphing as G


@pytest.mark.parametrize("fn", [
    lambda x: X.sin(x) * X.exp(-x*x) + x**3,
    lambda x: X.cos(X.tan(x)) + X.log(abs(x)),
    lambda x: X.arctan2(X.sinh(x), X.cosh(x)),
    lambda x: x**.5,
])
def test_batched_values_keep_scalar_libm_bits(fn):
    formula = fn(X.param())
    # Exercise signed zero, poles and negative values as well as ordinary rows.
    xs = np.linspace(-2., 2., 1001).reshape(7, -1)
    xs[0, :3] = [-np.inf, -0., np.inf]
    expected = np.array([float(X.substitute((formula,), {0: x})[0]) for x in xs.flat]).reshape(xs.shape)
    with np.errstate(all="ignore"):
        actual = G._AtNumber(xs).value(formula, None)
    np.testing.assert_array_equal(actual.view('u8'), expected.view('u8'))
