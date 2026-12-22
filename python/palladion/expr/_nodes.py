"""What an expression node is, twice: in C++ (`cpp/pyexpr`, which a build of the release preset makes) and here, in
Python. The graphs are the same; the compiled one makes a node in about a tenth of the time.

`choose()` is asked once, as `palladion.expr` is imported: the compiled module when this tree's release build holds one
made beside this very file (it carries the file's SHA-256), else this module, with the reason kept for the run's report
(`report()`). $PALLADION_EXPR_NODES overrides the choice: `python`, or `compiled`, which refuses to run without it.

Both have `Node`, the base class of `Expr`, with the operators whose operands are numbers; the functions `const`, `lift`,
`f64`, `boolean`, `unary`, `binary` and `compare`; `Graph`, the base class of `palladion.expr.Graph`; and `setup`, called
with `Expr` once it is made. What needs numpy or the author's file stays in `palladion.expr`, for both: `slow_lift` and
`slow_operator` below.
"""

from __future__ import annotations

import hashlib
import importlib.machinery
import importlib.util
import os
import struct
import sys
import weakref
from pathlib import Path

NAME = "_palladion_expr"
DIRECTORY = Path(__file__).resolve().parents[3] / "build" / "release" / "python"

_report: dict | None = None


class ExprNodesUnavailable(ImportError):
    """$PALLADION_EXPR_NODES asks for the compiled nodes, and this tree has none that fit."""


def compiled(directory: Path = DIRECTORY):
    """(the compiled module, "") or (None, why not)."""
    path = directory / (NAME + importlib.machinery.EXTENSION_SUFFIXES[0])
    if not path.is_file():
        return None, f"no compiled expression nodes at {path}: build the release preset to have them"
    loader = importlib.machinery.ExtensionFileLoader(NAME, str(path))
    try:
        module = importlib.util.module_from_spec(importlib.util.spec_from_file_location(NAME, path, loader=loader))
        loader.exec_module(module)
    except ImportError as e:
        return None, f"the compiled expression nodes at {path} do not load: {e}"
    if module.made_beside != hashlib.sha256(Path(__file__).read_bytes()).hexdigest():
        return None, f"the compiled expression nodes at {path} were built from another tree: build the release preset again"
    return module, ""


def choose():
    """The module `palladion.expr` takes its nodes from, for the whole process."""
    global _report
    asked = os.environ.get("PALLADION_EXPR_NODES", "")
    if asked not in ("", "python", "compiled"):
        raise ExprNodesUnavailable(f"PALLADION_EXPR_NODES={asked!r}: it is `python`, `compiled` or unset")
    module, why = (None, "PALLADION_EXPR_NODES=python") if asked == "python" else compiled()
    if module is None and asked == "compiled":
        raise ExprNodesUnavailable(f"PALLADION_EXPR_NODES=compiled: {why}")
    _report = {"nodes": "python", "reason": why} if module is None else {"nodes": "compiled"}
    return sys.modules[__name__] if module is None else module


def report() -> dict:
    """Which nodes this process builds expressions of, and why when they are not the compiled ones."""
    return dict(_report)


# -- the same in Python ----------------------------------------------------------------

_INTERN: weakref.WeakValueDictionary = weakref.WeakValueDictionary()


def _bits(v: float) -> int:
    return struct.unpack("<Q", struct.pack("<d", v))[0]


