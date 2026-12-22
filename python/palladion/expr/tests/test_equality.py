"""`==` and `!=` on an expression are conditions, as `<` is (root I1): a Python branch
on a varying one raises, a constant one reads as its value, and identity is `is`."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion import expr as E
from palladion.expr import Op
from palladion.ir.diagnostics import DiagnosticError


def test_equality_builds_a_condition_by_the_rule_of_less_than() -> None:
    t, x = E.time(), E.param(0)
    assert (t == 0).op == Op.Eq and (t == 0).type == E.Type.Bool
    assert (t == 0) is E.eq(t, 0) and (t == x) is E.eq(t, x)
    assert (t != 0) is E.logical_not(E.eq(t, 0))
    with pytest.raises(TypeError):
        (t < 1) == 1  # a condition is not a number, for == as for <
    with pytest.raises(TypeError):
        (t < 1) < 1


@pytest.mark.parametrize("make, code", [
    (lambda: E.time() == 0, "TIME_VARYING_READ"),
    (lambda: E.time() != 0, "TIME_VARYING_READ"),
    (lambda: E.read(object()) == 1.5, "TIME_VARYING_READ"),
    (lambda: E.time() == E.time(), "TIME_VARYING_READ"),  # the same node: still a condition
])
def test_a_branch_on_a_varying_equality_raises_naming_where(make, code) -> None:
    with pytest.raises(DiagnosticError) as info:
        if make():  # the old identity answer took the else branch here, silently, at every frame
            pass
    assert info.value.code == code and info.value.file == __file__
    assert "where(" in str(info.value)
    with pytest.raises(TypeError, match="domain parameter"):
        bool(E.param(0) == 1)


def test_a_constant_equality_reads_as_its_value() -> None:
    two = E.const(2.0)
    assert bool(two == 2) and not bool(two != 2)
    assert bool(two != 3) and not bool(two == 3)
    assert bool(E.const(1.0) + 1 == two)  # distinct nodes, equal values
    zero, neg_zero = E.const(0.0), E.const(-0.0)
    assert zero is not neg_zero and bool(zero == neg_zero)  # IEEE: -0 == +0
    assert (two == 2) is not True  # an expression, read through bool()


def test_nan_is_unequal_to_everything_itself_included() -> None:
    nan = E.const(math.nan)
    assert not bool(nan == nan) and bool(nan != nan)  # x == x is false for NaN
    assert not bool(nan == math.nan) and bool(math.nan != nan)
    assert not bool(nan == 0) and bool(nan != 0)
    assert not bool(E.const(math.inf) - math.inf == E.const(math.inf) - math.inf)


def test_numbers_compare_on_either_side() -> None:
    t = E.time()
    for n in (0, 0.5, np.float64(0.5), np.float32(0.5), np.int64(3), np.int32(3)):
        for cond, negated in ((t == n, t != n), (n == t, n != t)):
            assert isinstance(cond, E.Expr) and cond.op == Op.Eq, type(n)
            assert isinstance(negated, E.Expr) and negated.op == Op.Not and negated.args[0].op == Op.Eq, type(n)
    assert bool(3 == E.const(3.0)) and bool(np.int64(3) != E.const(4.0))
    assert (np.float64(0.5) < t).op == Op.Lt and (np.int64(1) >= t).op == Op.Le  # a numpy scalar's 0-d array


def test_anything_else_is_pythons_fallback() -> None:
    t = E.time()
    assert (t == None) is False and (t != None) is True  # noqa: E711 - the comparison under test
    assert (t == "t") is False and ("t" != t) is True
    assert (t == (0,)) is False and (t == [t]) is False and (t != object()) is True


def test_identity_is_is_and_hashing_stays_identity() -> None:
    t, x = E.time(), E.param(0)
    assert hash(t) == object.__hash__(t)
    d = {t: "time", x: "param"}
    assert d[t] == "time" and t in d and x in {t, x} and (t + 1) in {E.time() + 1}  # hash-consed: the same node
    assert t in [t, x]  # the identical entry comes first: no comparison is made
    with pytest.raises(DiagnosticError) as info:
        x in [t, x]  # noqa: B015 - `in` compares x == t past a non-identical entry, which branches
    assert info.value.code == "TIME_VARYING_READ"
    with pytest.raises(DiagnosticError):
        [t, x].index(x)
    with pytest.raises(TypeError, match="domain parameter"):
        x in [E.param(1), x]  # noqa: B015
    # The cure, wherever an expression is looked for among others: ask about identity.
    xs = [t, x]
    assert any(e is x for e in xs) and next(i for i, e in enumerate(xs) if e is x) == 1


def test_hash_consing_and_loops_do_not_compare_operands() -> None:
    # The intern table and loop substitution key operands by identity: building over
    # varying operands never evaluates an equality.
    t, k = E.time(), E.read(object())
    a, b = t * k + 1, t * k + 1
    assert a is b and (a == b) is not True
    r = E.loop(4, (t, k), lambda i, s, u: (s * u + i, u + t))
    assert r[0].op == Op.LoopResult and r[0].args[0] is r[1].args[0]


def test_the_intern_key_holds_only_what_the_node_holds() -> None:
    # Operands are frozen into the node's own tuple: a list given to the constructor and
    # changed afterwards changes neither the node nor what a later lookup finds.
    x, y = E.param(0), E.param(1)
    ops = [x]
    n = E.Expr(Op.Neg, E.Type.F64, ops)
    ops[0] = y
    assert isinstance(n.args, tuple) and n.args[0] is x and -x is n and -y is not n and (-y).args[0] is y
    with pytest.raises(AttributeError):
        del n.args
    # A loop leaf's owner is told apart by identity, as the emitter does; an owner
    # that is an expression never meets `==` in the lookup.
    t = E.time()

    def leaf(owner):
        return E.Expr(Op.LoopIndex, E.Type.F64, (), 0.0, 0, owner)

    a, b = leaf(t), leaf(hash(t))
    assert a is not b and a is leaf(t)
