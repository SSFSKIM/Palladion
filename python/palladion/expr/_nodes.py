"""What an expression node is, twice: in C++ (`cpp/pyexpr`, which a build of the release preset makes) and here, in
Python. The graphs are the same; the compiled one makes a node in about a tenth of the time.

`choose()` is asked once, as `palladion.expr` is imported: the compiled module when this tree's release build holds one
made beside this very file (it carries the file's SHA-256), else this module, with the reason kept for the run's report
(`report()`). $PALLADION_EXPR_NODES overrides the choice: `python`, or `compiled`, which refuses to run without it.

Both have `Node`, the base class of `Expr`, with the operators whose operands are numbers; the functions `const`, `lift`,
`f64`, `boolean`, `unary`, `binary` and `compare`; `pairwise`, `folded`, `reads_in`, `packed` and `evaluated`, over whole
lists; `Graph`, the base class of `palladion.expr.Graph`; and `setup`, called with `Expr` once it is made. What needs numpy or the
author's file stays in `palladion.expr`, for both: `slow_lift` and `slow_operator` below.
"""

from __future__ import annotations

import array
import hashlib
import importlib.machinery
import importlib.util
import itertools
import math
import operator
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
        put(e, "has_time", op in (Op.Time, Op.Read, Op.Column) or any(a.has_time for a in args))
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
    _NUMBERS_OF.update({Op.Mul: operator.mul, Op.Add: operator.add, Op.Sub: operator.sub})
    _FOLDING.update({Op.Mul: lambda a, b: _ZERO if a == 0 else b if a == 1 else _ZERO if b == 0 else a if b == 1 else a * b,
                     Op.Add: lambda a, b: b if a == 0 else a if b == 0 else a + b})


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
        raise TypeError(f"{e!r} is a condition, not a number: both of two is `a & b`, either `a | b`, not one `~a`, and a number by it `where(a, 1, 0)`")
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


def pairwise(op: int, xs: list, ys: list, other, folding: bool) -> list:
    """`x <op> y` for each pair, `op` a sum, a product or a difference: of two floats, their number; of an
    expression that reads the time and such another or a float, the node, or what it comes to where a 0 or a 1 makes
    the operation an identity. `other(x, y)` answers for every other pair. `folding`: a 0 and a 1 make an identity of a
    sum or a product of two floats too (0 * inf is 0, 0 + -0.0 and 1 * -0.0 are -0.0). An identity gives the operand
    itself, and a product by 0 the one 0: what a value is by identity does not hang on which of the two made it."""
    if len(xs) != len(ys) or op not in (Op.Mul, Op.Add) and (op != Op.Sub or folding):
        raise ValueError("pairwise: a sum, a product or a difference of two lists of one length")
    plain = _FOLDING[op] if folding else _NUMBERS_OF[op]
    # What an operation with an expression comes to for some numbers on its left and on its right, None standing for the
    # expression.
    left = {Op.Mul: {0.0: _ZERO, 1.0: None}, Op.Add: {0.0: None}, Op.Sub: {}}[op]
    right = {0.0: None} if op != Op.Mul else left
    out = []
    for a, b in zip(xs, ys):
        if type(a) is float and type(b) is float:
            out.append(plain(a, b))
        elif type(b) is float and type(a) is Expr and a.has_time:
            known = right.get(b, out)
            out.append(binary(op, a, b) if known is out else a if known is None else known)
        elif type(a) is float and type(b) is Expr and b.has_time:
            known = left.get(a, out)
            out.append(binary(op, a, b) if known is out else b if known is None else known)
        elif type(a) is Expr and type(b) is Expr and a.has_time and b.has_time:
            out.append(binary(op, a, b))
        else:
            out.append(other(a, b))
    return out


_ZERO = 0.0
_NUMBERS_OF: dict = {}  # by op, the operation on two floats, and the one that folds: `setup` fills them in
_FOLDING: dict = {}


def folded(values: list, other) -> tuple[list, bool, bool]:
    """(`values` with a constant's node as its number and `other(v)` for each v that is neither a float nor an
    expression that varies, whether an expression is among them, whether the rest are finite floats)."""
    out, varies, plain = [], False, True
    for v in values:
        if isinstance(v, Expr) and v.op == Op.Const:
            v = v.value
        elif type(v) is not float and not (isinstance(v, Expr) and (v.has_time or v.has_param or v.has_loop)):
            v = other(v)
        if isinstance(v, Expr):
            varies = True
        elif type(v) is not float or not math.isfinite(v):
            plain = False
        out.append(v)
    return out, varies, plain


