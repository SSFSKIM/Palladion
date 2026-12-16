"""Root I1's guards on the values the SDK hands out (C3 AD3).

A quantity is a number or an `Expr`, and a point is three of them (`values.py`).
Reading one as a number (`float()`, `int()`, `bool()`, `round()`, a format spec, an
index, a `range`) succeeds on a constant and raises on a value that has no number in
Python yet, at the author's line and with the reactive form in the message, before the
script can branch on it.

A **case** is one reason a value has no number yet: its registry code, how the message
names it, and the form to write. `register(case)` is the one entry point (one code, one
registering module), and a value reaches its case in one of two ways (binding on every
case):

- **held by the SDK**: an object of the SDK raises the case's code itself where a number
  is asked of it (a narration's duration with no bound speech asset, a point or an
  array of control points with an expression among its components: `Vector` asks
  `check` here);
- **an `Expr` with a Read leaf** (`scalar=True`): a scalar reaches the core, whose
  escape rule raises. `register` forwards such a case to the core's
  `palladion.expr.add_escape_case` (C1), consulted only where the core refuses anyway;
  until that hook is on trunk a scalar case reaches only the SDK's own values (the
  scalar-reach test in the guard matrix is a strict xfail that flips when it lands).
  The sentence the core's own refusal of `format()`, `round()` and `bool()` ends with
  is given to it the same way (`set_reactive_form`).

A guarded value never reaches the core as a constant or an estimate. K1's two cases are
the core's own (time, runtime input) and are listed here for the SDK's points. Later
cases join with one `register` call beside the value that carries them and one row of
the guard matrix (`mobject/tests/test_guard_matrix.py`): the container read
(`UNFINISHED_LAYOUT_READ`, V8), the external-TeX width (`UNMATERIALIZED_EXTERNAL_TEX`, V6).
"""

from __future__ import annotations

import operator
import os
import sys
from collections.abc import Callable
from dataclasses import dataclass

import numpy as np

from palladion import expr as X
from palladion.expr import Expr, call_site
from palladion.ir.diagnostics import DiagnosticError, registry

from . import stepping as _stepping
from .stepping import CALL

_IN_CALL = False  # this module's hint that a stepped bake's call is active (`stepping.register`)
_stepping.register(globals())


@dataclass(frozen=True)
class Case:
    """A value without a number yet: `applies(component)` says whether a component is
    one (for a scalar case, a walk of `palladion.expr.leaves(e)` that neither raises
    nor reads a number); `code` is its registry code (`cpp/ir/diagnostics/`); `reads`
    how the message names it; `reactive` the form to write, which the message names;
    `scalar` whether it reaches the core as an `Expr` with a Read leaf."""

    code: str
    applies: Callable[[object], bool]
    reads: str
    reactive: str
    scalar: bool = False


_POINT = ("pass the point itself where a point is expected (placement and every constructor take "
          "expressions), and choose per component with where()/select() instead of a Python if")
# What `format()` and `round()` were reached for: a number on screen.
_SHOWN = ("to show it as a number, use a `DecimalNumber(value)` following the value, whose digits follow it on "
          "every frame; to compute with it, pass it where a value is expected")

# What `bool()` (an `if`, builtin `max()`/`min()` through a comparison, an `==`, or an
# `in` over a list, which truth-tests each `==`) was reached for: a choice (AD3, "A branch
# on a value"), in the order authors meet them, or identity.
_BRANCH = ("for the larger or smaller of two values use `maximum(a, b)` / `minimum(a, b)`; for a value chosen by "
           "a condition, `where(condition, a, b)`; for a choice between objects (`Dot(p) if length < 0.12 else "
           "Arrow(a, b)`), build each once and show it where its branch holds: `dot.visible = length < 0.12` and "
           "`arrow.visible = length >= 0.12`; to order objects by a value that varies (a painter's sort, "
           "`items.sort(key=depth)`), give each its paint order as that value instead, which the engine orders by at "
           "every frame: `item.set_z_index(band + depth(item))` for each item, `band` a number that places the set "
           "among the rest. `==` of an expression builds a condition (pass it to `where`); to ask whether two are the "
           "same expression use `is`, and for membership in a list or tuple `any(x is item for item in seq)`")
