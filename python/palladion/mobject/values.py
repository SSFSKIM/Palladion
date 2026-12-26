"""Values and points (C3 AD3): a quantity is a number or an `Expr`; a point is three of them.

A point whose components are numbers is a float64 numpy array, as in Manim. A point
with an expression among its components is a `Vector`: a numpy array of objects whose
arithmetic, indexing and numpy ufuncs (those `palladion.expr.UFUNCS` traces) give
expressions, and whose constant components stay numbers. `float()` of a component
obeys root I1's escape rule: a constant reads as a number, a time-varying
value raises its diagnostic.

Base reads reduce a handle's points plus its translation (AD2, AD4). Inside a
reduction a value is held as `Lin(c, e)`, the number `c` plus the expression `e`
(or `None`), so the points of one handle, which share its translation, reduce to an
exact number plus that translation, and a width taken over them is a number however
the handle was moved.
"""

from __future__ import annotations

import numpy as np

from palladion import expr as X
from palladion.expr import Expr
from palladion.ir.schema_fb import ExprOp

from . import guards

_F64 = np.float64


def fold(v):
    """A number for a number or a constant expression (one that reads no time,
    domain parameter or loop leaf, however it is built: the core's evaluation of
    it, AD3); the expression otherwise."""
    kind = type(v)
    if kind is float:
        return v
    if kind is _F64:
        return float(v)
    if isinstance(v, Expr):
        if v.op == ExprOp.Const:
            return v.value
        if v.has_time or v.has_param or v.has_loop:
            return v
        return float(v)
    if isinstance(v, (bool, np.bool_)):
        return v
    return float(v) if isinstance(v, (int, float, np.integer, np.floating)) else v


_NUMBERS = frozenset((float, int, np.float64))
_FLOAT = frozenset((float,))


def all_numbers(a: np.ndarray) -> bool:
    """Whether an array of objects holds numbers alone, none of them an expression, a constant one included."""
    return _NUMBERS.issuperset(map(type, a.reshape(-1).tolist()))


def is_expr(v) -> bool:
    return isinstance(v, Expr)


_PLAIN_INDEX = (int, slice, type(None), type(Ellipsis), np.integer)
_USUAL_INDEX = frozenset({int, slice, type(None), type(Ellipsis), np.int64})  # by the type itself, which is quicker


class Static(np.ndarray):
    """A constant array the SDK hands out (a point, control points, a box): numpy's in
    every way but one. An index that holds an expression (or an array of them) raises
    its guard (root I1) where numpy would raise IndexError; an integer, a slice or a
    tuple of them takes numpy's path unchanged."""

    def __getitem__(self, index):
        kind = type(index)
        if not (kind in _USUAL_INDEX or kind is tuple and _USUAL_INDEX.issuperset(map(type, index))
                or isinstance(index, _PLAIN_INDEX) or (isinstance(index, tuple)
                                                    and all(isinstance(i, _PLAIN_INDEX) for i in index))):
            guards.check_index(index)
        return super().__getitem__(index)


def static(a: np.ndarray) -> np.ndarray:
    return a.view(Static) if type(a) is np.ndarray else a


