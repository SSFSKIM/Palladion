"""palladion.expr — `Expr`, traced Python arithmetic that becomes ExprIR (root I2, C1 FD4).

An `Expr` is an immutable node of a typed expression DAG. Arithmetic, comparisons,
the numpy ufuncs in `UFUNCS` (through `__array_ufunc__`) and the numpy functions in
`ARRAY_FUNCTIONS` (through `__array_function__`) build new nodes; equal nodes are
the same object (hash-consed), so a scene's graph shares its subexpressions.

Leaves: `time()` (absolute scene time in seconds), `param(i)` (a domain parameter
whose meaning the consumer states: a curve's t, a surface's u and v, a rate
function's progress), runtime inputs (`Scene.runtime_input`), and constants.

The float/bool escape rule (root I1): `float()`, `int()` and `bool()` succeed on a
constant expression and raise `TIME_VARYING_READ` or `RUNTIME_INPUT_READ` on a value
that varies with time or a runtime input, before the script can branch on it.
`==` keeps Python's identity meaning (an `Expr` is hashable); use `eq()`.
"""

from __future__ import annotations

import functools
import math
import struct
import sys
import weakref
from collections.abc import Callable
from pathlib import Path

import numpy as np

from palladion.ir.diagnostics import DiagnosticError
from palladion.ir.schema_fb import ExprOp as Op
from palladion.ir.schema_fb import ExprType as Type

__all__ = [
    "Expr", "Op", "Type", "time", "param", "runtime_input", "const", "lift", "call_site", "where", "select", "eq", "logical_not",
    "logical_and", "logical_or", "sin", "cos", "tan", "arcsin", "arccos", "arctan", "arctan2", "sinh",
    "cosh", "tanh", "exp", "log", "sqrt", "floor", "ceil", "minimum", "maximum", "trace", "Graph",
]

_PKG = str(Path(__file__).resolve().parents[1])


@functools.cache
def _internal(file: str) -> bool:
    return file.startswith(_PKG) and "tests" not in Path(file).parts[len(Path(_PKG).parts):]


def call_site() -> tuple[str, int]:
    """The first frame outside the palladion package (its tests count as outside):
    the author's file and line."""
    f = sys._getframe(1)
    while f is not None and _internal(f.f_code.co_filename):
        f = f.f_back
    if f is None:
        return ("<unknown>", 0)
    return (f.f_code.co_filename, f.f_lineno)


def _bits(v: float) -> int:
    return struct.unpack("<Q", struct.pack("<d", v))[0]


_INTERN: weakref.WeakValueDictionary = weakref.WeakValueDictionary()


