"""An array operand of dimension above 0 is numpy's (C1's rule): an Expr's binary
operator leaves it to the array's own operator, which broadcasts through
`Expr.__array_ufunc__`, so `x * RIGHT` is the object array `RIGHT * x` is."""

from __future__ import annotations

import operator

import numpy as np
import pytest

from palladion import expr as E

x = E.param(0)
VECTOR = np.array([1.0, -2.0, 0.5])
OPERATORS = [operator.add, operator.sub, operator.mul, operator.truediv, operator.pow, operator.mod,
             operator.floordiv, operator.lt, operator.le, operator.gt, operator.ge]


def elementwise(got, want_at, shape) -> None:
    assert isinstance(got, np.ndarray) and got.dtype == object and got.shape == shape
    for i in np.ndindex(shape):
        assert got[i] is want_at(i), i


@pytest.mark.parametrize("op", OPERATORS, ids=lambda op: op.__name__)
def test_an_array_on_either_side_is_broadcast(op) -> None:
    elementwise(op(x, VECTOR), lambda i: op(x, VECTOR[i]), VECTOR.shape)
    elementwise(op(VECTOR, x), lambda i: op(VECTOR[i], x), VECTOR.shape)


def test_divmod_with_an_array_on_either_side() -> None:
    for got, want in ((divmod(x, VECTOR), lambda i: divmod(x, VECTOR[i])),
                      (divmod(VECTOR, x), lambda i: divmod(VECTOR[i], x))):
        assert isinstance(got, tuple) and len(got) == 2
        for j in range(2):
            elementwise(got[j], lambda i, j=j: want(i)[j], VECTOR.shape)


def test_a_2d_array_broadcasts() -> None:
    m = np.array([[1.0, 2.0, 3.0], [4.0, 5.0, 6.0]])
    elementwise(x * m, lambda i: x * m[i], m.shape)
    elementwise(m - x, lambda i: m[i] - x, m.shape)
    points = np.array([[x, 1.0], [E.time(), 2.0]], dtype=object)  # an array of expressions
    elementwise(x * points, lambda i: x * points[i], points.shape)


@pytest.mark.parametrize("op, ufunc", [(operator.and_, "bitwise_and"), (operator.or_, "bitwise_or")])
def test_a_logical_operator_with_an_array_meets_numpys_refusal(op, ufunc) -> None:
    flags = np.array([True, False])
    for args in ((x < 1.0, flags), (flags, x < 1.0)):
        with pytest.raises(TypeError, match=f"numpy.{ufunc} .* has no ExprIR form"):
            op(*args)


def test_a_list_or_tuple_stays_refused() -> None:
    for seq in ([1.0, 2.0], (1.0, 2.0)):
        with pytest.raises(TypeError, match=f"{type(seq).__name__} is not a number or an Expr"):
            x * seq


def test_a_0d_array_and_a_numpy_scalar_are_numbers() -> None:
    for number in (np.array(2.0), np.float64(2.0), np.int64(2)):
        assert x * number is x * 2.0
        assert number * x is 2.0 * x
        assert (x < number) is (x < 2.0)


@pytest.mark.parametrize("value", [2.0, 2, True, -0.0], ids=repr)
def test_a_0d_array_is_lifted_as_its_item(value) -> None:
    assert E.lift(np.array(value)) is E.lift(value)


def held(e):
    a = np.empty((), dtype=object)
    a[()] = e
    return a


def test_a_0d_object_array_holding_an_expr_is_that_expr() -> None:
    assert E.lift(held(x)) is x
    assert E.lift(np.squeeze(np.array([x], dtype=object))) is x
    y = E.param(1)
    assert held(x) * y is x * y
    assert y * held(x) is y * x


@pytest.mark.parametrize("array, dtype, kind", [
    (np.array(1 + 2j), "complex128", "complex"),
    (np.array("a"), "<U1", "str"),
    (held(None), "object", "NoneType"),
    (held([1.0]), "object", "list"),
], ids=["complex", "str", "None", "list"])
def test_a_0d_array_lift_refuses_names_its_dtype(array, dtype, kind) -> None:
    with pytest.raises(TypeError, match=f"a 0-d {dtype} array holding {kind} is not a number or an Expr"):
        E.lift(array)


def test_a_0d_array_on_either_side_of_an_operator_is_lifted_alike() -> None:
    a = np.array(2, dtype="datetime64[ns]")  # its .item() is the int 2
    assert a * x is 2 * x and x * a is x * 2
    with pytest.raises(TypeError, match="a 0-d <U1 array holding str"):
        np.array("a") * x


def test_a_0d_object_array_holding_itself_is_refused() -> None:
    a = np.empty((), dtype=object)
    a[()] = a
    with pytest.raises(TypeError, match="a 0-d object array holding ndarray"):
        E.lift(a)
    assert E.lift(held(held(2.0))) is E.lift(2.0)


def test_a_0d_array_too_large_for_a_float_names_its_dtype() -> None:
    with pytest.raises(OverflowError, match="a 0-d object array holding int"):
        E.lift(held(10**400))