class Vector(np.ndarray):
    """A point or vector with expressions among its components, or an array of such
    points (a path's control points). A concrete read of the whole (`float()`, `int()`,
    `bool()`, an index) obeys root I1's guards (`guards.py`)."""

    __hash__ = object.__hash__  # a key by what it is and not by its numbers: `scene.camera.labels({town: "Seoul"})`

    def __new__(cls, components):
        a = np.empty(len(components), dtype=object)
        a[:] = [fold(c) for c in components]
        return a.view(cls)

    def __array_ufunc__(self, ufunc, method, *inputs, **kwargs):
        out = kwargs.pop("out", None)
        dtype = kwargs.pop("dtype", object)
        if np.dtype(dtype) != np.dtype(object):
            raise TypeError(f"numpy.{ufunc.__name__}(..., dtype={dtype!r}) on a point of expressions would read the "
                            "expressions as numbers: leave out dtype, or read the components that are numbers")
        if method != "__call__":
            # A reduction or an accumulation: numpy's own loop over the components, whose
            # comparisons and sums of expressions trace or guard as any expression does,
            # on plain object arrays (so nothing dispatches back here).
            if out is not None:
                kwargs["out"] = tuple(np.asarray(o) for o in (out if isinstance(out, tuple) else (out,)))
            result = getattr(ufunc, method)(*(np.asarray(i) if isinstance(i, Vector) else i for i in inputs), **kwargs)
            return out[0] if isinstance(out, tuple) else out if out is not None else pack(result)
        if kwargs:
            raise TypeError(f"numpy.{ufunc.__name__}(..., {', '.join(kwargs)}=...) has no form on a point of "
                            "expressions: compute without it")
        if ufunc is np.matmul:  # `M @ v`, `v @ M`: sums of products, as on a plain object array
            result = _matmul(*inputs)
        else:
            fn = X.UFUNCS.get(ufunc)
            if fn is None:
                raise TypeError(f"numpy.{ufunc.__name__} is not traced for expressions")
            arrays = np.broadcast_arrays(*[np.asarray(i, dtype=object) if isinstance(i, np.ndarray) else
                                           np.array(i, dtype=object) for i in inputs])
            flat, paired = [a.reshape(-1).tolist() for a in arrays], _PAIRED.get(ufunc)
            if paired is not None:
                values = X.pairwise(paired, *flat, lambda a, b: _apply(ufunc, fn, (a, b)), False)
            else:
                values = [_apply(ufunc, fn, args) for args in zip(*flat, strict=True)]
            shape = arrays[0].shape
            if len(shape) == 1:
                result = point(values)
            else:
                values = np.array(values, dtype=object) if paired is None else objects(values)
                result = values.reshape(shape).view(Vector)
        if out is None:
            return result
        target = out[0] if isinstance(out, tuple) else out
        if not isinstance(target, Vector) and guards.case_of(np.asarray(result, dtype=object)) is not None:
            raise TypeError(f"numpy.{ufunc.__name__}(..., out=...): the result varies, and a plain array would hand "
                            "it out unguarded; write into a Vector (an array the SDK gave), or leave out out=")
        np.asarray(target)[...] = np.asarray(result, dtype=object)
        return target

    def __getitem__(self, index):
        guards.check_index(index)  # a reactive index raises its guard before numpy sees it
        return super().__getitem__(index)

    def __repr__(self) -> str:
        return f"Vector({list(self)!r})"

    # -- root I1's guards: raised before numpy's own refusal of a whole array --------------
    def _guard(self, what: str) -> None:
        guards.check(self, what, "a point" if self.ndim == 1 else "control points")

    def __float__(self):
        self._guard("float()")
        return super().__float__()

    def __int__(self):
        self._guard("int()")
        return super().__int__()

    def __complex__(self):
        self._guard("complex()")
        return super().__complex__()

    def __index__(self):
        self._guard("an integer use")
        return super().__index__()

    def __bool__(self):
        self._guard("bool()")
        return super().__bool__()

    def __format__(self, spec: str) -> str:
        self._guard("format()")
        return super().__format__(spec)

    def __round__(self, ndigits=None):
        self._guard("round()")
        return np.round(np.asarray(self, dtype=float), ndigits or 0)


def pack(values) -> np.ndarray:
    """An array the SDK hands out: float64 where every component is a number, else a
    `Vector` (any shape), so a concrete read of it keeps root I1's guards."""
    if not isinstance(values, (np.ndarray, list, tuple)):
        return values  # a reduction to one component
    a = np.asarray(values)
    if a.dtype != object:
        return static(a)
    if not any(isinstance(c, Expr) for c in a.reshape(-1)):
        return static(a.astype(float))
    return a.view(Vector)


def _apply(ufunc, fn, args):
    """One component of a ufunc over a `Vector`: adding no node where a number 0 or 1
    makes the operation an identity (a coordinate mask, a zero offset)."""
    if len(args) == 2:
        a, b = args
        if not isinstance(a, Expr) and not isinstance(b, Expr):
            return ufunc(a, b)
        a, b = fold(a), fold(b)
        num_a, num_b = not isinstance(a, Expr), not isinstance(b, Expr)
        if ufunc is np.multiply:
            if (num_a and a == 0) or (num_b and b == 0):
                return 0.0
            if num_a and a == 1:
                return b
            if num_b and b == 1:
                return a
        if ufunc is np.add:
            if num_a and a == 0:
                return b
            if num_b and b == 0:
                return a
        if ufunc is np.subtract and num_b and b == 0:
            return a
    elif not any([isinstance(a, Expr) for a in args]):
        return ufunc(*args)
    return fold(fn(*args))


# The operations `expr.pairwise` does a whole list at a time, `_apply` answering for the pairs it leaves.
_PAIRED = {np.multiply: ExprOp.Mul, np.add: ExprOp.Add, np.subtract: ExprOp.Sub}