class Expr:
    """An ExprIR node. Build with the module's functions and Python operators."""

    __slots__ = ("op", "type", "args", "value", "index", "owner", "has_time", "has_runtime_input", "has_param",
                 "__weakref__")
    __array_priority__ = 1000  # numpy defers binary operators to Expr

    op: int
    type: int
    args: tuple[Expr, ...]
    value: float
    index: int

    def __new__(cls, op: int, type_: int, args: tuple = (), value: float = 0.0, index: int = 0,
                owner: object = None) -> Expr:
        # `owner` tells apart runtime-input slots of different scenes: slot 0 of one
        # scene is not slot 0 of another.
        key = (op, type_, args, _bits(value), index, owner)
        e = _INTERN.get(key)
        if e is not None:
            return e
        e = object.__new__(cls)
        e.op, e.type, e.args, e.value, e.index, e.owner = op, type_, args, float(value), index, owner
        e.has_time = op == Op.Time or any(a.has_time for a in args)
        e.has_runtime_input = op == Op.RuntimeInput or any(a.has_runtime_input for a in args)
        e.has_param = op == Op.Param or any(a.has_param for a in args)
        _INTERN[key] = e
        return e

    def __setattr__(self, name, value):
        if hasattr(self, "has_param"):  # fully built: immutable
            raise AttributeError("an Expr is immutable")
        object.__setattr__(self, name, value)

    def __repr__(self) -> str:
        name = _OP_NAMES[self.op]
        if self.op == Op.Const:
            return repr(self.value)
        if self.op in (Op.Param, Op.RuntimeInput):
            return f"{name}({self.index})"
        if self.op == Op.Time:
            return "time"
        return f"{name}({', '.join(map(repr, self.args))})"

    # -- the escape rule -------------------------------------------------
    def _concrete(self, what: str) -> float:
        if self.has_time:
            file, line = call_site()
            raise DiagnosticError("TIME_VARYING_READ", f"{what} of a value that varies with time ({self!r}).", file, line)
        if self.has_runtime_input:
            file, line = call_site()
            raise DiagnosticError("RUNTIME_INPUT_READ", f"{what} of a value that depends on a runtime input ({self!r}).",
                                  file, line)
        if self.has_param:
            raise TypeError(f"{what} of an expression of a domain parameter ({self!r}): it has no single value")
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

    # -- arithmetic ----------------------------------------------------------
    def __add__(self, o): return _binary(Op.Add, self, o)
    def __radd__(self, o): return _binary(Op.Add, o, self)
    def __sub__(self, o): return _binary(Op.Sub, self, o)
    def __rsub__(self, o): return _binary(Op.Sub, o, self)
    def __mul__(self, o): return _binary(Op.Mul, self, o)
    def __rmul__(self, o): return _binary(Op.Mul, o, self)
    def __truediv__(self, o): return _binary(Op.Div, self, o)
    def __rtruediv__(self, o): return _binary(Op.Div, o, self)
    def __pow__(self, o): return _binary(Op.Pow, self, o)
    def __rpow__(self, o): return _binary(Op.Pow, o, self)
    def __neg__(self): return _unary(Op.Neg, self)
    def __pos__(self): return self
    def __abs__(self): return _unary(Op.Abs, self)
    def __floor__(self): return _unary(Op.Floor, self)
    def __ceil__(self): return _unary(Op.Ceil, self)
    def __lt__(self, o): return _compare(Op.Lt, self, o)
    def __le__(self, o): return _compare(Op.Le, self, o)
    def __gt__(self, o): return _compare(Op.Lt, o, self)
    def __ge__(self, o): return _compare(Op.Le, o, self)
    def __invert__(self): return logical_not(self)
    def __and__(self, o): return logical_and(self, o)
    def __rand__(self, o): return logical_and(o, self)
    def __or__(self, o): return logical_or(self, o)
    def __ror__(self, o): return logical_or(o, self)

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
        fn = UFUNCS.get(ufunc)
        if fn is None or method != "__call__" or kwargs:
            raise TypeError(f"numpy.{ufunc.__name__} ({method}) has no ExprIR form; traced ufuncs: "
                            f"{', '.join(sorted(u.__name__ for u in UFUNCS))}")
        if any(isinstance(x, np.ndarray) and x.ndim > 0 for x in inputs):
            return np.vectorize(fn, otypes=[object])(*inputs)
        return fn(*inputs)

    def __array_function__(self, func, types, args, kwargs):
        fn = ARRAY_FUNCTIONS.get(func)
        if fn is None:
            raise TypeError(f"numpy.{func.__name__} has no ExprIR form; traced functions: "
                            f"{', '.join(sorted(f.__name__ for f in ARRAY_FUNCTIONS))}")
        return fn(*args, **kwargs)


_OP_NAMES = {v: k for k, v in vars(Op).items() if not k.startswith("_")}

def const(v: float) -> Expr:
    """A constant (its exact bits: -0.0 and NaN payloads are kept)."""
    if isinstance(v, bool):
        return Expr(Op.Const, Type.Bool, (), 1.0 if v else 0.0)
    return Expr(Op.Const, Type.F64, (), float(v))


def lift(v) -> Expr:
    """An Expr for `v`: an Expr itself, or a Python or numpy number as a constant."""
    if isinstance(v, Expr):
        return v
    if isinstance(v, (bool, np.bool_)):
        return const(bool(v))
    if isinstance(v, (int, float, np.integer, np.floating)):
        return const(float(v))
    raise TypeError(f"{type(v).__name__} is not a number or an Expr; a function is traced with trace() or "
                    "sampled at build time, never stored")


def time() -> Expr:
    """Absolute scene time in seconds (FD6: the only way it enters an expression)."""
    return Expr(Op.Time, Type.F64)


def param(i: int = 0) -> Expr:
    """Domain parameter `i`: its meaning is the consuming field's."""
    return Expr(Op.Param, Type.F64, (), 0.0, int(i))


def runtime_input(slot: int, owner: object = None) -> Expr:
    """The value of runtime-input slot `slot` of `owner`. Use `Scene.runtime_input`,
    which declares the slot; a scene emits only its own slots."""
    return Expr(Op.RuntimeInput, Type.F64, (), 0.0, int(slot), owner)


def _f64(x) -> Expr:
    e = lift(x)
    if e.type != Type.F64:
        raise TypeError(f"{e!r} is a boolean; arithmetic needs a number (use where())")
    return e


def _bool(x) -> Expr:
    e = lift(x)
    if e.type != Type.Bool:
        raise TypeError(f"{e!r} is a number; a condition needs a comparison")
    return e


