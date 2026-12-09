"""Which constructor parameters of each geometry class may be expressions (C3 V4, AD4).

Each class's `__init__` is decorated with `classified(...)`, which names every one of
its own parameters exactly once:

- `expression`: may be an expression; the shape's points follow it (an expression
  path, AD6), built by Manim's own arithmetic run on the expression.
- `structural`: decides the construction's structure (a count of curves, vertices or
  dashes, or which branch Manim's construction takes), so it is fixed when the shape is
  built. Given an expression that varies, it raises AD3's guard at the author's line;
  given a constant expression, it is passed on as the number it is.
- `targets`: mobjects the shape is sized or placed from; a live read (`target.live`)
  makes the shape follow them (AD4 item 5).
- `passed`: handed on to a superclass's constructor (or to the pieces the shape is
  built from), whose own classification applies.
- `inert`: does not reach the points (style, keys, configuration read as given).

A parameter a superclass also takes is classified again where the subclass names it,
since the subclass may use it differently.
"""

from __future__ import annotations

import functools
import inspect
from dataclasses import dataclass

import numpy as np

from palladion.expr import Expr, call_site
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.values import fold


@dataclass(frozen=True)
class Params:
    expression: frozenset[str]
    structural: dict[str, str]  # name -> what it decides
    targets: frozenset[str]
    passed: frozenset[str]
    inert: frozenset[str]

    def names(self) -> list[str]:
        return [*self.expression, *self.structural, *self.targets, *self.passed, *self.inert]


def _refuse(cls_name: str, name: str, decides: str, value: Expr) -> None:
    """AD3's guard, at the author's line: a parameter that decides structure was given a
    value that varies (with time or a runtime input) or has no single value."""
    if value.has_time or value.has_runtime_input:
        file, line = call_site()
        code, varies = (("TIME_VARYING_READ", "varies with time") if value.has_time else
                        ("RUNTIME_INPUT_READ", "depends on a runtime input"))
        raise DiagnosticError(
            code, f"{cls_name}'s `{name}` is given a value that {varies}, but it decides {decides}, which is "
            f"fixed when the shape is built: give it a number. For a shape whose {decides} changes as the scene "
            "runs, build one per value and animate from one to the next", file, line)
    raise TypeError(f"{cls_name}'s `{name}` decides {decides} and needs one number; it was given an expression "
                    "of a domain parameter or loop variable, which has none")


def _number(v):
    """A constant `v` (a number, or an expression that folds to one, or a sequence of
    them) as numbers, integral values as `int`; raises AD3's guard through `_refuse`'s
    caller where it varies. Returns `(value, changed)`."""
    if isinstance(v, Expr):
        e = fold(v)
        if isinstance(e, Expr):
            if e.has_time or e.has_runtime_input or e.has_param or e.has_loop:
                raise _Varies(e)
            e = float(e)  # a constant expression: its read is allowed (I1)
        return (int(e) if float(e).is_integer() else float(e)), True
    if isinstance(v, (list, tuple)) or (isinstance(v, np.ndarray) and v.dtype == object):
        items = [_number(x) for x in (v.flat if isinstance(v, np.ndarray) else v)]
        if not any(changed for _, changed in items):
            return v, False
        values = [x for x, _ in items]
        if isinstance(v, np.ndarray):
            return np.array(values, dtype=float).reshape(v.shape), True
        return type(v)(values), True
    return v, False


class _Varies(Exception):
    def __init__(self, expr: Expr) -> None:
        self.expr = expr


def classified(*, expression=(), structural: dict[str, str] | None = None, targets=(), passed=(), inert=()):
    params = Params(frozenset(expression), dict(structural or {}), frozenset(targets), frozenset(passed),
                    frozenset(inert))
    named = params.names()
    assert len(named) == len(set(named)), f"a parameter classified twice: {named}"

    def wrap(init):
        init.__params__ = params
        if not params.structural:
            return init
        sig = inspect.signature(init)

        @functools.wraps(init)
        def __init__(self, *args, **kwargs):
            ba = sig.bind_partial(self, *args, **kwargs)
            changed = False
            for name, decides in params.structural.items():
                if name in ba.arguments:
                    try:
                        value, c = _number(ba.arguments[name])
                    except _Varies as v:
                        varies = v.expr
                    else:
                        varies = None
                    if varies is not None:  # raised outside the handler: no chained traceback
                        _refuse(type(self).__name__, name, decides, varies)
                    if c:
                        ba.arguments[name], changed = value, True
            if changed:  # a constant expression is passed on as the number it is
                init(*ba.args, **ba.kwargs)
            else:
                init(self, *args, **kwargs)

        return __init__

    return wrap


def params_of(cls) -> Params | None:
    """The classification `cls`'s own `__init__` carries, if it defines one."""
    init = cls.__dict__.get("__init__")
    return None if init is None else getattr(init, "__params__", None)
