"""The escape rule's hooks for layers above the core (`add_escape_case`, `leaves`) and
the conversions that follow the rule (`format`, `round`, `complex`; `math.trunc` stays
symbolic)."""

from __future__ import annotations

import math
import signal

import pytest

from palladion import expr as E
from palladion.expr import Op
from palladion.ir.diagnostics import DiagnosticError


@pytest.fixture(autouse=True)
def no_cases(monkeypatch):
    monkeypatch.setattr(E, "_ESCAPES", {})
    monkeypatch.setattr(E, "_REACTIVE_FORMS", {})


def test_a_conversion_refusal_ends_with_its_reactive_form() -> None:
    with pytest.raises(DiagnosticError) as err:
        round(E.time())
    assert str(err.value).count(E._REACTIVE_GENERIC) == 1
    E.set_reactive_form("round()", "use DecimalNumber, which follows the value")
    E.set_reactive_form("format()", "use DecimalNumber to show it")
    with pytest.raises(DiagnosticError) as err:
        round(E.runtime_input(0))
    assert err.value.code == "RUNTIME_INPUT_READ" and ": use DecimalNumber, which follows the value." in str(err.value)
    with pytest.raises(DiagnosticError) as err:
        f"{E.time():.1f}"
    assert "format() of a value that varies with time" in str(err.value)
    assert ": use DecimalNumber to show it. (`{e!r}` or `{e!s}` prints the expression itself)" in str(err.value)
    with pytest.raises(DiagnosticError) as err:
        float(E.time())
    assert E._REACTIVE_GENERIC in str(err.value)  # float() has none set
    with pytest.raises(ValueError, match="not a conversion"):
        E.set_reactive_form("str()", "x")


def test_a_reactive_form_may_depend_on_the_expression() -> None:
    """A layer above the core gives a function of the refused expression: its sentence ends
    the refusal, the expression it was given being the one refused."""
    seen = []
    E.set_reactive_form("float()", lambda e: seen.append(e) or ("a time form" if e is E.time() else "another form"))
    with pytest.raises(DiagnosticError) as err:
        float(E.time())
    assert ": a time form." in str(err.value) and seen == [E.time()]
    with pytest.raises(DiagnosticError) as err:
        float(E.runtime_input(0))
    assert err.value.code == "RUNTIME_INPUT_READ" and ": another form." in str(err.value)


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


def test_a_runtime_input_alone_reaches_a_later_case() -> None:
    E.add_escape_case("EXPR_READ_CYCLE", lambda e: e.has_time, "a", "first")
    E.add_escape_case("TIME_VARYING_READ", lambda e: True, "follows an input", "second")
    with pytest.raises(DiagnosticError) as err:
        float(E.runtime_input(0) * 2)
    assert err.value.code == "TIME_VARYING_READ" and "follows an input" in str(err.value) and "second." in str(err.value)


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
    def too_long(*_):
        raise AssertionError("leaves() walks the graph as a tree")

    old = signal.signal(signal.SIGALRM, too_long)
    signal.setitimer(signal.ITIMER_REAL, 5.0)
    try:
        got = list(E.leaves(e))
    finally:
        signal.setitimer(signal.ITIMER_REAL, 0)
        signal.signal(signal.SIGALRM, old)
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


def test_a_refusal_of_a_deep_or_shared_expression_still_reports() -> None:
    deep = E.time()
    for _ in range(3000):
        deep = deep + 1
    wide = E.time() + 1
    for _ in range(200):
        wide = wide * wide
    for e in (deep, wide):
        for convert in (float, round, lambda v: format(v, ".2f")):
            with pytest.raises(DiagnosticError, match="TIME_VARYING_READ") as err:
                convert(e)
            assert len(str(err.value)) < 1000
    # Wide loops whose initial values share the previous result: the refusal's text
    # costs a bounded number of nodes, not one per path.
    e = E.time()
    for _ in range(3):
        e = E.loop(2, [e] * 50, lambda k, *s: s)[0]
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        float(e)


def test_a_format_of_a_parameter_or_loop_variable_names_the_printing_forms() -> None:
    with pytest.raises(TypeError, match="prints the expression"):
        f"{E.param(0)}"
    with pytest.raises(TypeError, match="prints the expression"):
        E.loop(2, 0.0, lambda k, s: s + float(format(k, "")))


def test_trunc_stays_symbolic() -> None:
    x = E.param(0)
    assert math.trunc(x).op == Op.Select  # where(x < 0, ceil(x), floor(x))
    for v, want in [(2.7, 2.0), (-2.7, -2.0), (0.0, 0.0)]:
        assert float(math.trunc(E.const(v))) == want