def objects(values: list) -> np.ndarray:
    """`values` as an object array of one dimension, each as it is."""
    return np.fromiter(values, dtype=object, count=len(values))


def _matmul(a, b):
    """`a @ b` where either holds expressions: numpy's matmul rules (a vector is a row on the
    left and a column on the right; stacks broadcast), each entry the sum of products
    `_apply` forms, so a product by 0 or 1 adds no node (a rotation's zeros, an identity)."""
    A, B = np.asarray(a, dtype=object), np.asarray(b, dtype=object)
    if A.ndim == 0 or B.ndim == 0:
        raise ValueError("matmul: Input operand does not have enough dimensions (a scalar: use *)")
    a1, b1 = A.ndim == 1, B.ndim == 1
    A2 = A[None, :] if a1 else A
    B2 = B[:, None] if b1 else B
    if A2.shape[-1] != B2.shape[-2]:
        raise ValueError(f"matmul: mismatch in its core dimension: {A.shape} @ {B.shape}")
    mul, add = X.UFUNCS[np.multiply], X.UFUNCS[np.add]
    stack = np.broadcast_shapes(A2.shape[:-2], B2.shape[:-2])
    A3 = np.broadcast_to(A2, stack + A2.shape[-2:])
    B3 = np.broadcast_to(B2, stack + B2.shape[-2:])
    n, k, m = A2.shape[-2], A2.shape[-1], B2.shape[-1]
    out = np.empty(stack + (n, m), dtype=object)
    for idx in np.ndindex(*stack):
        for i in range(n):
            for j in range(m):
                acc = 0.0
                for t in range(k):
                    acc = _apply(np.add, add, (acc, _apply(np.multiply, mul, (A3[idx][i, t], B3[idx][t, j]))))
                out[idx + (i, j)] = acc
    if a1:
        out = out[..., 0, :]
    if b1:
        out = out[..., 0]
    if out.ndim == 0:
        return fold(out.item())
    return point(list(out)) if out.ndim == 1 else pack(out)


def point(components):
    """A float64 array when every component is a number; else a `Vector`."""
    comps = [c if type(c) is float else fold(c) for c in components]
    if not _FLOAT.issuperset(map(type, comps)) and any([isinstance(c, Expr) for c in comps]):
        return Vector(comps)
    return np.array(comps, dtype=float).view(Static)


def as_point(v, what: str = "a point"):
    """`v` as a 3-component point: a numpy array, a `Vector`, or a sequence of 2 or 3."""
    if isinstance(v, Vector):
        comps = list(v)
    elif isinstance(v, np.ndarray) and v.dtype != object:
        if v.dtype == float and v.shape == (3,) and type(v) in (np.ndarray, Static):
            return np.array(v).view(Static)
        comps = list(v.astype(float).reshape(-1))
    else:
        try:
            comps = list(v)
        except TypeError:
            raise TypeError(f"{what}: a point of 2 or 3 numbers or expressions, not {type(v).__name__}") from None
    if len(comps) == 2:
        comps.append(0.0)
    if len(comps) != 3:
        raise ValueError(f"{what}: a point has 2 or 3 components, got {len(comps)}")
    return point(comps)


def as_middle(v, what: str):
    """`v` as the point that a round thing is made about, `what(v, ...)`: a number there is most likely its size."""
    if is_expr(f := fold(v)) or isinstance(f, (int, float, np.integer, np.floating)):
        said = f._shown() if is_expr(f) else f"{f:g}"
        raise TypeError(f"P.{what}({said}): the first is where its middle is, a point. How large it is is radius={'...' if is_expr(f) else said}")
    return as_point(v, f"{what}'s middle")


def constant(v, what: str) -> float:
    """A number the arithmetic needs as one (a factor, an angle): a constant
    expression folds; a varying one raises root I1's diagnostic at the author's line."""
    v = fold(v)
    if isinstance(v, Expr):
        return float(v)
    return float(v)


def split_constant(v) -> tuple[Expr | None, float]:
    """`v` as `(core, c)` with `v == core + c`, the constant terms of its sums, products
    by constants and negations gathered into `c`: so a position written as an
    expression plus offsets (placing one object next to another that an expression
    moves) shares the other's expression, and a reduction over both stays exact."""
    if type(v) is float:
        return None, v
    v = fold(v)
    if not isinstance(v, Expr):
        return None, float(v)
    return _split(v, {})


