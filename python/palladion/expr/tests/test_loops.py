"""Bounded loops (C1 FD4): one node however many iterations, nested loops carrying
an enclosing loop's values as states, and the escape rule inside a body."""

from __future__ import annotations

import math
import threading

import numpy as np
import pytest

from palladion import expr as E
from palladion.expr import Op


def nodes(*roots) -> list:
    g = E.Graph()
    for r in roots:
        g.index(r)
    return g.nodes


def test_a_loop_is_one_node_with_its_states() -> None:
    x = E.param(0)
    s = E.summation(200, lambda k: E.sin(k * x) / (k + 1))
    assert s.op == Op.LoopResult and s.index == 0
    loop = s.args[0]
    assert loop.op == Op.Loop and loop.index == 200 and loop.type == E.Type.Tuple
    init, update = loop.args
    assert init.op == Op.Const and update.op == Op.Add
    assert len(nodes(s)) < 20
    unrolled = sum((E.sin(k * x) / (k + 1) for k in range(200)), E.const(0.0))
    assert len(nodes(unrolled)) > 600


def test_states_of_both_types_and_shapes() -> None:
    x = E.param(0)
    total, hit = E.loop(4, (0.0, False), lambda k, s, h: (s + x, h | (s > 2)))
    assert total.type == E.Type.F64 and hit.type == E.Type.Bool
    with pytest.raises(ValueError, match="returned 1 value"):
        E.loop(3, (0.0, 1.0), lambda k, a, b: a)
    with pytest.raises(TypeError, match="state 0"):
        E.loop(3, 0.0, lambda k, a: a > 1)
    for bad in (-1, 2 ** 24, 2.0, True):
        with pytest.raises(ValueError, match="trip count"):
            E.loop(bad, 0.0, lambda k, a: a)


def test_float_of_a_constant_loop() -> None:
    fib = E.loop(10, (0.0, 1.0), lambda k, a, b: (b, a + b))
    assert float(fib[0]) == 55.0
    assert float(E.summation(4, lambda k: k * k)) == 0 + 1 + 4 + 9
    assert float(E.loop(0, 7.0, lambda k, a: a + 1)) == 7.0


def test_nested_loops_carry_the_enclosing_values() -> None:
    # sum_{i<3} sum_{j<4} (i + 1) * j: the inner body reads the outer i.
    s = E.summation(3, lambda i: E.summation(4, lambda j: (i + 1) * j))
    assert float(s) == sum((i + 1) * j for i in range(3) for j in range(4))
    outer = s.args[0]
    inner_results = [n for n in nodes(s) if n.op == Op.Loop and n is not outer]
    assert len(inner_results) == 1
    inner = inner_results[0]
    assert len(inner.args) == 4  # its own sum, and i carried in as a second state
    leaves = [n for n in nodes(s) if n.op in (Op.LoopIndex, Op.LoopState)]
    assert all(n.owner is None for n in leaves)  # every leaf is bound: none leaks


def test_a_body_cannot_branch_on_the_loop_variable() -> None:
    with pytest.raises(TypeError, match="loop variable"):
        E.loop(3, 0.0, lambda k, s: s + (1.0 if k < 2 else 0.0))
    ok = E.loop(3, 0.0, lambda k, s: s + E.where(k < 2, 1.0, 0.0))
    assert float(ok) == 2.0


def test_a_leaked_loop_variable_is_refused() -> None:
    leaked = []
    E.loop(2, 0.0, lambda k, s: leaked.append(k) or s + k)
    with pytest.raises(ValueError, match="outside its loop"):
        E.loop(2, 0.0, lambda k, s: s + leaked[0])
    g = E.Graph()
    g.index(leaked[0] + 1.0)
    import flatbuffers
    with pytest.raises(ValueError, match="outside its loop"):
        g.write(flatbuffers.Builder(64))


def test_constant_evaluation_follows_the_table() -> None:
    # NaN-propagating minimum and maximum, -0 below +0 on every host, IEEE division, and
    # domain errors as NaN rather than Python exceptions.
    assert math.isnan(float(E.minimum(math.nan, 1.0))) and math.isnan(float(E.maximum(1.0, math.nan)))
    for a, b in ((0.0, -0.0), (-0.0, 0.0)):
        assert math.copysign(1, float(E.minimum(a, b))) == -1 and math.copysign(1, float(E.maximum(a, b))) == 1
    assert float(E.const(1.0) / 0.0) == math.inf
    assert math.isnan(float(E.sqrt(-1.0))) and math.isnan(float(E.const(-8.0) ** (1 / 3)))
    assert float(E.log(0.0)) == -math.inf
    assert float(np.clip(E.const(5.0), 0, 1)) == 1.0


def test_interleaved_traces_keep_their_own_loops() -> None:
    # Thread A opens a loop and waits inside its body while thread B opens its own;
    # A closes first. B's nested loop must still see B's outer loop as open.
    a_open, b_open, a_closed = threading.Event(), threading.Event(), threading.Event()
    results: dict[str, E.Expr] = {}
    errors: list[BaseException] = []

    def a() -> None:
        def body(k, s):
            a_open.set()
            b_open.wait(5)
            return s + k

        results["a"] = E.loop(3, 0.0, body)
        a_closed.set()

    def b() -> None:
        a_open.wait(5)

        def outer(k, s):
            b_open.set()
            a_closed.wait(5)
            return s + E.loop(2, 0.0, lambda j, t: t + k * j)  # reads the enclosing k

        try:
            results["b"] = E.loop(4, 0.0, outer)
        except BaseException as e:  # noqa: BLE001 - reported below
            errors.append(e)

    threads = [threading.Thread(target=a), threading.Thread(target=b)]
    for t in threads:
        t.start()
    for t in threads:
        t.join(10)
    assert not errors, errors
    assert float(results["a"]) == 3.0 and float(results["b"]) == 6.0