def _unary(op: int, a) -> Expr:
    return Expr(op, Type.F64, (_f64(a),))


def _binary(op: int, a, b) -> Expr:
    return Expr(op, Type.F64, (_f64(a), _f64(b)))


def _compare(op: int, a, b) -> Expr:
    return Expr(op, Type.Bool, (_f64(a), _f64(b)))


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


def where(cond, if_true, if_false) -> Expr:
    """`if_true` where `cond` holds, else `if_false` (ExprIR's Select)."""
    t, f = lift(if_true), lift(if_false)
    if t.type != f.type:
        raise TypeError("where(): both branches must have one type")
    return Expr(Op.Select, t.type, (_bool(cond), t, f))


select = where


def _clip(a, a_min, a_max, **kwargs):
    if kwargs:
        raise TypeError("numpy.clip: only (a, a_min, a_max) is traced")
    return minimum(maximum(a, a_min), a_max)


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
    np.less: lambda a, b: _compare(Op.Lt, a, b),
    np.less_equal: lambda a, b: _compare(Op.Le, a, b),
    np.greater: lambda a, b: _compare(Op.Lt, b, a),
    np.greater_equal: lambda a, b: _compare(Op.Le, b, a),
    np.equal: eq,
    np.logical_not: logical_not, np.logical_and: logical_and, np.logical_or: logical_or,
}

# Only what traces to the same result as NumPy. Left out until traced faithfully:
# np.select (broadcasting and mismatched lists), np.hypot (overflow and underflow of
# sqrt(x*x + y*y)), np.fmin/np.fmax (NaN rules differ from minimum/maximum).
ARRAY_FUNCTIONS: dict[Callable, Callable] = {
    np.where: where,
    np.clip: _clip,
}


def trace(fn: Callable, arity: int = 1) -> tuple[Expr, ...]:
    """Calls `fn(param(0), ..., param(arity - 1))` and returns its outputs as Exprs
    (one per component; a number becomes a constant). A function that cannot be
    traced raises here; sample it at build time instead."""
    out = fn(*(param(i) for i in range(arity)))
    if isinstance(out, (tuple, list, np.ndarray)):
        return tuple(lift(o) for o in out)
    return (lift(out),)


# -- constant evaluation, for float() of a constant -----------------------------

_EVAL = {
    Op.Add: lambda a, b: a + b, Op.Sub: lambda a, b: a - b, Op.Mul: lambda a, b: a * b,
    Op.Div: lambda a, b: a / b if b != 0 else math.copysign(math.inf, a) * math.copysign(1.0, b) if a != 0 else math.nan,
    Op.Neg: lambda a: -a, Op.Pow: lambda a, b: math.pow(a, b),
    Op.Sin: math.sin, Op.Cos: math.cos, Op.Tan: math.tan, Op.Asin: math.asin, Op.Acos: math.acos,
    Op.Atan: math.atan, Op.Atan2: math.atan2, Op.Sinh: math.sinh, Op.Cosh: math.cosh, Op.Tanh: math.tanh,
    Op.Exp: math.exp, Op.Log: math.log, Op.Sqrt: math.sqrt, Op.Abs: abs, Op.Floor: lambda a: float(math.floor(a)),
    Op.Ceil: lambda a: float(math.ceil(a)), Op.Min: min, Op.Max: max,
    Op.Lt: lambda a, b: float(a < b), Op.Le: lambda a, b: float(a <= b), Op.Eq: lambda a, b: float(a == b),
    Op.Not: lambda a: float(not a), Op.And: lambda a, b: float(bool(a) and bool(b)),
    Op.Or: lambda a, b: float(bool(a) or bool(b)), Op.Select: lambda c, a, b: a if c else b,
}


def _evaluate(e: Expr) -> float:
    if e.op == Op.Const:
        return e.value
    return _EVAL[e.op](*(_evaluate(a) for a in e.args))


class Graph:
    """A scene's ExprGraph under construction: `index(e)` gives `e`'s node index,
    adding `e` and its operands in topological order the first time."""

    NONE = 0xFFFFFFFF

    def __init__(self) -> None:
        self.nodes: list[Expr] = []
        self._index: dict[int, int] = {}

    def index(self, e: Expr) -> int:
        i = self._index.get(id(e))
        if i is not None:
            return i
        stack = [(e, False)]
        while stack:
            x, ready = stack.pop()
            if id(x) in self._index:
                continue
            if ready:
                self._index[id(x)] = len(self.nodes)
                self.nodes.append(x)
            else:
                stack.append((x, True))
                stack.extend((a, False) for a in reversed(x.args) if id(a) not in self._index)
        return self._index[id(e)]