def reads_in(roots: list) -> list:
    """The owners of the distinct Read leaves under `roots`, as a walk that takes the last put down first meets them."""
    seen, stack, out = set(), list(roots), []
    while stack:
        e = stack.pop()
        if not isinstance(e, Expr):
            raise TypeError(f"{type(e).__name__} is not an expression")
        if id(e) not in seen and e.has_time:
            seen.add(id(e))
            if e.op == Op.Read:
                out.append(e.owner)
            stack.extend(e.args)
    return out


def packed(rows: list, width: int):
    """(a list of numbers, or of lists and tuples of `width` of them, as bytes in a row, whether all are ints, whether they
    came in rows): 64-bit ints if all are, else doubles. None for anything numpy should look at: another sequence, a row
    of another length, a value that is not exactly a float or an int of 64 bits."""
    if type(rows) is not list or not rows or width < 1:
        return None
    in_rows = type(rows[0]) in (list, tuple)
    if in_rows and not all([type(r) in (list, tuple) and len(r) == width for r in rows]):
        return None
    values = list(itertools.chain.from_iterable(rows)) if in_rows else rows
    kinds = set(map(type, values))
    if not kinds <= {int, float} or int in kinds and not all([-2**63 <= v < 2**63 for v in values if type(v) is int]):
        return None
    ints = float not in kinds
    return bytearray(array.array("q" if ints else "d", values).tobytes()), ints, in_rows


def trig(x: float, cosine: bool, library) -> float:
    """cpp/eval's trig.h, operation for operation. Changing this file also invalidates
    a compiled node module built with an earlier value rule."""
    x = float(x)
    if not abs(x) <= 2.0**20:
        return library(x)
    far = 1.5 * 2.0**52
    q = (x * 6.36619772367581382433e-01 + far) - far
    r0 = x - q * 1.57079632673412561417e+00
    w0 = q * 6.07710050630396597660e-11
    r = r0 - w0
    w = q * 2.02226624879595063154e-21 - ((r0 - r) - w0)
    y = r - w
    tail = (r - y) - w
    z = y * y
    quarter = (int(q) + cosine) % 4
    if quarter % 2:
        zz = z * z
        e = (z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * 2.48015872894767294178e-05)) +
             zz * zz * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11)))
        half = 0.5 * z
        near = 1.0 - half
        value = near + (((1.0 - near) - half) + (z * e - y * tail))
    else:
        v = z * y
        p = (8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 +
             z * (2.75573137070700676789e-06 + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10))))
        value = y - ((z * (0.5 * tail - v * p) - tail) - v * -1.66666666666666324348e-01)
    return -value if quarter >= 2 else value


def evaluated(values: list, other) -> list | None:
    """Each of `values` as a float: a number as itself, an expression that reads nothing by its operations' rules
    (`palladion.expr._EVAL`), `other(e)` giving the value of one this module does not work out. None where one is an
    expression that varies, or neither an expression nor a number a float holds."""
    out = []
    for v in values:
        if isinstance(v, Expr):
            if v.has_time or v.has_param or v.has_loop:
                return None
            v = other(v)
        elif not (isinstance(v, float) or type(v) is int and -2**53 <= v <= 2**53):
            return None
        out.append(float(v))
    return out


class Graph:
    """A graph's nodes and their numbers, the operands of a node before it."""

    def __init__(self) -> None:
        self.nodes: list = []
        self.reads: list = []  # the targets of Read leaves, in order of first use
        self.tables: list = []  # the tables of Sampled nodes, in order of first use
        self.columns: list = []  # what Column, Field and ScaleColor leaves read, in order of first use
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
                if x.op in (Op.Read, Op.Sampled, Op.Column, Op.Field, Op.ScaleColor):
                    kind = Op.Column if x.op in (Op.Field, Op.ScaleColor) else x.op
                    if (kind, x.owner) not in self._seen:
                        self._seen.add((kind, x.owner))
                        {Op.Read: self.reads, Op.Sampled: self.tables, Op.Column: self.columns}[kind].append(x.owner)
                elif x.op in (Op.LoopIndex, Op.LoopState) and x.owner is not None and self.unbound is None:
                    self.unbound = x
            else:
                stack.append((x, True))
                stack.extend((a, False) for a in reversed(x.args) if id(a) not in self._index)
        return self._index[id(e)]
