"""palladion.expr — `Expr`, traced Python arithmetic that becomes ExprIR (root I2, C1 FD4).

An `Expr` is an immutable node of a typed expression DAG. Arithmetic, comparisons,
the numpy ufuncs in `UFUNCS` (through `__array_ufunc__`) and the numpy functions in
`ARRAY_FUNCTIONS` (through `__array_function__`) build new nodes; equal nodes are
the same object (hash-consed), so a scene's graph shares its subexpressions.

An Expr's binary operator leaves an array operand of dimension above 0 to numpy, so
`x * a` broadcasts through `__array_ufunc__` into the object array `a * x` gives (`==`
and `!=` excepted); a 0-d array is lifted as its `.item()`, and a list or tuple is refused.

Leaves: `time()` (absolute scene time in seconds), `param(i)` (a domain parameter
whose meaning the consumer states: a curve's t, a surface's u and v, a rate
function's progress), constants, and reads of another node's evaluated state
(`read`; C3 AD6), whose target is the leaf's `owner` and whose index the emitter
assigns. A read is never concrete in Python,
whatever clips are attached later: it counts as varying with time.

`ago(value, seconds)` is a value a moment ago, and `time(since=action)` the time since an item
of the timeline starts; both are written out when the scene is compiled.

`loop(count, init, body)` is a bounded loop with a constant trip count, one node
however many iterations (C1 FD4): a sum of 200 terms stays small, where a Python
`for` over traced values unrolls into 200 copies of its body.

Every op the tracer emits has the semantics of the operation table (cpp/eval:
`pld-ir ops`), which follows NumPy where a NumPy function maps onto an op; the
constant evaluator behind `float()` applies the same rules.

The float/bool escape rule (root I1): `float()`, `int()` and `bool()` succeed on a
constant expression and raise `TIME_VARYING_READ` on a value that varies with time,
before the script can branch on it;
`format()`, `round()` and `complex()` follow the same rule, and `math.trunc()` stays
symbolic like `math.floor()`. A layer above the core can give such a refusal a more
specific code (`add_escape_case`); it never refuses a constant.

`==` and `!=` are conditions, as `<` is: between an expression and an expression or a
number they build `eq(a, b)` and `logical_not(eq(a, b))`, so a Python branch on one
meets the escape rule above (`bool()`, which names where()), and a constant one reads
as its value (`const(2) == 2` is true). They are IEEE comparisons, as the engine's
evaluators make them: where an operand is NaN, `==` is false and `!=` is true, so
`x == x` is false for a NaN `x`. Against anything else (`None`, a string, a tuple)
they are Python's fallback: `x == None` is False. Identity of expressions is `is`,
and hashing stays identity, so an `Expr` keys a dict or a set as before; but `in`,
`list.index`, `list.count` and `list.remove` compare with `==` past an identical
entry, so `x in [y, z]` over distinct traced `y`, `z` raises through the escape rule.
Ask about identity instead: `any(e is x for e in xs)`.
"""

from __future__ import annotations

import contextvars
import functools
import hashlib
import math
import operator
import sys
from collections.abc import Callable
from pathlib import Path

import numpy as np

from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.ir.schema_fb import ExprType as Type

from . import _nodes, curves

__all__ = [
    "Expr", "Op", "Type", "time", "ago", "param", "const", "lift", "call_site", "where", "select", "eq", "logical_not",
    "logical_and", "logical_or", "sin", "cos", "tan", "arcsin", "arccos", "arctan", "arctan2", "sinh",
    "cosh", "tanh", "exp", "log", "sqrt", "floor", "ceil", "minimum", "maximum", "trace", "Graph", "loop",
    "summation", "read", "leaves", "replace_leaves", "substitute", "add_escape_case", "set_reactive_form",
    "mod", "floor_divide", "clip", "sign", "smoothstep", "SampledTable",
    "sampled", "sampled_function_bytes", "random",
]

_PKG = str(Path(__file__).resolve().parents[1])


@functools.cache
def _internal(file: str) -> bool:
    return file.startswith(_PKG) and "tests" not in file[len(_PKG):].split("/")


def call_site() -> tuple[str, int]:
    """The first frame outside the palladion package (its tests count as outside):
    the author's file and line."""
    f = sys._getframe(1)
    while f is not None and _internal(f.f_code.co_filename):
        f = f.f_back
    if f is None:
        return ("<unknown>", 0)
    return (f.f_code.co_filename, f.f_lineno)


def _array(o) -> bool:
    """Whether a binary operator's operand is numpy's to broadcast: an array of dimension
    above 0 (a 0-d array is lifted as its `.item()`)."""
    return isinstance(o, np.ndarray) and o.ndim > 0


_NODES = _nodes.choose()  # compiled, or Python's own


# How much of an expression repr writes out: an expression within both is written whole.
_REPR_DEPTH = 200
_REPR_NODES = 4000