# What `int()` and an integer use (an index) were reached for: a list of numbers read at an
# index that varies (`values[int(np.floor(x))]`), which a sampled function holds. Python's
# index wraps a negative one and is valid on [-len, len); a SampledTable has two samples or
# more and holds its nearer end outside its domain, reading linearly between samples, so
# the form reads it at the whole index Python's would, rows included.
_INDEX = ("to read a list of numbers at an index that varies (`values[int(np.floor(x))]`), make it a table the "
          "engine reads (from `palladion.expr`): `sampled(SampledTable(0, len(values) - 1, values), i)` with "
          "`i = where(floor(x) < 0, floor(x) + len(values), floor(x))` (just `floor(x)` where it is never "
          "negative) is `values[int(np.floor(x))]` wherever Python's index is valid, `-len(values) <= floor(x) < "
          "len(values)` (outside it, where Python raises IndexError, the table holds its nearer end); a table has "
          "at least two entries, and a list of one is its number, `values[0]`; for a list of rows, "
          "`sampled(table, i, c)` is component `c` of row `i`; otherwise keep it an expression (attach it to a "
          "property, or use where() for a choice)")
_KEEP = "keep it an expression (attach it to a property, or use where() for a choice)"
# A conversion's sentence, by conversion (the core's `set_reactive_form`).
_FORMS = {"float()": _KEEP, "complex()": _KEEP, "int()": _INDEX, "an integer use": _INDEX, "bool()": _BRANCH,
          "format()": _SHOWN, "round()": _SHOWN}


def _tracker_read(e) -> bool:
    """Whether every leaf of `e` that varies is a read of a tracker's value whose base is a
    number (no time, no runtime input, no other read, no tracker that starts from an
    expression): Manim's `get_value()` before anything plays is then the trackers' numbers,
    and `tracker.base` gives one. Inside a baked call, where `tracker.base` is refused, never.
    Walks the leaves and the trackers' bases only: it neither raises nor reads a number."""
    from palladion.core import Tracker

    if _IN_CALL and CALL.get() is not None:
        return False
    found = False
    for leaf in X.leaves(e):
        if leaf.op == X.Op.Read:
            target = leaf.owner
            node = getattr(target, "node", None)
            if not (isinstance(node, Tracker) and target.channel == "property" and not target.captured):
                return False
            base = node.base("value")
            c = base[target.component] if isinstance(base, tuple) else base
            if isinstance(c, X.Expr) and (c.has_time or c.has_runtime_input or c.has_param or c.has_loop):
                return False  # it starts from a value that varies: its base is no number
            if not isinstance(c, (X.Expr, int, float)):
                return False
            found = True
        elif leaf.op in (X.Op.Time, X.Op.RuntimeInput):
            return False
    return found


# A read of a tracker's value as a number: in Manim, before anything plays, its number.
_BASE = ("the number a tracker holds before the timeline, Manim's `get_value()` before anything plays, is "
         "`tracker.base`: write it in place of `tracker.get_value()` where Manim's code runs once, before the scene "
         "plays; it does not follow later changes, so code Manim runs at every frame (an updater, `always_redraw`) "
         "keeps the expression: ")


def _reactive(what: str):
    """The core's sentence for conversion `what`: its form, led by `tracker.base` where the
    value read is a tracker's."""
    form = _FORMS[what]
    return lambda e: _BASE + form if _tracker_read(e) else form


CASES: dict[str, Case] = {
    "TIME_VARYING_READ": Case("TIME_VARYING_READ", lambda c: isinstance(c, Expr) and c.has_time,
                              "varies with time", _POINT),
    "RUNTIME_INPUT_READ": Case("RUNTIME_INPUT_READ", lambda c: isinstance(c, Expr) and c.has_runtime_input,
                               "depends on a runtime input", _POINT),
}


# The core cannot name an SDK class: its refusal of a conversion of a scalar ends with the
# SDK's sentence for it (C1's `set_reactive_form`, keyed by conversion), once it has it.
if hasattr(X, "set_reactive_form"):
    for _what in _FORMS:
        X.set_reactive_form(_what, _reactive(_what))