class Node:
    __slots__ = ("op", "type", "args", "value", "index", "owner", "has_time", "has_param", "has_loop",
                 "__weakref__")

    def __new__(cls, op: int, type_: int, args: tuple = (), value: float = 0.0, index: int = 0, owner: object = None):
        # The arguments are keyed by identity (`==` of an expression is a condition), and so
        # is the owner the emitter tells apart with `is` (a loop leaf's loop); a read's
        # target and a sampled table keep their value equality. An entry lives as long as its node, which holds
        # what its key names: the arguments frozen into a tuple it never gives up.
        args, value = tuple(args), float(value)
        if not (0 <= op < 256 and 0 <= type_ < 256 and -2**63 <= index < 2**63):
            raise ValueError("an expression's op and type are from 0 to 255 and its index has 64 bits")
        for a in args:
            if not isinstance(a, Expr):
                raise TypeError(f"an expression's operands are expressions, not {type(a).__name__}")
        who = id(owner) if op in (Op.LoopIndex, Op.LoopState) else owner
        key = (op, type_, tuple(id(a) for a in args), _bits(value), index, who)
        e = _INTERN.get(key)
        if e is not None:
            return e
        e = object.__new__(cls)
        put = object.__setattr__
        put(e, "op", op), put(e, "type", type_), put(e, "args", args)
        put(e, "value", value), put(e, "index", index), put(e, "owner", owner)
        put(e, "has_time", op in (Op.Time, Op.Read) or any(a.has_time for a in args))
        put(e, "has_param", op == Op.Param or any(a.has_param for a in args))
        # A loop leaf not yet bound by its loop. A Loop binds its updates' leaves; its
        # initial values belong to the enclosing body.
        if op in (Op.LoopIndex, Op.LoopState):
            put(e, "has_loop", True)
        else:
            put(e, "has_loop", any(a.has_loop for a in (args[:len(args) // 2] if op == Op.Loop else args)))
        _INTERN[key] = e
        return e

    def __add__(self, o): return _operate(Op.Add, self, o)
    def __radd__(self, o): return _operate(Op.Add, o, self)
    def __sub__(self, o): return _operate(Op.Sub, self, o)
    def __rsub__(self, o): return _operate(Op.Sub, o, self)
    def __mul__(self, o): return _operate(Op.Mul, self, o)
    def __rmul__(self, o): return _operate(Op.Mul, o, self)
    def __truediv__(self, o): return _operate(Op.Div, self, o)
    def __rtruediv__(self, o): return _operate(Op.Div, o, self)
    def __pow__(self, o): return _operate(Op.Pow, self, o)
    def __rpow__(self, o): return _operate(Op.Pow, o, self)
    def __neg__(self): return unary(Op.Neg, self)
    def __pos__(self): return self
    def __abs__(self): return unary(Op.Abs, self)
    __hash__ = object.__hash__
    def __eq__(self, o): return _operate(Op.Eq, self, o)

    def __ne__(self, o):
        e = _operate(Op.Eq, self, o)
        return e if e is NotImplemented else Expr(Op.Not, Type.Bool, (e,))

    def __lt__(self, o): return _operate(Op.Lt, self, o)
    def __le__(self, o): return _operate(Op.Le, self, o)
    def __gt__(self, o): return _operate(Op.Lt, o, self)
    def __ge__(self, o): return _operate(Op.Le, o, self)


_PLAIN = (Node, float, int)


def _operate(op: int, a, b):
    """An operator's node, where its operands are nodes and Python's numbers; else what `slow_operator` says."""
    if isinstance(a, _PLAIN) and isinstance(b, _PLAIN):
        return (compare if op in (Op.Lt, Op.Le, Op.Eq) else binary)(op, a, b)
    return slow_operator(op, a, b)


def setup(expr, ops, types, lift_, operator_) -> None:
    global Expr, Op, Type, slow_lift, slow_operator, _INTERN
    _INTERN = weakref.WeakValueDictionary()  # a class's own: no node of an Expr reloaded since
    Expr, Op, Type, slow_lift, slow_operator = expr, ops, types, lift_, operator_


def const(v: float):
    """A constant (its exact bits: -0.0 and NaN payloads are kept)."""
    if isinstance(v, bool):
        return Expr(Op.Const, Type.Bool, (), 1.0 if v else 0.0)
    return Expr(Op.Const, Type.F64, (), float(v))


def lift(v):
    """An Expr for `v`: an Expr itself, or a Python or numpy number as a constant.

    A 0-d array is lifted as its `.item()`, by these same rules for that Python
    value: a bool, int or float array is the node its number is, and an object
    array holding an Expr is that Expr. What they refuse stays refused."""
    if isinstance(v, Expr):  # of this class: a reload makes another
        return v
    return const(v) if isinstance(v, (float, int)) else slow_lift(v)


def f64(x):
    e = lift(x)
    if e.type != Type.F64:
        raise TypeError(f"{e!r} is a boolean; arithmetic needs a number (use where())")
    return e


def boolean(x):
    e = lift(x)
    if e.type != Type.Bool:
        raise TypeError(f"{e!r} is a number; a condition needs a comparison")
    return e


def unary(op: int, a):
    return Expr(op, Type.F64, (f64(a),))


def binary(op: int, a, b):
    return Expr(op, Type.F64, (f64(a), f64(b)))


def compare(op: int, a, b):
    return Expr(op, Type.Bool, (f64(a), f64(b)))


class Graph:
    """A graph's nodes and their numbers, the operands of a node before it."""

    def __init__(self) -> None:
        self.nodes: list = []
        self.reads: list = []  # the targets of Read leaves, in order of first use
        self.tables: list = []  # the tables of Sampled nodes, in order of first use
        self.unbound = None  # the first loop variable numbered that no loop has bound
        self._index: dict[int, int] = {}
        self._seen: set = set()

    def index(self, e) -> int:
        """`e`'s number: the one it has, or the next after those of the operands it adds."""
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
                if x.op in (Op.Read, Op.Sampled):
                    if (x.op, x.owner) not in self._seen:
                        self._seen.add((x.op, x.owner))
                        (self.reads if x.op == Op.Read else self.tables).append(x.owner)
                elif x.op in (Op.LoopIndex, Op.LoopState) and x.owner is not None and self.unbound is None:
                    self.unbound = x
            else:
                stack.append((x, True))
                stack.extend((a, False) for a in reversed(x.args) if id(a) not in self._index)
        return self._index[id(e)]
