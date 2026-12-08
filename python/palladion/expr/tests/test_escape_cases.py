"""The escape rule's hooks for layers above the core (`add_escape_case`, `leaves`) and
the conversions that follow the rule (`format`, `round`, `complex`; `math.trunc` stays
symbolic)."""

from __future__ import annotations

import math

import pytest

from palladion import expr as E
from palladion.expr import Op
from palladion.ir.diagnostics import DiagnosticError


@pytest.fixture(autouse=True)
def no_cases(monkeypatch):
    monkeypatch.setattr(E, "_ESCAPES", {})


def reads_target(target):
    return lambda e: any(x.op == Op.Read and x.owner == target for x in E.leaves(e))


def test_a_registered_case_gives_the_refusal_its_code_and_text() -> None:
    E.add_escape_case("EXPR_READ_CYCLE", reads_target("box"), "follows a box", "attach it reactively")
    with pytest.raises(DiagnosticError) as err:
        float(E.read("box") * 2 + 1)
    assert err.value.code == "EXPR_READ_CYCLE"
    assert "float() of a value that follows a box (" in str(err.value) and ": attach it reactively." in str(err.value)
    # A case that does not apply leaves the core's refusal.
    with pytest.raises(DiagnosticError) as err:
        bool(E.read("other") > 0)
    assert err.value.code == "TIME_VARYING_READ"


def test_cases_run_in_registration_order_and_a_code_registered_again_keeps_its_place() -> None:
    E.add_escape_case("EXPR_READ_CYCLE", lambda e: True, "a", "first")
    E.add_escape_case("TIME_VARYING_READ", lambda e: True, "b", "second")
    E.add_escape_case("EXPR_READ_CYCLE", lambda e: e.has_runtime_input, "c", "first, replaced")
    with pytest.raises(DiagnosticError) as err:
        float(E.time())
    assert err.value.code == "TIME_VARYING_READ"
    with pytest.raises(DiagnosticError) as err:
        float(E.runtime_input(0) + E.time())
    assert err.value.code == "EXPR_READ_CYCLE" and "first, replaced" in str(err.value)


def test_a_constant_read_calls_no_case() -> None:
    calls = []
    E.add_escape_case("EXPR_READ_CYCLE", lambda e: calls.append(e) or True, "x", "y")
    c = E.const(2.0) * 3 + 1
    assert float(c) == 7.0 and int(c) == 7 and bool(c) and f"{c:.1f}" == "7.0" and round(c) == 7
    assert calls == []


def test_an_unregistered_code_fails_when_registered() -> None:
    with pytest.raises(ValueError, match="not in the diagnostics registry"):
        E.add_escape_case("NO_SUCH_CODE_ANYWHERE", lambda e: True, "x", "y")


def test_leaves_visits_each_distinct_leaf_once_on_a_shared_graph() -> None:
    x, t = E.param(0), E.time()
    e = x + t
    for _ in range(200):  # a tree walk of this is 2**200 nodes
        e = e * e
    got = list(E.leaves(e))
    assert got == [x, t]
    assert list(E.leaves(3.0))[0].op == Op.Const


def test_format_round_and_complex_follow_the_escape_rule() -> None:
    c = E.const(2.5)
    assert f"{c}" == "2.5" and f"{c:08.3f}" == "0002.500" and format(E.const(1) < 2) == "True"
    assert round(c) == 2 and round(E.const(2.345), 2) == 2.35 and complex(c) == 2.5 + 0j
    t = E.time()
    for convert, what in [(lambda: f"{t}", "format()"), (lambda: f"{t:.2f}", "format()"),
                          (lambda: round(t), "round()"), (lambda: round(t, 1), "round()"),
                          (lambda: complex(t), "complex()")]:
        with pytest.raises(DiagnosticError, match=r"TIME_VARYING_READ: " + what.replace("(", r"\(").replace(")", r"\)")):
            convert()
    with pytest.raises(DiagnosticError, match="prints the expression"):
        f"{t}"
    assert f"{t!r}" == "time" and f"{t!s}" == "time"


def test_trunc_stays_symbolic() -> None:
    x = E.param(0)
    assert math.trunc(x).op == Op.Select  # where(x < 0, ceil(x), floor(x))
    for v, want in [(2.7, 2.0), (-2.7, -2.0), (0.0, 0.0)]:
        assert float(math.trunc(E.const(v))) == want