# The SDK's package as this module was imported (`palladion`), and its directory.
# pytest's importlib mode imports a second copy of an SDK module under another name
# (`python.palladion.…`) beside the SDK's own, and the copy's classes are not the SDK's:
# its case would miss the objects the SDK hands out.
_PACKAGE = __name__.rsplit(".", 2)[0]
_ROOT = os.path.dirname(os.path.dirname(os.path.realpath(__file__)))
# Each case registered, by id, with the module that registered it: its name and its
# source file (None for a module with no source file, known by its name alone).
_ORIGINS: dict[int, tuple[Case, str, str | None]] = {
    id(c): (c, __name__, os.path.realpath(__file__)) for c in CASES.values()}


def _canonical(module: str, source: str | None) -> str | None:
    """The name the SDK imports `source` under: its path in the package (`palladion.
    narration.narration`); None for a file outside the package; a module with no source
    file is its own name."""
    if source is None:
        return module
    rel = os.path.relpath(source, _ROOT)
    if rel.startswith(os.pardir) or not rel.endswith(".py"):
        return None
    parts = rel[:-3].split(os.sep)
    return ".".join([_PACKAGE, *(parts[:-1] if parts[-1] == "__init__" else parts)])


def register(case: Case, *, replace: bool = False) -> Case:
    """Adds `case` and returns the case its code now has. A case belongs to the module
    that registers it, known by its source file (by its name where it has none): the
    same module imported again (a second copy under another name, or a reload)
    registers the same case, kept from the copy under the name the SDK imports that
    file under (`_canonical`) whichever copy comes last, and another copy's call returns
    the case kept; another module's case under a code already held is refused, unless
    it stands in for it (`replace=True`, a test's). A scalar case is also given to the
    core's escape rule, when the core has the hook (C1's `add_escape_case`)."""
    registry()[case.code]  # the code is in the registry (KeyError otherwise)
    caller = sys._getframe(1).f_globals
    module, file = str(caller.get("__name__")), caller.get("__file__")
    source = os.path.realpath(file) if isinstance(file, str) else None
    held = CASES.get(case.code)
    if held is case:
        return case
    if held is not None and not replace:
        _, held_module, held_source = _ORIGINS.get(id(held), (held, "an unknown module", ""))
        if held_source != source or (source is None and held_module != module):
            raise ValueError(f"guard case {case.code!r} is registered by {held_module}, and {module} registers another "
                             "case under it: give that case its own code in the diagnostics registry "
                             "(cpp/ir/diagnostics/), or stand in for the case with register(case, replace=True)")
        if module != _canonical(module, source):  # another copy of the module that registered it
            return held
    _ORIGINS.setdefault(id(case), (case, module, source))
    CASES[case.code] = case
    if case.scalar and hasattr(X, "add_escape_case"):
        X.add_escape_case(case.code, case.applies, case.reads, case.reactive)
    return case


_K1 = ("TIME_VARYING_READ", "RUNTIME_INPUT_READ")


def case_of(value) -> tuple[Case, object] | None:
    """The case `value` meets, with the component that meets it: registered cases first,
    in registration order, then K1's two, as the core asks them on a scalar, so a
    specific case wins over the broad ones whichever component carries it."""
    components = _components(value)
    order = [c for k, c in CASES.items() if k not in _K1] + [CASES[k] for k in _K1]
    for case in order:
        for c in components:
            if case.applies(c):
                return case, c
    return None


def _components(value):
    if isinstance(value, np.ndarray):
        return value.reshape(-1)
    return (value,)


def check(value, what: str, kind: str = "a point") -> None:
    """Raises the diagnostic of the first case a component of `value` meets, naming
    `what` (the concrete read: "float()", "bool()", ...) at the author's line."""
    found = case_of(value)
    if found is None:
        return
    case, component = found
    reactive = _SHOWN if what in ("format()", "round()") else _BRANCH if what == "bool()" else case.reactive
    raise_case(case, f"{what} of {kind} with a component that {case.reads} ({component!r}): {reactive}.")


def check_index(index) -> None:
    """A reactive index (or a reactive component of a tuple index) raises its guard
    before numpy reads it, where numpy would turn the refusal into an IndexError."""
    for i in index if isinstance(index, tuple) else (index,):
        if isinstance(i, Expr):
            operator.index(i)  # the core's escape rule, at the author's line
        elif isinstance(i, np.ndarray) and i.dtype == object:
            check(i, "an index", "an index array")


def raise_case(case: Case, message: str) -> None:
    file, line = call_site()
    raise DiagnosticError(case.code, message, file, line)


__all__ = ["Case", "CASES", "register", "case_of", "check", "check_index", "raise_case"]