class Expr(_NODES.Node):
    """An ExprIR node. Build with the module's functions and Python operators. `Expr(op, type, args, value, index,
    owner)` is the node of that key, the same object while one lives (`_nodes.Node`)."""

    __slots__ = ()
    __array_priority__ = 1000  # numpy defers binary operators to Expr

    op: int
    type: int
    args: tuple[Expr, ...]
    value: float
    index: int

    def __setattr__(self, name, value):
        raise AttributeError("an Expr is immutable")

    def __delattr__(self, name):
        raise AttributeError("an Expr is immutable")

    def __repr__(self) -> str:
        # Bounded as a refusal's text is (_shown), more loosely: a graph that shares its
        # subexpressions is exponentially long written out whole, and a chain deeper than
        # the stack cannot be written by this recursion.
        return self._render(_REPR_DEPTH, [_REPR_NODES])

    def _render(self, depth: int | None, budget: list[int] | None) -> str:
        """The expression as text; when given, `depth` levels of it and `budget[0]`
        nodes in all, the rest as "…"."""
        if budget is not None:
            if budget[0] <= 0:
                return "…"
            budget[0] -= 1
        name = _OP_NAMES[self.op]
        if self.op == Op.Const:
            return repr(self.value)
        if self.op in (Op.Param, Op.LoopState):
            return f"{name}({self.index})"
        if self.op == Op.LoopIndex:
            return "loop_index"
        if self.op == Op.Time:
            return "time"
        if self.op == Op.Read:
            return f"read({self.owner!r})"
        if self.op == Op.Column and not self.args:
            return f"{self.owner!r}"
        if depth is not None and depth <= 0:
            return "…"
        sub = None if depth is None else depth - 1
        args = []
        for a in self.args:
            if budget is not None and budget[0] <= 0:
                args.append("…")
                break
            args.append(a._render(sub, budget))
        if self.op == Op.Sampled:
            return f"sampled({self.owner!r}, {args[0] if args else '…'}, {self.index})"
        if self.op == Op.Column:
            return f"{self.owner!r} at {args[0] if args else '…'}"
        if self.op == Op.Field:
            return f"{self.owner!r} at ({', '.join(args)})"
        if self.op == Op.ScaleColor:
            return f"{self.owner!r} of {args[0] if args else '…'}"
        if self.op == Op.Random:
            return f"random({self.index}, {', '.join(args)})"
        if self.op == Op.Loop:
            m = min(len(self.args) // 2, len(args))
            return f"Loop({self.index}, init=({', '.join(args[:m])}), update=({', '.join(args[m:])}))"
        if self.op == Op.LoopResult:
            return f"LoopResult({args[0] if args else '…'}, {self.index})"
        return f"{name}({', '.join(args)})"

    def _shown(self) -> str:
        """The expression as a refusal shows it: bounded, so a deep or widely shared
        graph still gets its diagnostic."""
        text = self._render(6, [60])
        return text if len(text) <= 300 else text[:299] + "…"

    # -- the escape rule -------------------------------------------------
    def _concrete(self, what: str, hint: str = "") -> float:
        if self.has_time:  # a Read leaf sets has_time
            file, line = call_site()
            for code, (applies, reads, reactive) in _ESCAPES.items():
                if applies(self):
                    raise DiagnosticError(code, f"{what} of a value that {reads} ({self._shown()}): {reactive}.{hint}",
                                          file, line)
            reactive = _REACTIVE_FORMS.get(what, _REACTIVE_GENERIC)
            raise DiagnosticError("TIME_VARYING_READ",
                                  f"{what} of a value that varies with time ({self._shown()}): {reactive}.{hint}",
                                  file, line)
        if self.has_param:
            raise TypeError(f"{what} of an expression of a domain parameter ({self._shown()}): "
                            f"it has no single value.{hint}")
        if self.has_loop:
            raise TypeError(f"{what} of an expression of a loop variable: it differs per iteration "
                            f"(use where() instead of a Python if).{hint}")
        return _evaluate(self)

    def __float__(self) -> float:
        return float(self._concrete("float()"))

    def __int__(self) -> int:
        return int(self._concrete("int()"))

    def __index__(self) -> int:
        v = self._concrete("an integer use")
        if v != int(v):
            raise TypeError(f"{v} is not an integer")
        return int(v)

    def __bool__(self) -> bool:
        return bool(self._concrete("bool()"))

    def __format__(self, spec: str) -> str:
        # f"{e}" is format(e, ""): it formats the value, as for a float.
        v = self._concrete("format()", " (`{e!r}` or `{e!s}` prints the expression itself)")
        return format(bool(v) if self.type == Type.Bool else float(v), spec)

    def __round__(self, ndigits=None):
        v = float(self._concrete("round()"))
        return round(v) if ndigits is None else round(v, ndigits)

    def __complex__(self) -> complex:
        return complex(float(self._concrete("complex()")))

    def __trunc__(self): return where(self < 0, ceil(self), floor(self))

    # -- arithmetic ----------------------------------------------------------
    # `+ - * / **`, negation, abs() and the comparisons are the node class's (`_nodes.Node`), which asks
    # `_operator` about operands that are neither expressions nor Python's numbers.
    def __floor__(self): return _unary(Op.Floor, self)
    def __ceil__(self): return _unary(Op.Ceil, self)
    def __mod__(self, o): return NotImplemented if _array(o) else mod(self, o)
    def __rmod__(self, o): return NotImplemented if _array(o) else mod(o, self)
    def __floordiv__(self, o): return NotImplemented if _array(o) else floor_divide(self, o)
    def __rfloordiv__(self, o): return NotImplemented if _array(o) else floor_divide(o, self)
    def __divmod__(self, o): return NotImplemented if _array(o) else (floor_divide(self, o), mod(self, o))
    def __rdivmod__(self, o): return NotImplemented if _array(o) else (floor_divide(o, self), mod(o, self))
    def __invert__(self): return logical_not(self)
    def __and__(self, o): return NotImplemented if _array(o) else logical_and(self, o)
    def __rand__(self, o): return NotImplemented if _array(o) else logical_and(o, self)
    def __or__(self, o): return NotImplemented if _array(o) else logical_or(self, o)
    def __ror__(self, o): return NotImplemented if _array(o) else logical_or(o, self)

    # numpy calls these methods on object arrays (np.sin(array_of_exprs)).
    def sin(self): return _unary(Op.Sin, self)
    def cos(self): return _unary(Op.Cos, self)
    def tan(self): return _unary(Op.Tan, self)
    def arcsin(self): return _unary(Op.Asin, self)
    def arccos(self): return _unary(Op.Acos, self)
    def arctan(self): return _unary(Op.Atan, self)
    def sinh(self): return _unary(Op.Sinh, self)
    def cosh(self): return _unary(Op.Cosh, self)
    def tanh(self): return _unary(Op.Tanh, self)
    def exp(self): return _unary(Op.Exp, self)
    def log(self): return _unary(Op.Log, self)
    def sqrt(self): return _unary(Op.Sqrt, self)

    # -- numpy protocols -------------------------------------------------------
    def __array_ufunc__(self, ufunc, method, *inputs, **kwargs):
        # An array type with arithmetic of its own (the SDK's point of expressions) does it,
        # so `x * v` is what `v * x` is.
        if any(isinstance(x, np.ndarray) and type(x).__array_ufunc__ is not np.ndarray.__array_ufunc__
               for x in inputs):
            return NotImplemented
        fn = UFUNCS.get(ufunc)
        if fn is None or method != "__call__" or kwargs:
            raise TypeError(f"numpy.{ufunc.__name__} ({method}) has no ExprIR form; traced ufuncs: "
                            f"{', '.join(sorted(u.__name__ for u in UFUNCS))}")
        if any(isinstance(x, np.ndarray) and x.ndim > 0 for x in inputs):
            return np.vectorize(fn, otypes=[object] * ufunc.nout)(*inputs)
        # A numpy scalar on the left (`np.float64(1) == x`, `np.int64(2) < x`) arrives as a
        # 0-d array, lifted by lift()'s rule for one, so both operand orders agree.
        return fn(*(lift(x) if isinstance(x, np.ndarray) else x for x in inputs))

    def __array_function__(self, func, types, args, kwargs):
        fn = ARRAY_FUNCTIONS.get(func)
        if fn is None:
            raise TypeError(f"numpy.{func.__name__} has no ExprIR form; traced functions: "
                            f"{', '.join(sorted(f.__name__ for f in ARRAY_FUNCTIONS))}")
        return fn(*args, **kwargs)


# What `==` and `!=` compare with an expression: lift()'s numbers. Anything else is
# Python's fallback.
_NUMBERS = (Expr, int, float, np.integer, np.floating, np.bool_)
_OP_NAMES = {v: k for k, v in vars(Op).items() if not k.startswith("_")}

# The sentence a conversion's refusal ends with, by conversion (set_reactive_form).
_CONVERSIONS = ("float()", "int()", "an integer use", "bool()", "format()", "round()", "complex()")
_REACTIVE_GENERIC = "keep it an expression (attach it to a property, or use where() for a choice)"
_REACTIVE_FORMS: dict[str, str] = {}

# Four nodes of Python's own, which no package holds: the timeline's compile writes each out in the
# engine's operations once the solve has said when everything plays (`timeline/moments.py`).
# - `AT` is its first operand as it is at the second, a time (`ago`). A third, a `DRAWN`, says which
#   layer's part reads it there.
# - `SINCE` is the scene's time less its owner's, a point of the timeline (`time(since=...)`).
# - `DRAWN` is the time at which its owner, a layer that keeps time of its own (`mobject/own_time.py`'s
#   `Keeper`), is drawn at its operand, a time around that: the layer itself (index 0, by `frames_held`),
#   or what it holds (index 1, by the other words), whose operand is the layer's time.
# - `STOPS` is the value at its first operand, a time, of the curve through the others, which it is at its owner's
#   moments (`timeline/through_stops.py`'s `Course`).
# All read the time, and their operands are operands like any other, so whatever looks for what an
# expression reads finds it.
STOPS, DRAWN, AT, SINCE = 252, 253, 254, 255
MOMENTS = STOPS, DRAWN, AT, SINCE
_OP_NAMES.update({STOPS: "stops", DRAWN: "drawn", AT: "at", SINCE: "since"})
_MOMENTS = {STOPS: "P.stops(...) at moments of the script", DRAWN: "where a layer with time of its own is drawn", AT: "ago(...)", SINCE: "time(since=...)"}
moments_made = False  # whether this process made one: a compile looks for them only then


def set_reactive_form(what: str, text: str) -> None:
    """The sentence the core's refusal of conversion `what` (one of `_CONVERSIONS`:
    "float()", "format()", "round()"...) ends with: the reactive form a layer above
    the core offers for it (the SDK's own classes, which the core cannot name).
    Without one, the refusal ends with a generic sentence. Setting it again replaces it."""
    if what not in _CONVERSIONS:
        raise ValueError(f"{what!r} is not a conversion the escape rule refuses ({', '.join(_CONVERSIONS)})")
    _REACTIVE_FORMS[what] = str(text)


# Registered escape cases by code, in registration order (add_escape_case).
_ESCAPES: dict[str, tuple[Callable[[Expr], bool], str, str]] = {}


def add_escape_case(code: str, applies: Callable[[Expr], bool], reads: str, reactive: str) -> None:
    """Give the escape rule's refusal a more specific code: a concrete read (`float()`,
    `bool()`, `format()`...) of an expression for which `applies(e)` is true raises
    `DiagnosticError(code, "<what> of a value that <reads> (<e>): <reactive>.")`.

    Cases are checked in registration order, before the core's own, and only when
    the core refuses anyway (the expression has a Time or Read leaf): a
    constant is never refused, and its read never calls `applies`. `applies` runs
    inside `float()` and the like, so it neither raises nor reads a concrete value
    (walk the expression with `leaves()`). Registering a code again replaces its case
    in place. `code` must be in the diagnostics registry."""
    from palladion.ir.diagnostics import registry
    if code not in registry():
        raise ValueError(f"{code!r} is not in the diagnostics registry (cpp/ir/diagnostics/)")
    if not callable(applies):
        raise TypeError(f"applies is a function of an Expr, not {type(applies).__name__}")
    _ESCAPES[code] = (applies, str(reads), str(reactive))


def leaves(*roots: Expr):
    """The leaves `roots` read (nodes without arguments: time, params, reads,
    loop variables, constants), each distinct leaf once, in order of first
    appearance. An expression is a shared graph: walking it as a tree is exponential
    on repeated subexpressions."""
    seen, stack = set(), [lift(e) for e in reversed(roots)]
    while stack:
        x = stack.pop()
        if id(x) in seen:
            continue
        seen.add(id(x))
        if not x.args:
            yield x
        stack.extend(reversed(x.args))

def _lift(v) -> Expr:
    """`lift(v)` where `v` is neither an Expr nor a Python number."""
    if isinstance(v, np.ndarray) and v.ndim == 0:
        dtype, seen = v.dtype, set()
        while isinstance(v, np.ndarray) and v.ndim == 0 and id(v) not in seen:  # an object array may hold itself
            seen.add(id(v))
            v = v.item()
        try:
            if isinstance(v, np.ndarray):
                raise TypeError
            return lift(v)
        except TypeError:
            raise TypeError(f"a 0-d {dtype} array holding {type(v).__name__} is not a number or an Expr") from None
        except OverflowError as e:
            raise OverflowError(f"a 0-d {dtype} array holding {type(v).__name__}: {e}") from None
    if isinstance(v, (bool, np.bool_)):
        return const(bool(v))
    if isinstance(v, (int, float, np.integer, np.floating)):
        return const(float(v))
    if (refuses := getattr(type(v), "_no_number", None)) is not None:  # it says what is meant
        refuses(v)
    if isinstance(getattr(v, "value", None), Expr):
        raise TypeError(f"{type(v).__name__} is not a number or an Expr; what it stands at is one: with `x = P.ValueTracker(0)`, write `x.value`")
    raise TypeError(f"{type(v).__name__} is not a number or an Expr; a function is traced with trace() or "
                    "sampled at build time, never stored")


def _operator(op: int, a, b):
    """`a <op> b`, one of them an Expr and the other neither that nor a Python number. An array operand of dimension
    above 0 is numpy's: NotImplemented hands `x * RIGHT` to the array's reflected operator, which broadcasts
    through __array_ufunc__ as `RIGHT * x` does (where numpy has no traced ufunc, as for `&`, its refusal is
    __array_ufunc__'s). `==` with anything but a number is Python's fallback."""
    if op == Op.Eq:
        return _compare(op, a, b) if isinstance(b, _NUMBERS) else NotImplemented
    if _array(a) or _array(b):
        return NotImplemented
    return (_compare if op in (Op.Lt, Op.Le) else _binary)(op, a, b)


_NODES.setup(Expr, Op, Type, _lift, _operator)
const, lift, _f64, _bool = _NODES.const, _NODES.lift, _NODES.f64, _NODES.boolean
_unary, _binary, _compare = _NODES.unary, _NODES.binary, _NODES.compare
pairwise, folded, reads_in, packed = _NODES.pairwise, _NODES.folded, _NODES.reads_in, _NODES.packed  # whole lists (`_nodes`)


def holds(e, *ops) -> bool:
    """Whether `e` or an operand of it, at any depth, is one of `ops`."""
    seen, stack = set(), [e]
    while stack:
        x = stack.pop()
        if id(x) not in seen:
            seen.add(id(x))
            if x.op in ops:
                return True
            stack.extend(x.args)
    return False


def time(since=None) -> Expr:
    """Absolute scene time in seconds (FD6: the only way it enters an expression).

    `time(since=action)`: the seconds since `action`, an item of the timeline, starts, below 0
    until it does. It follows the action wherever the timeline or its narration puts it. `since`
    is also a point of the timeline (`action.end`, a cue, `action.start + 1`), or seconds from
    the scene's start: `P.Dot([X.maximum(X.time(since=go), 0) * speed, 0, 0])` leaves with `go`.
    What is taken before the timeline is known (a number's first digits) has it 0, as `since` begins."""
    if since is None:
        return Expr(Op.Time, Type.F64)
    global moments_made
    from palladion.timeline.moments import point_of

    point = point_of(since)
    if isinstance(point, float):
        return time() - point
    moments_made = True
    return Expr(SINCE, Type.F64, (time(),), 0.0, 0, point)


def ago(value, seconds):
    """What `value` was `seconds` before: an expression of the value a moment ago, at each
    instant. `value` is what an expression or a point is (`tracker.value`,
    `dot.live.get_center()`), or a tuple, list or array of such; `seconds` a number or an
    expression, so a delay can grow with a distance, along a curve too:

        P.ParametricFunction(lambda x: (x, X.sin(X.ago(angle.value, x / speed)), 0), ...)

    Before the scene's start a value is what it starts as. Refused where the scene is built, by
    name, when what moves the value is not known in closed form (an updater, a spring, a warp)."""
    if isinstance(value, np.ndarray):
        out = np.empty(value.shape, dtype=object)
        for i, v in np.ndenumerate(value):
            out[i] = ago(v, seconds)
        return out.view(type(value)) if value.ndim else out.item()
    if isinstance(value, (tuple, list)):
        return type(value)(ago(v, seconds) for v in value)
    if not isinstance(value, Expr) and hasattr(value, "imag") and hasattr(value, "conjugate") \
            and not isinstance(value, (int, float, complex, np.number)):
        return type(value)(ago(value.real, seconds), ago(value.imag, seconds))
    global moments_made
    from palladion.timeline.moments import guard

    guard(value)
    value, delay = lift(value), _f64(seconds)
    if not value.has_time or delay.op == Op.Const and delay.value == 0:
        return value
    if delay.op == Op.Const and not math.isfinite(delay.value):
        raise ValueError(f"ago: a finite number of seconds, not {delay.value}")
    moments_made = True
    return Expr(AT, value.type, (value, time() - delay), 0.0, 0, call_site())


def param(i: int = 0) -> Expr:
    """Domain parameter `i`: its meaning is the consuming field's."""
    return Expr(Op.Param, Type.F64, (), 0.0, int(i))


def read(target) -> Expr:
    """A Read leaf of `target`, a hashable description of what it reads (the core's
    `ReadTarget`), which the emitter writes into Composition.reads."""
    return Expr(Op.Read, Type.F64, (), 0.0, 0, target)


#: What samples are between two of them, stated on the samples (common.fbs SamplesBetween), by the name that a table and a
#: grid's column have it by.
BETWEEN = {"straight": 0, "curve": 1, "nearest": 2}


def sampled_function_bytes(domain_min: float, domain_max: float, values, between: str = "straight") -> bytes:
    """A SampledFunction resource's bytes: `values` of shape (count,) or (count, dims),
    float64, sample-major, and what they are `between` two of them. The one builder of that resource (a SampledCurve's and a
    SampledTable's), so equal samples are one resource whatever wrote them."""
    from palladion.ir import schema_fb as fb
    from palladion.ir.builder import builder

    vals = np.asarray(values, dtype=np.float64)
    vals = vals.reshape(vals.shape[0], -1)
    flat = np.ascontiguousarray(vals.reshape(-1), dtype="<f8")
    rb = builder(1024 + flat.nbytes)
    rb.ForceDefaults(True)
    vec = rb.CreateNumpyVector(flat)
    fb.SampledFunctionStart(rb)
    fb.SampledFunctionAddDomainMin(rb, float(domain_min))
    fb.SampledFunctionAddDomainMax(rb, float(domain_max))
    fb.SampledFunctionAddDims(rb, vals.shape[1])
    fb.SampledFunctionAddValues(rb, vec)
    if between != "straight":
        fb.SampledFunctionAddBetween(rb, BETWEEN[between])
    rb.Finish(fb.SampledFunctionEnd(rb))
    return bytes(rb.Output())


def _refuse_grid(first, last, axes: int):
    """Refuses a table over more than one axis, whose numbers are a `Field`'s."""
    names = "xyz"[:min(axes, 3)]
    ends = [np.resize(np.asarray(v, dtype=float).reshape(-1), len(names)) for v in (first, last)]
    raise TypeError(
        f"a SampledTable runs along one axis, `SampledTable(first, last, values)`, and this one has {axes}: numbers on a grid are a "
        f"P.Field, `P.Field(values, {', '.join(f'{n}=({a:g}, {b:g})' for n, a, b in zip(names, *ends, strict=True))})`, its axes in the "
        f"order the array has them, read as `field({', '.join(names)})`")


class SampledTable:
    """A sampled function (C3 B2): `count` >= 2 uniform samples of `dims` components
    over [domain_min, domain_max], both ends included. Immutable; its identity is its
    content: equal and hashed by the digest of `resource_bytes()`, the exact buffer the
    package stores, so equal tables are one node and one resource.

    Between two samples it is a curve that goes through both: what is read, a place, a number, a
    surface along `u` and `v` with its light, is as smooth as what the samples are taken from, and
    what stands still or jumps in the numbers does so between them (a cut in a table by the frame, a
    switch from 0 to 1, numbers held for several samples). One hold can't be told from a round top:
    two equal samples with a step up before and down after them (0 0 1 1 0 0), where it goes 1/8 of the
    step past them. Numbers rounded to whole ones are terraces: smooth them, or give more digits.
    `corners=True` says that the samples are folds (a strip bent at each, a sum paid in steps): straight
    from one to the next, and never past them. `smooth=False` is a class: the nearest sample's value. It
    belongs to the table, and whoever reads it gets the same.

    `source=` says where the samples are from, a name or a `P.Source`, and `unit=` what they are in ("ppm"): the storyboard
    lists both (`palladion/claims.py`), and nothing drawn depends on them.

    Read with `sampled(table, x, component)`."""

    __slots__ = ("domain_min", "domain_max", "dims", "between", "_values", "_bytes", "_digest", "_slopes")

    def __init__(self, domain_min: float, domain_max: float, values, *, corners: bool = False, smooth: bool = True, source=None,
                 unit=None) -> None:
        if corners and not smooth:
            raise ValueError("SampledTable(corners=True, smooth=False): between two samples it is straight, `corners=True`, or the nearest "
                             "one's value, `smooth=False`: say one of the two")
        between = "straight" if corners else "curve" if smooth else "nearest"
        if (axes := max(np.size(domain_min), np.size(domain_max))) > 1 or np.ndim(values) > 2:
            _refuse_grid(domain_min, domain_max, axes if axes > 1 else np.ndim(values))
        lo, hi = float(domain_min), float(domain_max)
        vals = np.asarray(values, dtype=np.float64)
        if vals.ndim == 1:
            vals = vals.reshape(-1, 1)
        if vals.ndim != 2 or vals.shape[0] < 2 or vals.shape[1] < 1:
            raise ValueError(f"a sampled function has at least 2 samples of at least 1 component, not shape {vals.shape}")
        if not (lo < hi and math.isfinite(hi - lo)):
            raise ValueError(f"a sampled function's domain is finite with its minimum below its maximum and a finite "
                             f"width, not [{lo}, {hi}]")
        with np.errstate(over="ignore", invalid="ignore"):
            if not math.isfinite(vals.max() - vals.min()):  # else no two samples are further apart, and none is no number
                if not np.isfinite(vals).all():
                    raise ValueError("a sampled function's samples are finite")
                if not np.isfinite(np.diff(vals, axis=0)).all():
                    raise ValueError("a sampled function's neighbouring samples have a finite difference")
        data = sampled_function_bytes(lo, hi, vals, between)
        # Read where the package's bytes hold them, which no one can make writable: written first, they are the last there.
        vals = np.frombuffer(data, "<f8", offset=len(data) - vals.nbytes).reshape(vals.shape)
        for name, v in (("domain_min", lo), ("domain_max", hi), ("dims", vals.shape[1]), ("between", between), ("_values", vals),
                        ("_bytes", data), ("_digest", hashlib.sha256(data).digest()), ("_slopes", None)):
            object.__setattr__(self, name, v)
        if source is not None or unit is not None:
            from palladion import claims

            claims.keep(self, claims.stated("SampledTable(...)", source, unit))

    def __setattr__(self, name, value):
        raise AttributeError("a SampledTable is immutable")

    @property
    def values(self) -> np.ndarray:
        """The samples, (count, dims), read-only: a fresh view, so nothing done to it
        reaches what the table evaluates."""
        return self._values.view()

    def slopes(self) -> np.ndarray:
        """Of a curve the slope at each sample, by the distance from one to the next, read-only."""
        if self._slopes is None:
            slopes = curves.slopes(curves.with_none_past(self._values, 0), 0)
            slopes.flags.writeable = False
            object.__setattr__(self, "_slopes", slopes)
        return self._slopes

    def resource_bytes(self) -> bytes:
        return self._bytes

    def __eq__(self, other) -> bool:
        return isinstance(other, SampledTable) and self._digest == other._digest

    def __hash__(self) -> int:
        return hash(self._digest)

    def __repr__(self) -> str:
        return (f"SampledTable([{self.domain_min}, {self.domain_max}], {self.values.shape[0]} x {self.dims}, "
                f"{self._digest.hex()[:12]})")


def lookup(domain_min: float, domain_max: float, values) -> SampledTable:
    """A table that the SDK makes for itself (what lies where, sums, a way's lengths, a motion worked out before): straight
    between its samples, so that nothing read of it lies past them, and what an author gave no samples of has no curve."""
    return SampledTable(domain_min, domain_max, values, corners=True)


def sampled(table: SampledTable, x, component: int = 0) -> Expr:
    """Component `component` of `table` at `x`: between two samples what the table says (a curve
    through them, straight with `corners`, or the nearest), held at the
    nearest end outside the domain, NaN at a NaN or infinite `x` (ExprIR's Sampled).
    A sample comes back exactly only at the domain's two ends: at an interior sample's
    own argument the rounded position may fall just below it, giving the left segment
    at a fraction just under 1, so a caller that needs the sample itself reads the
    table, not this. Its binding
    time is `x`'s. A parametric surface may read it anywhere: at one place for the whole
    surface (a moment, a tracker's value) or along `u` and `v`, where the light follows the
    table as it is read."""
    if not isinstance(table, SampledTable):
        raise TypeError(f"sampled() reads a SampledTable, not {type(table).__name__}")
    try:
        c = operator.index(component) if not isinstance(component, bool) else -1
    except TypeError:
        c = -1
    if not 0 <= c < table.dims:
        raise ValueError(f"component {component!r} of a sampled function of {table.dims}")
    return Expr(Op.Sampled, Type.F64, (_f64(x),), 0.0, c, table)


def eq(a, b) -> Expr: return _compare(Op.Eq, a, b)
def logical_not(a) -> Expr: return Expr(Op.Not, Type.Bool, (_bool(a),))
def logical_and(a, b) -> Expr: return Expr(Op.And, Type.Bool, (_bool(a), _bool(b)))
def logical_or(a, b) -> Expr: return Expr(Op.Or, Type.Bool, (_bool(a), _bool(b)))
def sin(a) -> Expr: return _unary(Op.Sin, a)
def cos(a) -> Expr: return _unary(Op.Cos, a)
def tan(a) -> Expr: return _unary(Op.Tan, a)
def arcsin(a) -> Expr: return _unary(Op.Asin, a)
def arccos(a) -> Expr: return _unary(Op.Acos, a)
def arctan(a) -> Expr: return _unary(Op.Atan, a)
def arctan2(y, x) -> Expr: return _binary(Op.Atan2, y, x)
def sinh(a) -> Expr: return _unary(Op.Sinh, a)
def cosh(a) -> Expr: return _unary(Op.Cosh, a)
def tanh(a) -> Expr: return _unary(Op.Tanh, a)
def exp(a) -> Expr: return _unary(Op.Exp, a)
def log(a) -> Expr: return _unary(Op.Log, a)
def sqrt(a) -> Expr: return _unary(Op.Sqrt, a)
def floor(a) -> Expr: return _unary(Op.Floor, a)
def ceil(a) -> Expr: return _unary(Op.Ceil, a)
def minimum(a, b) -> Expr: return _binary(Op.Min, a, b)
def maximum(a, b) -> Expr: return _binary(Op.Max, a, b)


def mod(a, b) -> Expr:
    """`a % b` as Python computes it on floats, which is NumPy's np.mod: the result has
    the sign of `b` (ExprIR's Mod): fmod, exact where a and b share a sign, plus b rounded
    once where they differ (-1e-20 % 1.0 is 1.0). A zero divisor gives NaN, as
    NumPy's does: `float(c % 0.0)` of a constant is NaN where Python's float raises
    ZeroDivisionError, a deliberate difference (the renderer has no exception to raise)."""
    return _binary(Op.Mod, a, b)


def floor_divide(a, b) -> Expr:
    """`a // b` as Python computes it on floats (CPython's float_floor_div, NumPy's
    npy_divmod), built from Mod and existing ops so a constant gives Python's answer bit
    for bit (`1.0 // 0.1` is 9.0, where floor(1.0 / 0.1) is 10.0). A zero divisor gives
    a / b (+-inf, or NaN), as NumPy's does, where Python's float raises
    ZeroDivisionError; a NaN result's sign bit is not specified.

    Where |a / b| < 2^49 and b is finite, Python's answer is the floor Q of the real
    quotient (its roundings stay below half a unit there), a zero signed as a / b: Q is
    floor(a / b), less 1 where a / b rounded up to that integer (then fmod is nonzero and
    the remainder is more than half a period from zero). That form keeps an enclosure
    exact between multiples, so a plot of `x // 3` has its steps. Elsewhere it is
    CPython's own steps: the quotient (a - fmod(a, b)) / b, less 1 where fmod's sign is
    not b's, snapped to the nearest integer (halves down)."""
    a, b = _f64(a), _f64(b)
    q = a / b
    signed_zero = where(1.0 / q < 0, -0.0, 0.0)  # copysign(0, a / b): 1 / q has q's sign
    # Near: the floor of the real quotient.
    q0 = floor(q)
    m = mod(a, b)
    rounded_up = logical_and(eq(q, q0), abs(b) < 2.0 * abs(m))
    near = where(rounded_up, q0 - 1.0, q0)
    near = where(eq(near, 0.0), signed_zero, near)
    # Far: CPython's float_floor_div.
    f = mod(abs(a), abs(b))  # fmod(|a|, |b|): Mod with no sign step
    fm = where(a < 0, -f, f)  # fmod(a, b), exact (its zero's sign is not read)
    step = logical_and(logical_not(eq(fm, 0.0)), where(b < 0, logical_not(fm < 0), fm < 0))
    div = (a - fm) / b
    div = where(step, div - 1.0, div)
    fl = floor(div)
    snapped = where(0.5 < div - fl, fl + 1.0, fl)
    far = where(eq(b, 0.0), q, where(eq(div, 0.0), signed_zero, snapped))
    # 0 b is 0 exactly where b is finite, NaN where not: no infinite constant (f32's error
    # bound would have none, and the expression with it), and one occurrence of b, so an
    # enclosure decides it (b - b over a box would hold nonzero values).
    return where(logical_and(abs(q) < 2.0 ** 49, eq(0.0 * b, 0.0)), near, far)


def where(cond, if_true, if_false):
    """`if_true` where `cond` holds, else `if_false` (ExprIR's Select). Of two colours, the colour
    that follows the choice."""
    if isinstance(if_true, (str, tuple)) and isinstance(if_false, (str, tuple)):
        from palladion.theme.colors import LiveColor, color

        return LiveColor(where(cond, t, f) for t, f in zip(color(if_true), color(if_false), strict=True))
    t, f = lift(if_true), lift(if_false)
    if t.type != f.type:
        raise TypeError("where(): both branches must have one type")
    return Expr(Op.Select, t.type, (_bool(cond), t, f))


select = where


def clip(a, a_min=None, a_max=None, *, min=None, max=None) -> Expr:
    """`a` held between `a_min` and `a_max` (`min=` and `max=` too), as np.clip; one left out holds nothing."""
    lo, hi = a_min if min is None else min, a_max if max is None else max
    a = _f64(a)
    if lo is not None:
        a = maximum(a, lo)
    return a if hi is None else minimum(a, hi)


def sign(a) -> Expr:
    """-1, 0 or 1 by the sign of `a`, as np.sign."""
    a = _f64(a)
    return where(a > 0, 1.0, where(a < 0, -1.0, a * 0.0 + 0.0))  # the last: 0, and NaN for a NaN


def smoothstep(*args, over=None) -> Expr:
    """From 0 to 1 as a value goes over a range, starting and ending at rest, and held beyond it, as in every shading
    language: `X.smoothstep(1, 3, distance)` is 0 within 1, and 1 from 3 away on; `X.smoothstep(3, 1, distance)` is the other
    way round. `X.smoothstep(a)` goes over 0 to 1, `X.smoothstep(a, over=(1, 3))` over the range named."""
    if len(args) not in (1, 3) or len(args) == 3 and over is not None:
        raise TypeError("smoothstep takes where it begins, where it ends and the value, `X.smoothstep(1, 3, distance)`; or the "
                        "value alone, which goes from 0 to 1 or over the range named, `X.smoothstep(distance, over=(1, 3))`")
    over = args[:2] if len(args) == 3 else (0, 1) if over is None else tuple(over)
    lo, hi = (_f64(v) for v in over)
    if lo is hi:
        raise ValueError(f"smoothstep goes over a range between two different values, not {over!r}")
    if len(args) == 3 and lo.op != Op.Const and hi.op == Op.Const and _f64(args[2]).op == Op.Const:  # as `clip` has it
        raise ValueError(f"the value stands last in smoothstep, `X.smoothstep({hi.value:g}, {_f64(args[2]).value:g}, value)`: here "
                         "it is a number, and where it begins is what changes")
    t = clip((_f64(args[-1]) - lo) / (hi - lo), 0.0, 1.0)
    return t * t * (3.0 - 2.0 * t)


def random(seed: int, *of) -> Expr:
    """A number of chance from 0 up to 1 for each whole number: `X.random(4, r.number)` is one a row, `X.random(4, i, j)` one a
    cell, `X.random(4, r.number, X.floor(P.time()))` a new one each second. It holds still, and is the same number wherever and
    whenever it is asked for: the very `random(4, 0, int3(i, j, 0))` of an author's shader. Another `seed`, a whole number,
    gives others. What is asked of is one to three whole numbers. A value that isn't whole counts as the whole number nearest to
    it, so floor what runs on: `X.random(4, X.floor(3 * P.time()))`; and one beyond 16 million is told from its neighbour by the
    processor alone, not by a copy's formula on the graphics card."""
    if isinstance(seed, (float, np.floating)) and float(seed).is_integer():
        seed = int(seed)
    if isinstance(seed, (bool, np.bool_)) or not isinstance(seed, (int, np.integer)) or not 0 <= seed < 1 << 32:
        raise ValueError(f"random(seed, ...): the seed is a whole number from 0 on, which is the same all over a film, not {seed!r}. "
                         "What changes comes after it: random(4, number)")
    if not 1 <= len(of) <= 3:
        raise ValueError(f"random({seed}, ...) is asked of one to three whole numbers, `random({seed}, r.number)` or "
                         f"`random({seed}, i, j)`, not of {len(of) or 'none'}")
    for v in of:
        if not isinstance(v, Expr) and not (isinstance(v, (int, np.integer)) or float(v).is_integer()):
            raise ValueError(f"random({seed}, {v!r}): it is asked of whole numbers. `X.floor(v)` makes one of a value that runs on")
    return Expr(Op.Random, Type.F64, tuple(map(_f64, of)), 0.0, int(seed))


def _random(seed: int, of) -> np.float64:
    """The engine's Random (cpp/eval expr_ops): PCG's three-dimensional hash of whole numbers."""
    if not all(np.isfinite(v) for v in of):
        return _f(math.nan)
    n = [int(np.floor(v)) + int(_f(v) - np.floor(v) >= 0.5) for v in of] + [0] * (3 - len(of))
    m = 0xFFFFFFFF
    a, b, c = ((x & m ^ with_) * 1664525 + 1013904223 & m for x, with_ in zip(n, (seed, 0, seed * 0x85EBCA6B & m)))
    a, b, c = a + b * c & m, b + c * a & m, c + a * b & m
    a, b, c = a ^ a >> 16, b ^ b >> 16, c ^ c >> 16
    return _f((a + b * c & m) >> 8) * _f(2.0**-24)


def _square(a): return _binary(Op.Mul, a, a)


UFUNCS: dict[np.ufunc, Callable] = {
    np.add: lambda a, b: _binary(Op.Add, a, b),
    np.subtract: lambda a, b: _binary(Op.Sub, a, b),
    np.multiply: lambda a, b: _binary(Op.Mul, a, b),
    np.true_divide: lambda a, b: _binary(Op.Div, a, b),
    np.power: lambda a, b: _binary(Op.Pow, a, b),
    np.negative: lambda a: _unary(Op.Neg, a),
    np.positive: lambda a: _f64(a),
    np.absolute: lambda a: _unary(Op.Abs, a),
    np.fabs: lambda a: _unary(Op.Abs, a),
    np.sin: sin, np.cos: cos, np.tan: tan, np.arcsin: arcsin, np.arccos: arccos, np.arctan: arctan,
    np.arctan2: arctan2, np.sinh: sinh, np.cosh: cosh, np.tanh: tanh, np.exp: exp, np.log: log,
    np.sqrt: sqrt, np.floor: floor, np.ceil: ceil, np.minimum: minimum, np.maximum: maximum,
    np.square: _square,
    np.remainder: mod,  # np.mod is np.remainder; np.fmod (C's sign) is not traced
    np.floor_divide: floor_divide,
    np.divmod: lambda a, b: (floor_divide(a, b), mod(a, b)),  # divmod(np.float64(5), x) dispatches here
    np.less: lambda a, b: _compare(Op.Lt, a, b),
    np.less_equal: lambda a, b: _compare(Op.Le, a, b),
    np.greater: lambda a, b: _compare(Op.Lt, b, a),
    np.greater_equal: lambda a, b: _compare(Op.Le, b, a),
    np.equal: eq,
    np.not_equal: lambda a, b: logical_not(eq(a, b)),
    np.logical_not: logical_not, np.logical_and: logical_and, np.logical_or: logical_or,
    np.sign: sign,
}

# Only what traces to the same result as NumPy. Left out until traced faithfully:
# np.select (broadcasting and mismatched lists), np.hypot (overflow and underflow of
# sqrt(x*x + y*y)), np.fmin/np.fmax (NaN rules differ from minimum/maximum).
ARRAY_FUNCTIONS: dict[Callable, Callable] = {
    np.where: where,
    np.clip: clip,
}


def __getattr__(name: str):
    """NumPy's other functions of a value by their names there (`X.abs`, `X.square`, `X.power`): the module
    has each one that works on a value, whichever way it is written."""
    f = getattr(np, name, None) if not name.startswith("_") else None
    try:
        return {**UFUNCS, **ARRAY_FUNCTIONS}[f]
    except (KeyError, TypeError):
        pass
    import difflib

    names = {n for n in np.__all__ if _known(getattr(np, n))} | {n for n in __all__ if n[0].islower()}
    near = difflib.get_close_matches(name, sorted(names), 3)
    why = f"NumPy's {name} has no form that follows a value" if callable(f) else f"palladion.expr has no {name!r}"
    raise AttributeError(why + (f"; near it: {', '.join(near)}" if near else ""), name=name, obj=sys.modules[__name__])


def _known(f) -> bool:
    try:
        return f in UFUNCS or f in ARRAY_FUNCTIONS
    except TypeError:
        return False


# -- bounded loops (C1 FD4) ---------------------------------------------------------

# The loops whose bodies are being traced, innermost last: per tracing context
# (thread or task), so independent traces that interleave keep their own.
_ACTIVE_LOOPS: contextvars.ContextVar[tuple[object, ...]] = contextvars.ContextVar("palladion_active_loops", default=())


def loop(count: int, init, body: Callable):
    """Runs `body(k, *state)` for k = 0, 1, ..., count - 1, starting from `init` (a
    value, or a tuple of values: the state), and returns the final state in the same
    shape. `k` is the iteration number as a number; the body returns the next state.

    The loop is one node of the graph whatever `count` is; a Python `for` over traced
    values unrolls instead. The body may read anything in scope, an enclosing loop's
    `k` and state included; it may not branch on `k` in Python (use `where()`).
    """
    if isinstance(count, bool) or not isinstance(count, (int, np.integer)) or not 0 <= count < 2 ** 24:
        raise ValueError(f"a loop's trip count is a constant integer in [0, 2^24), not {count!r}")
    single = not isinstance(init, (tuple, list))
    inits = [lift(v) for v in ((init,) if single else init)]
    if not inits:
        raise ValueError("a loop carries at least one state")
    token = object()
    k = Expr(Op.LoopIndex, Type.F64, owner=token)
    states = [Expr(Op.LoopState, v.type, (), 0.0, j, token) for j, v in enumerate(inits)]
    active = _ACTIVE_LOOPS.set(_ACTIVE_LOOPS.get() + (token,))
    try:
        out = body(k, *states)
    finally:
        _ACTIVE_LOOPS.reset(active)
    outs = tuple(out) if isinstance(out, (tuple, list)) else (out,)
    if len(outs) != len(inits):
        raise ValueError(f"the loop body returned {len(outs)} value(s) for a state of {len(inits)}")
    updates = [lift(u) for u in outs]
    for j, (i, u) in enumerate(zip(inits, updates)):
        if i.type != u.type:
            raise TypeError(f"state {j}: the body returns a {'boolean' if u.type == Type.Bool else 'number'} "
                            f"for a {'boolean' if i.type == Type.Bool else 'number'}")
    # A loop leaf always means the innermost loop, so an enclosing loop's k or state
    # read in the body is carried in as a state of this loop.
    outer = [x for x in _free_leaves(updates) if x.owner is not token]
    for x in outer:
        if not any(x.owner is t for t in _ACTIVE_LOOPS.get()):
            raise ValueError("a loop variable is used outside its loop")
    m = len(inits)
    mapping = {id(k): Expr(Op.LoopIndex, Type.F64)}
    for j, st in enumerate(states):
        mapping[id(st)] = Expr(Op.LoopState, st.type, (), 0.0, j)
    for i, x in enumerate(outer):
        mapping[id(x)] = Expr(Op.LoopState, x.type, (), 0.0, m + i)
    new_updates = _substitute(updates, mapping) + [mapping[id(x)] for x in outer]
    node = Expr(Op.Loop, Type.Tuple, tuple(inits + outer + new_updates), 0.0, int(count))
    results = tuple(Expr(Op.LoopResult, v.type, (node,), 0.0, j) for j, v in enumerate(inits))
    return results[0] if single else results


def summation(count: int, term: Callable) -> Expr:
    """`term(0) + term(1) + ... + term(count - 1)`, as one loop; `term` takes k."""
    return loop(count, 0.0, lambda k, s: s + term(k))


def _reach(e: Expr) -> tuple[Expr, ...]:
    """What a node's value reads in its own context: a loop's initial values only."""
    return e.args[:len(e.args) // 2] if e.op == Op.Loop else e.args


def _free_leaves(roots) -> list[Expr]:
    """The unbound loop leaves `roots` read, in order of first appearance."""
    out, seen, stack = [], set(), list(reversed(roots))
    while stack:
        e = stack.pop()
        if id(e) in seen or not e.has_loop:
            continue
        seen.add(id(e))
        if e.op in (Op.LoopIndex, Op.LoopState):
            out.append(e)
        stack.extend(reversed(_reach(e)))
    return out


def _substitute(roots, mapping: dict[int, Expr]) -> list[Expr]:
    """`roots` with the leaves in `mapping` replaced (iteratively: bodies can be deep)."""
    done: dict[int, Expr] = {}
    stack = [(r, False) for r in reversed(roots)]
    while stack:
        e, ready = stack.pop()
        if id(e) in done:
            continue
        if id(e) in mapping:
            done[id(e)] = mapping[id(e)]
        elif not e.has_loop:
            done[id(e)] = e
        elif not ready:
            stack.append((e, True))
            stack.extend((a, False) for a in _reach(e) if id(a) not in done)
        else:
            reach = _reach(e)
            args = tuple(done[id(a)] for a in reach) + e.args[len(reach):]
            same = all(a is b for a, b in zip(args, e.args, strict=True))
            done[id(e)] = e if same else Expr(e.op, e.type, args, e.value, e.index, e.owner)
    return [done[id(r)] for r in roots]


_LOOP_LEAVES = (Op.LoopIndex, Op.LoopState)
_KIND = {Type.F64: "number", Type.Bool: "boolean", Type.Tuple: "tuple"}


def _folded(e: Expr) -> Expr:
    """The number that `e` comes to where all it is made of are numbers, one operation; else `e`."""
    if e.has_time or e.has_param or e.has_loop or e.op in (Op.Loop, Op.LoopResult) or any(
            a.op != Op.Const for a in e.args):
        return e
    v = _evaluate(e)
    return lift(v if e.type == Type.F64 else bool(v)) if math.isfinite(v) else e


def replace_leaves(roots, leaf: Callable, known: dict | None = None, *, done: dict | None = None,
                   fold: bool = False, params: bool = False) -> tuple[Expr, ...]:
    """`roots` (expressions or numbers; a number is lifted) with their leaves replaced, as
    a tuple in the roots' order.

    `leaf(e)` is called once for each distinct leaf the roots read (what `leaves()`
    yields, loop bodies included), in `leaves()`'s order across the roots, and returns
    the leaf's replacement (an expression or a number) or None to keep it. Every
    replacement is made at once: a replacement is never itself walked, so a swap holds.
    It has its leaf's type (a number for a number, a boolean for a boolean), else
    TypeError. A loop's index and states belong to their loop: a replacement for one
    raises ValueError.

    Nodes are found and shared by identity (`is`), never by `==`, which builds a
    condition. The result is built through the intern table like any construction: it
    is the very object the same tree built by hand is, a root with nothing replaced comes
    back as itself, and a node reached along many paths is rebuilt once.

    A leaf inside a loop's body is replaced too, and a loop is rebuilt with its replaced
    body as it stands. A replacement that reads a loop variable (a loop's index or state)
    is refused with ValueError where the leaf it replaces is read inside a loop's body,
    which binds only its own variables: build that loop with the value instead (call the
    function that builds it inside the enclosing loop's body). Outside every loop body
    (a root, a loop's initial value) such a replacement is accepted only when its
    variables belong to loops whose bodies are being traced here, as `loop()` accepts
    them; else ValueError.

    `known`: whole expressions with what takes the place of each, by id, as they stand.

    `done`, a dictionary the caller keeps, carries what was worked out from one call to the next with the same `leaf`,
    which then has to answer the same each time: what the expressions of many calls share is rebuilt once.

    `fold`: what is left with constants alone is written as the number it comes to, each operation of its own, so what
    many read is worked out once. `params`: `leaf` replaces parameters alone, and what has none isn't walked."""
    roots = [lift(r) for r in roots]
    got: dict[int, Expr] = {}  # a replaced leaf's replacement
    if done is None:
        done = dict(known or {})  # each node's result, the same wherever it is read
    else:
        done.setdefault("roots", []).append(roots)  # by id, so each is to live as long as this
        done.update(known or {})
    loops: list[Expr] = []
    # One post-order walk over the whole graph, loop bodies included: leaves are met in
    # leaves()'s order, and each node is rebuilt once from its arguments' results.
    stack = [(r, False) for r in reversed(roots)]
    while stack:
        e, ready = stack.pop()
        if id(e) in done:
            continue
        if params and not e.has_param:
            done[id(e)] = e
        elif not e.args:
            r = leaf(e)
            if r is not None and r is not e:
                if e.op in _LOOP_LEAVES:
                    raise ValueError(f"replace_leaves(): {e!r} is a loop variable, which belongs to its loop and "
                                     "is not replaced")
                r = lift(r)
                if r.type != e.type:
                    raise TypeError(f"replace_leaves(): the replacement for {e._shown()} is a {_KIND[r.type]} "
                                    f"({r._shown()}) where the leaf is a {_KIND[e.type]}: a leaf is replaced by a "
                                    "value of its own type")
                got[id(e)] = r
            done[id(e)] = got.get(id(e), e)
        elif not ready:
            stack.append((e, True))
            stack.extend((a, False) for a in reversed(e.args) if id(a) not in done)
        else:
            if e.op == Op.Loop:
                loops.append(e)
            args = tuple(done[id(a)] for a in e.args)
            same = all(a is b for a, b in zip(args, e.args, strict=True))
            r = e if same else Expr(e.op, e.type, args, e.value, e.index, e.owner)
            done[id(e)] = _folded(r) if fold else r
    looped = {k for k, r in got.items() if r.has_loop}  # replacements that read a loop variable
    if looped:
        # Each loop variable the replacements read belongs to a loop being traced here; one
        # walk over all of them, so replacements that share a part walk it once.
        active = _ACTIVE_LOOPS.get()
        seen: set[int] = set()
        walk = [(got[k], got[k]) for k in looped]
        while walk:
            e, r = walk.pop()
            if id(e) in seen or not e.has_loop:
                continue
            seen.add(id(e))
            if e.op in _LOOP_LEAVES and not any(e.owner is t for t in active):
                raise ValueError(f"replace_leaves(): the replacement {r._shown()} reads a loop variable outside "
                                 "its loop: only a variable of a loop whose body is being traced here is read")
            walk.extend((a, r) for a in _reach(e))
        seen = set()
        stack = [u for e in loops for u in e.args[len(e.args) // 2:]]
        while stack:
            e = stack.pop()
            if id(e) in seen:
                continue
            seen.add(id(e))
            if id(e) in looped:
                raise ValueError(f"replace_leaves(): the replacement {got[id(e)]._shown()} for {e._shown()} reads "
                                 "a loop variable and lands in a loop's body, which binds only its own; build "
                                 "that loop with the value instead (call what builds it inside the enclosing "
                                 "loop's body)")
            stack.extend(e.args)
    return tuple(done[id(r)] for r in roots)


def substitute(roots, params) -> tuple[Expr, ...]:
    """`roots` (expressions or numbers) with domain parameter `i` replaced by `params[i]`
    (an expression or a number), as a tuple in the roots' order: `replace_leaves()`
    applied to the `Param` leaves, so all at once (`{0: param(1), 1: param(0)}` swaps),
    found by identity, interned (a substituted tree is the tree built by hand; an
    untouched root is itself), and into loop bodies. A value that reads a loop variable
    is refused with ValueError where the parameter is read inside a loop's body, and
    where no loop being traced here owns the variable.

    `params` is keyed by a parameter's index, an int (`param(i)` is keyed by `i`); an
    expression as a key raises TypeError. A parameter is a number: a boolean value raises
    TypeError. A parameter not in `params` stays, and an index no root reads is no error."""
    by_index: dict[int, Expr] = {}
    for i, v in params.items():
        if isinstance(i, (bool, np.bool_)) or not isinstance(i, (int, np.integer)):
            what = f"an expression ({i._shown()})" if isinstance(i, Expr) else f"a {type(i).__name__}"
            raise TypeError(f"substitute(): a parameter is keyed by its index, an int (param(i) by i), not {what}")
        v = lift(v)
        if v.type != Type.F64:
            raise TypeError(f"substitute(): param({int(i)}) is a number; its value {v._shown()} is a boolean")
        by_index[int(i)] = v
    return replace_leaves(roots, lambda e: by_index.get(e.index) if e.op == Op.Param else None, params=True)


def trace(fn: Callable, arity: int = 1, *, first=None) -> tuple[Expr, ...]:
    """Calls `fn(param(0), ..., param(arity - 1))` and returns its outputs as Exprs
    (one per component; a number becomes a constant); `first`, when given, is passed
    in param(0)'s place. A function that cannot be traced raises here; sample it at
    build time instead."""
    out = fn(*(param(i) if i or first is None else first for i in range(arity)))
    if isinstance(out, (tuple, list, np.ndarray)):
        return tuple(lift(o) for o in out)
    return (lift(out),)


# -- constant evaluation, for float() of a constant -----------------------------
# The operation table's value rules (cpp/eval/src/expr_ops.cpp) in NumPy float64:
# IEEE arithmetic, C's libm, NaN-propagating minimum and maximum. A test checks
# them against the C++ evaluator (cpp/eval/tests/py).

_f = np.float64


# The table's Min and Max (cpp/eval expr_ops): NaN propagates and -0 is below +0.
# np.minimum itself is host-dependent on signed zeros (x86 returns the second operand
# of an equal pair), so a constant would read differently on different hosts.
def _min(a, b):
    a, b = _f(a), _f(b)
    if np.isnan(a) or np.isnan(b):
        return a if np.isnan(a) else b
    return a if a < b or (a == b and np.signbit(a)) else b


def _max(a, b):
    a, b = _f(a), _f(b)
    if np.isnan(a) or np.isnan(b):
        return a if np.isnan(a) else b
    return a if a > b or (a == b and not np.signbit(a)) else b


# The table's Mod (cpp/eval expr_ops mod_natural): C's fmod, exact, then the sign of b.
def _mod(a, b):
    a, b = _f(a), _f(b)
    m = np.fmod(a, b)
    if m != 0:  # NaN included, as in C
        if (b < 0) != (m < 0):
            m = m + b
    else:
        m = np.copysign(_f(0.0), b)
    return m


def _libm() -> dict[int, Callable]:
    """The C library's functions, which the table's value rules call: NumPy's own
    vector paths differ from them in corners (x86 np.power gives NaN for (-inf, 0.5)
    on long arrays, libm +inf) and by ulps, and a constant read here must be the
    value the renderer computes."""
    import ctypes
    import ctypes.util

    lib = ctypes.CDLL(ctypes.util.find_library("m"))
    out = {}
    for op, name, arity in [(Op.Pow, "pow", 2), (Op.Sin, "sin", 1), (Op.Cos, "cos", 1), (Op.Tan, "tan", 1),
                            (Op.Asin, "asin", 1), (Op.Acos, "acos", 1), (Op.Atan, "atan", 1),
                            (Op.Atan2, "atan2", 2), (Op.Sinh, "sinh", 1), (Op.Cosh, "cosh", 1),
                            (Op.Tanh, "tanh", 1), (Op.Exp, "exp", 1), (Op.Log, "log", 1)]:
        fn = getattr(lib, name)
        fn.restype, fn.argtypes = ctypes.c_double, [ctypes.c_double] * arity
        out[op] = (lambda f: lambda *a: _f(f(*map(float, a))))(fn)
    return out


class _EvalRules(dict):
    """The value rules by op. The C library's (_libm) are bound at the first op that needs one,
    so importing the package loads no ctypes: under a lock, so a second thread's lookup waits for
    them, and published whole before they count as bound, so a failed binding is tried again."""

    import threading  # in the class, so the package's namespace is unchanged

    bound = False
    _lock = threading.Lock()
    del threading

    def __missing__(self, op):
        with self._lock:
            if not self.bound:
                self.update(_libm())
                self.bound = True
        if op in self:
            return dict.__getitem__(self, op)
        raise KeyError(op)


_EVAL = _EvalRules({
    Op.Add: lambda a, b: _f(a) + _f(b), Op.Sub: lambda a, b: _f(a) - _f(b), Op.Mul: lambda a, b: _f(a) * _f(b),
    Op.Div: lambda a, b: np.true_divide(_f(a), _f(b)), Op.Neg: lambda a: -_f(a),
    Op.Sqrt: np.sqrt, Op.Abs: np.fabs, Op.Floor: np.floor, Op.Ceil: np.ceil, Op.Min: _min, Op.Max: _max,
    Op.Lt: lambda a, b: _f(a < b), Op.Le: lambda a, b: _f(a <= b), Op.Eq: lambda a, b: _f(a == b),
    Op.Not: lambda a: _f(a == 0), Op.And: lambda a, b: _f(a != 0 and b != 0),
    Op.Or: lambda a, b: _f(a != 0 or b != 0), Op.Mod: _mod,
    # Before the timeline is solved, at the values a scene starts with: a value was what it starts as,
    # and what `since` names begins.
    AT: lambda v, *when: v, SINCE: lambda now: now, DRAWN: lambda now: now,
})


def _sampled_value(t: SampledTable, c: int, x) -> np.float64:
    """The engine's Sampled value rule (cpp/eval expr_ops sampled_value), op for op."""
    x = _f(x)
    if not np.isfinite(x):
        return _f(math.nan)
    v = t._values
    n = v.shape[0]
    lo, hi = _f(t.domain_min), _f(t.domain_max)
    if x <= lo:
        return v[0, c]
    if x >= hi:
        return v[n - 1, c]
    n1 = _f(n - 1)
    s = (x - lo) / (hi - lo) * n1
    fi = min(np.floor(s), n1 - _f(1))
    f = s - fi
    i = int(fi)
    a, b = v[i, c], v[i + 1, c]
    if t.between == "nearest":
        return a if f < 0.5 else b
    if t.between == "curve" and f == 1:
        return b
    if t.between == "curve":
        slopes = t.slopes()
        return curves.curve(a, b, slopes[i, c], slopes[i + 1, c], f)
    r = a + f * (b - a)
    return min(max(r, min(a, b)), max(a, b))


def sampled_values(t: SampledTable, c: int, x) -> np.ndarray:
    """`_sampled_value` at each of the numbers `x`."""
    x = np.asarray(x, np.float64)
    v, last = t._values[:, c], np.float64(len(t._values) - 1)
    lo, hi = np.float64(t.domain_min), np.float64(t.domain_max)
    inside = (x > lo) & (x < hi)
    s = (np.where(inside, x, lo) - lo) / (hi - lo) * last
    whole = np.minimum(np.floor(s), last - 1)
    i, f = whole.astype(np.int64), s - whole
    a, b = v[i], v[i + 1]
    if t.between == "nearest":
        r = np.where(f < 0.5, a, b)
    elif t.between == "curve":
        slopes = t.slopes()[:, c]
        r = np.where(f == 1, b, curves.curve(a, b, slopes[i], slopes[i + 1], f))
    else:
        r, least, most = a + f * (b - a), np.where(b < a, b, a), np.where(b > a, b, a)
        r = np.where(least > r, least, r)
        r = np.where(most < r, most, r)
    return np.where(inside, r, np.where(np.isfinite(x), np.where(x <= lo, v[0], v[-1]), np.nan))


def _evaluate(e: Expr) -> float:
    """The value of an expression with no free variable (time, inputs, parameters
    and loop leaves bound inside their loops only)."""
    got = _NODES.evaluated([e], _Shared())
    if got is None:  # it reads something: the rules say what is missing
        with np.errstate(all="ignore"):
            return float(_Eval().value(e, None))
    return got[0]


def _numbers(values: list) -> list[float] | None:
    """`float(v)` of each of `values`, numbers and expressions, all at once; None where one is an expression that varies
    or is no number a float holds exactly."""
    return _NODES.evaluated(values, _Shared())


class _Eval:
    def __init__(self) -> None:
        self.memo: dict[int, np.float64] = {}  # nodes that read no loop leaf

    def value(self, e: Expr, frame) -> np.float64:
        """`frame` is (k, states, memo) inside a loop's iteration, else None."""
        free = e.has_loop
        memo = frame[2] if free else self.memo
        v = memo.get(id(e))
        if v is not None:
            return v
        if e.op == Op.Const:
            v = _f(e.value)
        elif e.op == Op.LoopIndex:
            v = _f(frame[0])
        elif e.op == Op.LoopState:
            v = frame[1][e.index]
        elif e.op == Op.Select:
            c = self.value(e.args[0], frame)
            v = self.value(e.args[1], frame) if c != 0 else self.value(e.args[2], frame)
        elif e.op == Op.LoopResult:
            v = self.loop(e.args[0], frame)[e.index]
        elif e.op == Op.Random:
            v = _random(e.index, [self.value(a, frame) for a in e.args])
        elif e.op in (Op.Field, Op.ScaleColor):
            v = _f(e.owner.table.worked_out(e.owner, [self.value(a, frame) for a in e.args]))
        elif e.op == Op.Sampled:
            v = _sampled_value(e.owner, e.index, self.value(e.args[0], frame))
        elif e.op == STOPS:
            v = _f(e.owner.before(float(self.value(e.args[0], frame)), self.value(e.args[1], frame)))
        else:
            v = _f(_EVAL[e.op](*(self.value(a, frame) for a in e.args)))
        memo[id(e)] = v
        return v

    def loop(self, e: Expr, frame) -> list:
        memo = frame[2] if e.has_loop else self.memo
        key = ("loop", id(e))
        states = memo.get(key)
        if states is None:
            m = len(e.args) // 2
            states = [self.value(a, frame) for a in e.args[:m]]
            for k in range(e.index):
                inner = (k, states, {})
                states = [self.value(a, inner) for a in e.args[m:]]
            memo[key] = states
        return states


class _Shared:
    """What `_nodes.evaluated` asks of the constant expressions it does not work out, one table of values for them all."""

    __slots__ = ("run",)

    def __init__(self) -> None:
        self.run = None

    def __call__(self, e: Expr) -> float:
        if self.run is None:
            self.run = _Eval()
        with np.errstate(all="ignore"):
            return float(self.run.value(e, None))


class Graph(_NODES.Graph):
    """A scene's ExprGraph under construction: `index(e)` gives `e`'s node index,
    adding `e` and its operands in topological order the first time."""

    NONE = 0xFFFFFFFF

    def _meets(self, b) -> bool:
        """Whether `b` is the compiled writer and these are the compiled nodes, both built for one layout of
        what the one hands the other (cpp/pywire/include/palladion/pywire/expr_record.h)."""
        return getattr(self, "expr_records", None) == getattr(b, "expr_records", 0)

    def write_ref(self, b, exprs) -> int:
        """Writes the ExprRef of `exprs`, whose nodes it adds."""
        from palladion.ir import schema_fb as fb

        if self._meets(b):
            return b.ExprRef(self.indices(exprs))
        vec = b.CreateNumpyVector(np.asarray([self.index(e) for e in exprs], dtype=np.uint32))
        fb.ExprRefStart(b)
        fb.ExprRefAddOutputs(b, vec)
        return fb.ExprRefEnd(b)

    def write(self, b, tables=None) -> int:
        """Writes the nodes as an ExprGraph table into the FlatBuffers builder `b`.
        `tables` maps each SampledTable in `self.tables` to its resource index (the
        emitter's); a graph with a Sampled node is refused without it."""
        from palladion.ir import schema_fb as fb

        if self.tables and tables is None:
            raise ValueError("a graph that reads a sampled function needs each table's resource index "
                             "(Graph.write(b, tables)); a bare graph has no resources")
        if self.unbound is not None:
            raise ValueError("a loop variable is used outside its loop")
        if moments_made and (e := next((e for e in self.nodes if e.op in _MOMENTS), None)) is not None:
            raise NotImplementedError(f"{_MOMENTS[e.op]} in a value the timeline "
                                      "does not write out: give it to a ValueTracker, and read the tracker there")
        if self._meets(b):
            return b.ExprGraph(*self.records(tables))
        index = {id(e): i for i, e in enumerate(self.nodes)}
        read_index = {Op.Read: {r: i for i, r in enumerate(self.reads)},
                      Op.Column: {c: i for i, c in enumerate(self.columns)}}
        read_index[Op.Field] = read_index[Op.ScaleColor] = read_index[Op.Column]
        offs = []
        for e in self.nodes:
            ops = [index[id(x)] for x in e.args]
            variadic = e.op in (Op.Loop, Op.Field)
            args = b.CreateNumpyVector(np.asarray(ops, dtype=np.uint32)) if variadic else None
            slots = [self.NONE] * 3 if variadic else ops + [self.NONE] * (3 - len(ops))
            fb.ExprNodeStart(b)
            fb.ExprNodeAddOp(b, e.op)
            fb.ExprNodeAddType(b, e.type)
            fb.ExprNodeAddA(b, slots[0])
            fb.ExprNodeAddB(b, slots[1])
            fb.ExprNodeAddC(b, slots[2])
            fb.ExprNodeAddValue(b, e.value)
            fb.ExprNodeAddIndex(b, read_index[e.op][e.owner] if e.op in read_index else e.index)
            if args is not None:
                fb.ExprNodeAddArgs(b, args)
            if e.op == Op.Sampled:
                fb.ExprNodeAddResource(b, fb.CreateResourceRef(b, tables[e.owner]))
            offs.append(fb.ExprNodeEnd(b))
        fb.ExprGraphStartNodesVector(b, len(offs))
        for off in reversed(offs):
            b.PrependUOffsetTRelative(off)
        vec = b.EndVector()
        fb.ExprGraphStart(b)
        fb.ExprGraphAddNodes(b, vec)
        return fb.ExprGraphEnd(b)

    def to_bytes(self, tables=None) -> bytes:
        """The graph as a buffer whose root is ExprGraph (the kernel-resource form,
        and what `pld-ir eval` reads); `tables` as for write()."""
        from palladion.ir.builder import builder

        b = builder(1024)
        b.ForceDefaults(True)
        b.Finish(self.write(b, tables))
        return bytes(b.Output())
