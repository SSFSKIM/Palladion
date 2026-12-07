"""Expr tracing, numpy dispatch and the float/bool escape rule (root I1)."""

from __future__ import annotations

import math
import struct

import numpy as np
import pytest

from palladion import expr as E
from palladion.expr import Op
from palladion.ir.diagnostics import DiagnosticError


def test_operators_build_typed_nodes() -> None:
    t, x = E.time(), E.param(0)
    y = 2 * x + t / 3 - x ** 2
    assert y.op == Op.Sub and y.type == E.Type.F64
    assert (x < 1).type == E.Type.Bool and (x >= 1).op == Op.Le
    assert (-x).op == Op.Neg and abs(x).op == Op.Abs and math.floor(x).op == Op.Floor
    with pytest.raises(TypeError):
        (x < 1) + 1  # a boolean is not a number
    with pytest.raises(TypeError):
        E.where(x, 1, 2)  # a number is not a condition


def test_hash_consing_shares_equal_nodes_and_keeps_exact_bits() -> None:
    x = E.param(0)
    assert np.sin(x) * 2 is E.sin(x) * 2.0
    neg_zero, nan = E.const(-0.0), E.const(struct.unpack("<d", struct.pack("<Q", 0x7FF8000000000123))[0])
    assert neg_zero is not E.const(0.0)
    assert nan is not E.const(math.nan)
    assert struct.pack("<d", nan.value) == struct.pack("<Q", 0x7FF8000000000123)


def test_numpy_ufuncs_and_allowlisted_functions_trace() -> None:
    x = E.param(0)
    assert np.sin(x).op == Op.Sin and np.arctan2(x, 1).op == Op.Atan2 and np.maximum(x, 0).op == Op.Max
    assert np.greater(x, 1).op == Op.Lt  # swapped operands
    assert np.where(x > 0, x, -x).op == Op.Select
    assert np.clip(x, 0, 1).op == Op.Min
    arr = np.sin(np.array([x, E.time()], dtype=object))
    assert [e.op for e in arr] == [Op.Sin, Op.Sin]
    with pytest.raises(TypeError, match="no ExprIR form"):
        np.cumsum(x)


@pytest.mark.parametrize("call", [
    lambda x: np.select([x < 0, x < 1], [0.0, x], 1.0),
    lambda x: np.hypot(x, 1.0),
    lambda x: np.fmin(x, 1.0),
    lambda x: np.fmax(x, 1.0),
])
def test_functions_not_traced_faithfully_are_refused(call) -> None:
    with pytest.raises(TypeError, match="no ExprIR form"):
        call(E.param(0))


def test_runtime_inputs_of_different_owners_differ() -> None:
    a, b = object(), object()
    assert E.runtime_input(0, a) is not E.runtime_input(0, b)
    assert E.runtime_input(0, a) is E.runtime_input(0, a)


def test_float_and_bool_of_constants_succeed() -> None:
    c = E.const(2.0) * 3 + E.sin(E.const(0.0))
    assert float(c) == 6.0 and int(c) == 6
    assert bool(E.const(1.0) < 2) is True
    assert range(5)[E.const(2.0)] == 2


@pytest.mark.parametrize("make, code", [
    (lambda: E.time() * 2, "TIME_VARYING_READ"),
    (lambda: E.runtime_input(0) + 1, "RUNTIME_INPUT_READ"),
    (lambda: E.time() > 1, "TIME_VARYING_READ"),
])
def test_float_and_bool_of_varying_values_raise_with_the_call_site(make, code) -> None:
    v = make()
    for read in (float, bool, int):
        with pytest.raises(DiagnosticError) as info:
            read(v)
        assert info.value.code == code
        assert info.value.file == __file__
        assert "Fix:" in str(info.value)
    with pytest.raises(DiagnosticError):
        if make():  # the escape rule stops a branch on a varying value
            pass


def test_a_domain_parameter_has_no_value() -> None:
    with pytest.raises(TypeError, match="domain parameter"):
        float(E.param(0) + 1)


def test_trace_calls_a_function_with_parameters() -> None:
    xs = E.trace(lambda u, v: (u * v, np.sin(u), 1.0), 2)
    assert [e.op for e in xs] == [Op.Mul, Op.Sin, Op.Const]
    with pytest.raises(TypeError):
        E.trace(lambda t: "not a number")


def test_graph_orders_operands_first_and_shares() -> None:
    x = E.param(0)
    a = np.sin(x) + np.sin(x) * E.time()
    g = E.Graph()
    i = g.index(a)
    assert i == len(g.nodes) - 1
    pos = {id(e): k for k, e in enumerate(g.nodes)}
    for e in g.nodes:
        assert all(pos[id(arg)] < pos[id(e)] for arg in e.args)
    assert sum(1 for e in g.nodes if e.op == Op.Sin) == 1
    assert g.index(np.sin(x)) == pos[id(np.sin(x))]
