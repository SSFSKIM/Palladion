"""substitute() and replace_leaves(): leaves replaced all at once, found by identity,
rebuilt through the intern table (so a substituted tree is the tree built by hand), the
type of each leaf kept, and a replacement that reads an enclosing loop's variable
carried into a loop body as a state, as loop() carries it."""

from __future__ import annotations

import time as clock

import numpy as np
import pytest

from palladion import expr as E
from palladion.expr import Op


def p(i: int) -> E.Expr:
    return E.param(i)


def loop_leaves(*roots) -> list:
    g = E.Graph()
    for r in roots:
        g.index(r)
    return [n for n in g.nodes if n.op in (Op.LoopIndex, Op.LoopState)]


def test_parameters_are_replaced_all_at_once() -> None:
    f = p(0) - 2.0 * p(1)
    (g,) = E.substitute([f], {0: p(1), 1: p(0)})
    assert g is p(1) - 2.0 * p(0)  # a swap: no replacement is substituted again


def test_a_missing_parameter_stays_and_an_unread_index_is_no_error() -> None:
    f = p(0) + p(2)
    (g,) = E.substitute([f], {0: 3, 7: E.time()})
    assert g is E.const(3.0) + p(2)


def test_an_untouched_root_is_the_same_object_and_a_number_is_lifted() -> None:
    f = p(1) * E.time()
    a, b = E.substitute([f, 2.5], {0: 1.0})
    assert a is f and b is E.const(2.5)
    assert E.substitute([], {0: 1.0}) == ()


def test_a_substituted_tree_is_the_tree_built_by_hand() -> None:
    table = E.SampledTable(0.0, 1.0, [0.0, 0.5, 2.0])

    def build(x):
        wave = E.summation(5, lambda k: E.sin(k * x) / (k + 1))
        return E.where(x < 1.0, E.mod(x, 0.3), E.sampled(table, x)) + wave + x // 0.7

    swapped = E.time() * 2.0 + E.cos(p(1))
    (g,) = E.substitute([build(p(0))], {0: swapped})
    assert g is build(swapped)


def test_a_shared_graph_is_rebuilt_once() -> None:
    # 200 levels, each reading the one below twice: walked as a tree it is 2^200 paths.
    def build(x):
        y = x
        for _ in range(200):
            y = y * y + x
        return y

    calls = []

    def leaf(e):
        calls.append(e)
        return E.time() if e is p(0) else None

    start = clock.perf_counter()
    (g,) = E.replace_leaves([build(p(0))], leaf)
    assert clock.perf_counter() - start < 2.0
    assert g is build(E.time())
    assert len(calls) == len({id(e) for e in calls}) == 1  # once per distinct leaf


def test_leaf_sees_each_distinct_leaf_once_in_the_order_of_leaves() -> None:
    f = E.where(p(0) < E.time(), p(1) + p(0), E.time() * 3.0)
    seen = []
    g, q = E.replace_leaves([f, p(1)], lambda e: seen.append(e))
    assert g is f and q is p(1)
    want = list(E.leaves(f))  # p(1) is read in f already
    assert len(seen) == len(want) and all(a is b for a, b in zip(seen, want))


def test_nodes_are_found_by_identity_not_by_equality() -> None:
    # 0.0 and -0.0 are two leaves that `==` cannot tell apart (after K1.j, `==` builds a
    # condition whose constant value is true).
    zero, minus_zero = E.const(0.0), E.const(-0.0)
    f = E.time() * zero + minus_zero
    (g,) = E.replace_leaves([f], lambda e: E.const(5.0) if e is zero else None)
    assert g is E.time() * 5.0 + minus_zero
    nan = E.const(float("nan"))
    (h,) = E.replace_leaves([nan + p(0)], lambda e: E.const(1.0) if e is nan else None)
    assert h is E.const(1.0) + p(0)


def test_a_parameter_is_named_by_its_index() -> None:
    with pytest.raises(TypeError, match="index"):
        E.substitute([p(0)], {p(0): 1.0})
    (g,) = E.substitute([p(3)], {np.int64(3): 2.0})
    assert g is E.const(2.0)


def test_a_replacement_keeps_the_type_of_its_leaf() -> None:
    for bad in (True, p(1) < 2.0):
        with pytest.raises(TypeError, match="boolean"):
            E.substitute([p(0) + 1.0], {0: bad})
    flag = E.const(True)
    cond = E.logical_and(flag, p(0) < 1.0)
    with pytest.raises(TypeError, match="number"):
        E.replace_leaves([cond], lambda e: E.const(1.0) if e is flag else None)
    (g,) = E.replace_leaves([cond], lambda e: E.time() < 3.0 if e is flag else None)
    assert g is E.logical_and(E.time() < 3.0, p(0) < 1.0)
    with pytest.raises(TypeError, match="not a number or an Expr"):
        E.replace_leaves([p(0)], lambda e: "x")


