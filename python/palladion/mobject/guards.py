"""Root I1's guards on the values the SDK hands out (C3 AD3).

A quantity is a number or an `Expr`, and a point is three of them (`values.py`).
Reading one as a number, by `float()`, `int()`, `bool()`, an index or a `range`,
succeeds on a constant and raises on a value that has no number in Python yet, at the
author's line and with the reactive form in the message, before the script can branch
on it. A scalar `Expr` guards itself (the core's escape rule: `TIME_VARYING_READ`,
`RUNTIME_INPUT_READ`); a value of the SDK made of several components, a point or an
array of control points (`Vector`), asks `check` here.

A **case** is one reason a component has no number yet, with its code and the form to
write. K1's two are here. A later case joins with one `register` call beside the value
that carries it, and one row of the guard matrix (`mobject/tests/test_guard_matrix.py`):
the container read (`UNFINISHED_LAYOUT_READ`, V8), the speech duration
(`UNMATERIALIZED_SPEECH_DURATION`, the narration vocabulary), the external-TeX width
(`UNMATERIALIZED_EXTERNAL_TEX`, V6). A component that is an object of the SDK's own
(not an `Expr`) guards its own `float()` the same way, by calling `check(self, ...)`.
"""

from __future__ import annotations

from collections.abc import Callable
from dataclasses import dataclass

import numpy as np

from palladion.expr import Expr, call_site
from palladion.ir.diagnostics import DiagnosticError


@dataclass(frozen=True)
class Case:
    """A component without a number yet: `applies(component)` says whether it is one;
    `code` is its registry code (`cpp/ir/diagnostics/`); `reads` how the message names
    it; `reactive` the form to write, which the message names."""

    code: str
    applies: Callable[[object], bool]
    reads: str
    reactive: str


_POINT = ("pass the point itself where a point is expected (placement and every constructor take "
          "expressions), and choose per component with where()/select() instead of a Python if")

CASES: list[Case] = [
    Case("TIME_VARYING_READ", lambda c: isinstance(c, Expr) and c.has_time, "varies with time", _POINT),
    Case("RUNTIME_INPUT_READ", lambda c: isinstance(c, Expr) and c.has_runtime_input,
         "depends on a runtime input", _POINT),
]


def register(case: Case) -> Case:
    """Adds a case; the first case that applies to a component is the one raised."""
    CASES.append(case)
    return case


def _components(value):
    if isinstance(value, np.ndarray):
        return value.reshape(-1)
    return (value,)


def case_of(value) -> tuple[Case, object] | None:
    """The first case met by a component of `value`, with that component."""
    for c in _components(value):
        for case in CASES:
            if case.applies(c):
                return case, c
    return None


def check(value, what: str, kind: str = "a point") -> None:
    """Raises the diagnostic of the first case a component of `value` meets, naming
    `what` (the concrete read: "float()", "bool()", ...) at the author's line."""
    found = case_of(value)
    if found is None:
        return
    case, component = found
    file, line = call_site()
    raise DiagnosticError(case.code, f"{what} of {kind} with a component that {case.reads} ({component!r}): "
                          f"{case.reactive}.", file, line)


__all__ = ["Case", "CASES", "register", "case_of", "check"]
