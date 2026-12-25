"""substitute() and replace_leaves(): leaves replaced all at once, found by identity,
rebuilt through the intern table (so a substituted tree is the tree built by hand), the
type of each leaf kept, and a replacement that reads a loop variable refused where it
would land in a loop's body or where no loop being traced owns the variable."""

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

    start = clock.process_time()
    (g,) = E.replace_leaves([build(p(0))], leaf)
    assert clock.process_time() - start < 2.0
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


def test_a_replacement_with_a_closed_loop_inside_a_body() -> None:
    inner = E.summation(3, lambda j: j * E.time())
    s = E.summation(2, lambda k: k + p(0))
    (g,) = E.substitute([s], {0: inner})
    assert g is E.summation(2, lambda k: k + inner)



def test_a_replacement_reading_a_loop_variable_is_refused_in_a_loop_body() -> None:
    # The field's own loop reads p0: the outer loop's variables would land in its body,
    # which binds only its own.
    field = E.summation(3, lambda j: p(0) * (j + 1))
    with pytest.raises(ValueError, match="lands in a loop's body"):
        E.loop(4, 1.0, lambda k, x: x + 0.1 * E.substitute([field], {0: x + k})[0])
    nested = E.summation(2, lambda i: p(0) + E.summation(3, lambda j: i * j))
    with pytest.raises(ValueError, match="lands in a loop's body"):
        E.loop(2, 1.0, lambda k, x: E.substitute([nested], {0: k})[0])


def test_a_loop_variable_in_a_loops_initial_value_is_its_tracers() -> None:
    # A loop's initial values stand outside its body: there the traced loop's variables
    # may land.
    field = E.loop(3, p(0), lambda q, s: s * 2.0 + q)

    def bound(k, x):
        return x * 0.25 + E.substitute([field], {0: x + k})[0]

    def by_hand(k, x):
        return x * 0.25 + E.loop(3, x + k, lambda q, s: s * 2.0 + q)

    g = E.loop(3, 1.0, bound)
    assert g is E.loop(3, 1.0, by_hand)
    x = 1.0
    for k in range(3):
        a = x + k
        for q in range(3):
            a = a * 2.0 + q
        x = x * 0.25 + a
    assert float(g) == x


def test_a_loop_variable_no_traced_loop_owns_is_refused() -> None:
    leaked = []
    E.summation(2, lambda k: leaked.append(k) or k)
    with pytest.raises(ValueError, match="outside its loop"):
        E.substitute([p(0) + 1.0], {0: leaked[0]})
    bound = E.summation(2, lambda k: k * 3.0).args[0].args[1].args[1]  # LoopIndex * 3.0
    assert bound.op == Op.Mul and bound.has_loop
    with pytest.raises(ValueError, match="outside its loop"):
        E.substitute([p(0)], {0: bound})


def test_an_authored_state_that_passes_a_variable_through_is_kept() -> None:
    def f(k, q):
        # b is the author's state, which only passes k through: nothing reads it.
        return E.loop(2, (0.0, k), lambda j, a, b: (a + q, b))[0]

    def bound(k, x):
        got = E.substitute([f(k, p(0))], {0: 2.0})[0]
        assert got is f(k, 2.0)
        return x + got

    g = E.loop(3, 0.0, bound)
    assert g is E.loop(3, 0.0, lambda k, x: x + f(k, 2.0))
    assert float(g) == 3 * 2 * 2.0


def test_sibling_loops_sharing_a_body_are_rebuilt_once() -> None:
    # Inside an enclosing loop, each level's two loops carry its index, so their one shared
    # body reads a loop variable: a walk that rebuilt each loop's body afresh would
    # double its work per level.
    def build(x):
        for _ in range(12):
            x = E.summation(2, lambda k, x=x: k * x) + E.summation(3, lambda k, x=x: k * x)
        return x

    f = E.summation(2, lambda i: build(p(0) * i))
    start = clock.process_time()
    (g,) = E.substitute([f], {0: E.time()})
    assert clock.process_time() - start < 0.05
    assert g is E.summation(2, lambda i: build(E.time() * i))


def test_deeply_nested_loops() -> None:
    def build(x):
        for _ in range(600):  # each loop's body holds the one before
            x = E.loop(1, 0.0, lambda k, s, x=x: s + x)
        return x

    (g,) = E.substitute([build(p(0))], {0: E.time()})
    assert g is build(E.time())


def test_a_huge_expression_as_a_key_is_refused_with_a_bounded_message() -> None:
    key = p(0)
    for _ in range(12):  # written out whole, some 2^12 terms
        key = key * key + p(1)
    assert len(repr(key)) > 10_000
    with pytest.raises(TypeError, match="index") as refused:
        E.substitute([p(0)], {key: 1.0})
    assert len(str(refused.value)) < 1000


def test_replacements_sharing_a_prefix_are_checked_once() -> None:
    # Inside a traced loop, replacement j is the first j terms of one sum: checking each
    # replacement's loop variables afresh walks the shared prefix once per replacement.
    n = 1600

    def body(k, x):
        prefixes, acc = [], x
        for j in range(n):
            acc = acc + k * j
            prefixes.append(acc)
        root = p(0)
        for j in range(1, n):
            root = root + p(j)
        each = dict(enumerate(prefixes))
        # The reference replaces param(0) alone, by the whole sum. Its check walks the same
        # shared structure once, and with one replacement no regression to a walk per
        # replacement can slow it. param(0) is root's deepest leaf, so it also rebuilds all
        # of root's n - 1 sums, as the substitution timed against it does: the two differ
        # only in n replacements against one.
        whole = {0: prefixes[-1]}
        for _ in range(3):
            start = clock.process_time()
            once = E.substitute([root], whole)
            reference.append(clock.process_time() - start)
            del once  # each result is freed outside the timing, so its nodes are built afresh
            start = clock.process_time()
            (got,) = E.substitute([root], each)
            took.append(clock.process_time() - start)
            want = prefixes[0]
            for j in range(1, n):
                want = want + prefixes[j]
            assert got is want
            del got, want
        return x

    took: list[float] = []
    reference: list[float] = []
    E.loop(1, 0.0, body)
    # The checks keep no count to read, so they are timed against the reference, in this
    # process's CPU time and in the same traced loop: a loaded host stretches both alike.
    # One walk costs about what the reference does; a walk per replacement some 80 times it.
    # The least of three runs on each side keeps one late run from deciding.
    assert min(took) < 10 * min(reference), f"{min(took):.4f} s of CPU against {min(reference):.4f} s"


def test_what_many_calls_share_is_replaced_once():
    seen, done = [], {}
    shared = p(0) * 2.0 + E.time()

    def leaf(e):
        seen.append(e)
        return 3.0 if e.op == E.Op.Param else None

    first, = E.replace_leaves([shared + 1.0], leaf, done=done)
    second, = E.replace_leaves([shared * 5.0], leaf, done=done)
    assert first is E.lift(3.0) * 2.0 + E.time() + 1.0 and second is (E.lift(3.0) * 2.0 + E.time()) * 5.0
    assert sum(e.op == E.Op.Param for e in seen) == 1 == sum(e.op == E.Op.Time for e in seen)