def _split(v: Expr, memo: dict) -> tuple[Expr | None, float]:
    """`split_constant` of an expression, each shared subexpression once per walk (an
    expression is a shared graph: walked as a tree it is exponential)."""
    got = memo.get(id(v))
    if got is not None:
        return got
    op, args = v.op, v.args
    if not isinstance(fold(v), Expr):  # a constant, however it is built
        out = (None, float(fold(v)))
    elif op in (ExprOp.Add, ExprOp.Sub):
        (ea, ca), (eb, cb) = _split(args[0], memo), _split(args[1], memo)
        if op == ExprOp.Sub:
            eb, cb = (None if eb is None else -eb), -cb
        out = (ea if eb is None else (eb if ea is None else ea + eb)), ca + cb
    elif op == ExprOp.Mul and (args[0].op == ExprOp.Const or args[1].op == ExprOp.Const):
        k, x = (args[0].value, args[1]) if args[0].op == ExprOp.Const else (args[1].value, args[0])
        e, c = _split(x, memo)
        out = (None if e is None else (e if k == 1 else k * e)), k * c
    elif op == ExprOp.Neg:
        e, c = _split(args[0], memo)
        out = (None if e is None else -e), -c
    else:
        out = (v, 0.0)
    memo[id(v)] = out
    return out


def settled(v, _memo: dict | None = None):
    """The number `v` is whatever the values it follows are, else `v`: `x.value * UP` leaves a 0 times `x` in the
    two coordinates it has none of, which no fold of a constant takes for 0."""
    v = fold(v)
    if not isinstance(v, Expr) or not v.args:
        return v
    memo = {} if _memo is None else _memo
    got = memo.get(id(v))
    if got is None:
        got, a = v, [settled(x, memo) for x in v.args]
        known = [not isinstance(x, Expr) for x in a]
        if v.op == ExprOp.Mul and any(k and x == 0 for k, x in zip(known, a, strict=True)) \
                or v.op == ExprOp.Div and known[0] and a[0] == 0:
            got = 0.0
        elif v.op == ExprOp.Select:
            got = a[1] if known[1] and known[2] and a[1] == a[2] else v
        elif all(known) and all(x.type == X.Type.F64 for x in v.args):
            got = fold(Expr(v.op, v.type, tuple(map(X.lift, a)), v.value, v.index, v.owner))
        memo[id(v)] = got
    return got


def in_plane(p, what: str = "a point"):
    """`p` as a point whose z is `settled`: one built with a changing multiple of `UP` or `RIGHT` is in the plane."""
    p = as_point(p, what)
    z = settled(p[2])
    return p if z is p[2] else point([p[0], p[1], z])


class Lin:
    """The value `c + e`: a number plus an expression (or `None`)."""

    __slots__ = ("c", "e")

    def __init__(self, c: float, e: Expr | None = None):
        self.c, self.e = float(c), e

    def value(self):
        if self.e is None:
            return self.c
        return self.e if self.c == 0 else fold(self.e + self.c)

    @staticmethod
    def of(v) -> Lin:
        v = fold(v)
        return Lin(0.0, v) if isinstance(v, Expr) else Lin(v)


def lin_reduce(values: list[Lin], take_min: bool) -> Lin:
    """The min or max of `values`: exact among values that share an expression."""
    if len(values) == 1:
        return values[0]
    by_e: dict[int, Lin] = {}
    for v in values:
        k = id(v.e)
        cur = by_e.get(k)
        if cur is None or (v.c < cur.c if take_min else v.c > cur.c):
            by_e[k] = v
    best = list(by_e.values())
    if len(best) == 1:
        return best[0]
    f = X.minimum if take_min else X.maximum
    out = best[0].value()
    for v in best[1:]:
        out = f(out, v.value())
    return Lin.of(out)


def lin_mid(lo: Lin, hi: Lin) -> Lin:
    if lo.e is hi.e:
        return Lin((lo.c + hi.c) / 2, lo.e)
    return Lin.of((lo.value() + hi.value()) / 2)


def lin_sub(a: Lin, b: Lin) -> Lin:
    if a.e is b.e:
        return Lin(a.c - b.c)
    return Lin.of(a.value() - b.value())


__all__ = ["Vector", "pack", "point", "as_point", "fold", "constant", "is_expr", "split_constant", "Lin", "lin_reduce",
           "lin_mid", "lin_sub", "settled", "in_plane"]
