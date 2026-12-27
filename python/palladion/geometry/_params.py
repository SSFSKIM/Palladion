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
  makes the shape follow them (AD4 item 5). The shape is held in the frame with them.
- `passed`: handed on to a superclass's constructor (or to the pieces the shape is
  built from), whose own classification applies; one that varies makes the shape an
  expression path too, as its pieces are.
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
from palladion.mobject import Mobject, VMobject
from palladion.mobject.in_frame import goes_with
from palladion.mobject.style import STROKE_FORMS, STYLE_KEYWORDS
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


def refuse_varying(cls_name: str, why: str) -> None:
    """AD3's guard at the author's line for what has no expression form, `why` naming it."""
    file, line = call_site()
    raise DiagnosticError("TIME_VARYING_READ", why, file, line)


def _refuse_mobject(cls_name: str, name: str, decides: str) -> None:
    """AD3's guard, at the author's line: a parameter that decides structure was given a
    mobject that varies (an expression path, a path an expression moves, a live view)."""
    file, line = call_site()
    raise DiagnosticError(
        "TIME_VARYING_READ",
        f"{cls_name}'s `{name}` is given a mobject that varies (an expression path, a path an expression moves, or a "
        f"live view), but it decides {decides}, which is read from its points as numbers when the shape is built: "
        "give one built from numbers, and move or scale the shape as a whole", file, line)


def _refuse(cls_name: str, name: str, decides: str, value: Expr, instead: str = "") -> None:
    """AD3's guard, at the author's line: a parameter that decides structure was given a
    value that varies with time or has no single value. `instead` is what to write, where a class has it."""
    if value.has_time:
        file, line = call_site()
        raise DiagnosticError(
            "TIME_VARYING_READ",
            f"{cls_name}'s `{name}` is given a value that varies with time, but it decides {decides}, which is "
            f"fixed when the shape is built: give it a number. For a shape whose {decides} changes as the scene "
            "runs, build one per value and animate from one to the next" + instead, file, line)
    raise TypeError(f"{cls_name}'s `{name}` decides {decides} and needs one number; it was given an expression "
                    "of a domain parameter or loop variable, which has none")


def _number(v):
    """A constant `v` (a number, or an expression that folds to one, or a sequence of
    them) as numbers, integral values as `int`; raises AD3's guard through `_refuse`'s
    caller where it varies. Returns `(value, changed)`."""
    if isinstance(v, Expr):
        e = fold(v)
        if isinstance(e, Expr):
            if e.has_time or e.has_param or e.has_loop:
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


def _constants(v):
    """`v` with each expression that does not vary (a constant one) read as its number,
    the rest as given: an expression parameter given a constant expression builds as
    from that number (the constant path, Manim's arithmetic). Returns `(value, changed)`."""
    if type(v) in _PLAIN:
        return v, False
    if isinstance(v, Expr):
        e = fold(v)
        if isinstance(e, Expr) and (e.has_time or e.has_param or e.has_loop):
            return v, False
        return float(e), True
    if isinstance(v, (list, tuple)) or (isinstance(v, np.ndarray) and v.dtype == object):
        items = v.reshape(-1).tolist() if isinstance(v, np.ndarray) else v
        if _settled(items):
            return v, False
        items = [_constants(x) for x in items]
        if not any(changed for _, changed in items):
            return v, False
        values = [x for x, _ in items]
        if isinstance(v, np.ndarray):
            a = np.empty(v.shape, dtype=object)
            a.flat[:] = values
            return (a.astype(float) if not any(isinstance(x, Expr) for x in values) else a), True
        return type(v)(values), True
    if isinstance(v, dict):
        items = {k: _constants(x) for k, x in v.items()}
        if not any(changed for _, changed in items.values()):
            return v, False
        return {k: x for k, (x, _) in items.items()}, True
    return v, False


_PLAIN = frozenset((int, float, bool, str, type(None), np.float64, np.int64))


def _settled(items) -> bool:
    """Whether each of `items` is plain or an expression that reads the time: none is a constant one."""
    for x in items:
        kind = type(x)
        if kind not in _PLAIN and not (kind is Expr and x.has_time):
            return False
    return True


def _number_like(v) -> bool:
    """Whether `v` holds no expression and no mobject, by its type alone."""
    kind = type(v)
    if kind in _PLAIN:
        return True
    if kind is tuple or kind is list:
        return _PLAIN.issuperset(map(type, v)) or all([type(x) in _PLAIN or _array_of_numbers(x) for x in v])
    return _array_of_numbers(v)


