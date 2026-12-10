"""repr of an expression returns promptly whatever its graph shares: a graph that shares
subexpressions is exponentially long written out whole, so repr shows a bounded prefix,
as a refusal's text (_shown) does, and a refusal's text is unchanged."""

from __future__ import annotations

import sys

import pytest

from palladion import expr as E

x, y = E.param(0), E.param(1)


def shared(depth: int):
    e = x
    for _ in range(depth):  # each level reads the one below twice: 2^depth terms written out
        e = e * e + y
    return e


def test_repr_of_a_widely_shared_graph_visits_a_bounded_number_of_nodes(monkeypatch) -> None:
    calls = [0]
    render = E.Expr._render

    def counted(self, depth, budget):
        calls[0] += 1
        return render(self, depth, budget)

    monkeypatch.setattr(E.Expr, "_render", counted)
    text = repr(shared(200))  # written out whole: some 2^200 terms
    assert calls[0] < 10_000
    assert text.endswith("…") or "…" in text


def test_repr_of_a_deep_chain_does_not_exhaust_the_stack() -> None:
    e = x
    for k in range(sys.getrecursionlimit() * 2):
        e = e + float(k)
    assert "…" in repr(e)


def test_a_small_expression_is_written_out_whole() -> None:
    assert repr(E.sin(x) * 2.0 + y) == "Add(Mul(Sin(Param(0)), 2.0), Param(1))"


def test_a_refusals_text_is_unchanged() -> None:
    with pytest.raises(TypeError) as refused:
        float(shared(30))
    assert shared(30)._shown() in str(refused.value)
    assert len(shared(30)._shown()) <= 300