def test_a_loop_variable_is_not_replaceable() -> None:
    s = E.loop(3, (0.0, False), lambda k, a, b: (a + k * p(0), b | (a > 1.0)))[0]
    for op in (Op.LoopIndex, Op.LoopState):
        with pytest.raises(ValueError, match="loop variable"):
            E.replace_leaves([s], lambda e, op=op: E.const(1.0) if e.op == op and e.type == E.Type.F64 else None)


def test_a_parameter_in_a_loop_body_is_replaced() -> None:
    s = E.summation(4, lambda k: k * p(0) + p(1))
    (g,) = E.substitute([s], {0: 3.0})
    assert g is E.summation(4, lambda k: k * 3.0 + p(1))
    (h,) = E.substitute([g], {1: 0.5})
    assert float(h) == 3.0 * (0 + 1 + 2 + 3) + 4 * 0.5


def test_a_loop_free_field_inside_a_loop_body() -> None:
    field = p(0) * 0.5 + p(1)

    def by_hand(k, x):
        return x + (x * 0.5 + k)

    def bound(k, x):
        return x + E.substitute([field], {0: x, 1: k})[0]

    g = E.loop(3, 1.0, bound)
    assert g is E.loop(3, 1.0, by_hand)
    x = 1.0
    for k in range(3):
        x = x + (x * 0.5 + k)
    assert float(g) == x


def test_a_field_with_a_loop_inside_a_loop_body_carries_the_outer_variables() -> None:
    # The field's own loop reads p0; substituted with the outer loop's variables, its
    # body would hold a free variable the outer loop never sees, unless it is carried in
    # as a state of the field's loop, as loop() carries it when written by hand.
    field = E.summation(3, lambda j: p(0) * (j + 1))

    def bound(k, x):
        return x + 0.1 * E.substitute([field], {0: x + k})[0]

    def by_hand(k, x):
        return x + 0.1 * E.summation(3, lambda j: (x + k) * (j + 1))

    g = E.loop(4, 1.0, bound)
    assert g is E.loop(4, 1.0, by_hand)
    assert all(n.owner is None for n in loop_leaves(g))
    E.Graph().index(g)
    x = 1.0
    for k in range(4):
        x = x + 0.1 * sum((x + k) * (j + 1) for j in range(3))
    assert float(g) == pytest.approx(x, rel=1e-15)


def test_carrying_through_two_loops_matches_loop_order() -> None:
    # The field's inner loop already carries its outer i; the replacement appears before
    # i in the body, so loop() would carry it first.
    field = E.summation(2, lambda i: E.summation(3, lambda j: p(0) * (j + 1) + i * j))

    def bound(k, x):
        return x * 0.5 + E.substitute([field], {0: x - k})[0]

    def by_hand(k, x):
        return x * 0.5 + E.summation(2, lambda i: E.summation(3, lambda j: (x - k) * (j + 1) + i * j))

    g = E.loop(3, 2.0, bound)
    assert g is E.loop(3, 2.0, by_hand)
    x = 2.0
    for k in range(3):
        x = x * 0.5 + sum((x - k) * (j + 1) + i * j for i in range(2) for j in range(3))
    assert float(g) == pytest.approx(x, rel=1e-15)


def test_a_replacement_with_a_closed_loop_inside_a_body() -> None:
    inner = E.summation(3, lambda j: j * E.time())
    s = E.summation(2, lambda k: k + p(0))
    (g,) = E.substitute([s], {0: inner})
    assert g is E.summation(2, lambda k: k + inner)


def test_an_untouched_body_inside_an_opened_one() -> None:
    # Only the initial value of the field's first loop reads p0; its second loop's body
    # reads nothing replaced but carries i, which the opened body's tracing renames.
    fields = (E.loop(3, p(0), lambda k, s: s * 2.0 + k),
              E.summation(2, lambda i: p(0) + E.summation(3, lambda j: i * j)))

    def bound(k, x):
        a, b = E.substitute(fields, {0: x + k})
        return x * 0.25 + a + b

    def by_hand(k, x):
        y = x + k
        a = E.loop(3, y, lambda q, s: s * 2.0 + q)
        b = E.summation(2, lambda i: y + E.summation(3, lambda j: i * j))
        return x * 0.25 + a + b

    g = E.loop(3, 1.0, bound)
    assert g is E.loop(3, 1.0, by_hand)
    x = 1.0
    for k in range(3):
        a = x + k
        for q in range(3):
            a = a * 2.0 + q
        b = sum((x + k) + sum(i * j for j in range(3)) for i in range(2))
        x = x * 0.25 + a + b
    assert float(g) == pytest.approx(x, rel=1e-15)