def _array_of_numbers(v) -> bool:
    return isinstance(v, np.ndarray) and v.dtype != object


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
        sig = inspect.signature(init)
        var_kw = next((p.name for p in sig.parameters.values() if p.kind is inspect.Parameter.VAR_KEYWORD), None)
        following = (*params.expression, *params.targets, *params.passed)  # a piece that varies, the whole too
        kinds = {p.name: p.kind for p in sig.parameters.values()}
        _, *in_order = [n for n, k in kinds.items() if k is inspect.Parameter.POSITIONAL_OR_KEYWORD]
        rest = next((n for n, k in kinds.items() if k is inspect.Parameter.VAR_POSITIONAL), None)
        checked = {*params.structural, *following}
        named = frozenset(kinds) - {var_kw, rest}
        assert inspect.Parameter.POSITIONAL_ONLY not in kinds.values(), "`constant` takes every parameter by name"

        def constant(args, kwargs) -> bool:
            """Whether what is looked at below is plain numbers, words and points of numbers, so that nothing there
            would be changed or refused, and the arguments fit (the binding says how they do not)."""
            if var_kw is None and not named.issuperset(kwargs) or rest is None and len(args) > len(in_order):
                return False
            for name, v in zip(in_order, args):
                if name in kwargs or name in checked and not _number_like(v):
                    return False
            return all([_number_like(v) for name, v in kwargs.items() if name in checked]) and (
                rest not in checked or all(map(_number_like, args[len(in_order):])))

        @functools.wraps(init)
        def __init__(self, *args, **kwargs):
            if "_paint_stays" in self.__dict__:  # it makes a part of what the whole's constructor makes
                make(self, args, kwargs)
                return
            self._paint_stays = True  # a paint given with a shape lies where it is told, however the shape is made
            try:
                make(self, args, kwargs)
            finally:
                self.__dict__.pop("_paint_stays", None)

        def make(self, args, kwargs):
            if constant(args, kwargs):
                init(self, *args, **kwargs)
                return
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
                        _refuse(type(self).__name__, name, decides, varies, getattr(self, "_INSTEAD", ""))
                    given = ba.arguments[name]
                    for m in (given if isinstance(given, (list, tuple)) else (given,)):
                        if isinstance(m, Mobject) and _follows(m):
                            _refuse_mobject(type(self).__name__, name, decides)
                    if c:
                        ba.arguments[name], changed = value, True
            for name in params.expression:  # a constant expression is the number it is
                if name in ba.arguments:
                    value, c = _constants(ba.arguments[name])
                    if c:
                        ba.arguments[name], changed = value, True
            # A path whose points follow a value that varies is an expression path (AD6),
            # chosen here, before the node is made.
            if (var_kw is not None and isinstance(self, VMobject) and "expression_points" not in kwargs
                    and any(name in ba.arguments and _follows(_shaping(ba.arguments[name]) if name in params.passed
                                                              else ba.arguments[name]) for name in following)):
                ba.arguments.setdefault(var_kw, {})["expression_points"] = True
                changed = True
            if changed:  # a constant expression is passed on as the number it is
                init(*ba.args, **ba.kwargs)
            else:
                init(self, *args, **kwargs)
            for name in params.targets:  # held in the frame with what it is made about
                given = ba.arguments.get(name)
                goes_with(self, *(m for m in (given if isinstance(given, (list, tuple)) else (given,))
                                  if isinstance(m, Mobject)))

        return __init__

    return wrap


# What a piece's configuration holds that paints it and does not move a point.
_PAINT = frozenset((*STYLE_KEYWORDS, *STROKE_FORMS, "background_stroke_color", "background_stroke_width", "background_stroke_opacity",
                    "sheen_factor", "sheen_direction", "z_index", "blend", "brightness", "key"))


def _shaping(v):
    """A passed configuration (keywords for a piece, or a list of them) less its paint."""
    if isinstance(v, dict):
        return {k: x for k, x in v.items() if k not in _PAINT}
    if isinstance(v, (list, tuple)):
        return type(v)(_shaping(x) for x in v)
    return v


def _follows(v) -> bool:
    """Whether `v` makes a shape's points expressions: an expression that varies, a
    sequence or array holding one, an expression path, a path an expression moves, turns or sizes, or a
    view (`.live`) of a mobject."""
    if type(v) in _PLAIN:
        return False
    if isinstance(v, Expr):
        v = fold(v)
        return isinstance(v, Expr) and (v.has_time or v.has_param or v.has_loop)
    if isinstance(v, Mobject):
        return getattr(v, "_real", None) is not None or any(
            getattr(m, "expression_points", False) or getattr(m, "_live", False) or any(map(_follows, getattr(m, "_T", ())))
            for m in v.get_family())
    if isinstance(v, (list, tuple)) or (isinstance(v, np.ndarray) and v.dtype == object):
        for x in v.reshape(-1).tolist() if isinstance(v, np.ndarray) else v:
            if type(x) not in _PLAIN and _follows(x):
                return True
        return False
    if isinstance(v, dict):
        return any(_follows(x) for x in v.values())
    return False


def params_of(cls) -> Params | None:
    """The classification `cls`'s own `__init__` carries, if it defines one."""
    init = cls.__dict__.get("__init__")
    return None if init is None else getattr(init, "__params__", None)
