"""How a figure's own arithmetic becomes a list of steps that the engine runs: the plain form is run once with numbers that remember how they were
made. So the engine works out what the plain form says and nothing is said twice.

`from .tape import np`, `np` is numpy, and where one of the numbers of a `Tape` takes part it writes steps instead of working them out. What
doesn't depend on a control that moves is a number when the recording is over, not a step.

    with Tape() as tape:
        x = tape.input("MSTR-Jaw|turn.x")
        tape.output("mouth", rig(...).matrix("Jaw"))
    program = tape.program()        # its steps in an order in which each comes after what it reads

A `Tape` has one moment; its arrays keep the leading axis of moments, which is 1 long."""

from __future__ import annotations

import bisect
import contextlib
import functools
import math

import numpy

_ACTIVE: list["Tape"] = []

#: The engine's elementwise steps, by schema.ExprOp's names; `Hypot` and `Cbrt` are written out.
ELEMENT = {"add": "Add", "subtract": "Sub", "multiply": "Mul", "divide": "Div", "true_divide": "Div", "negative": "Neg", "power": "Pow", "sin": "Sin", "cos": "Cos", "tan": "Tan", "arcsin": "Asin", "arccos": "Acos",
           "arctan": "Atan", "arctan2": "Atan2", "tanh": "Tanh", "exp": "Exp", "log": "Log", "sqrt": "Sqrt", "abs": "Abs", "absolute": "Abs", "fabs": "Abs", "floor": "Floor", "ceil": "Ceil", "minimum": "Min",
           "maximum": "Max", "less": "Lt", "less_equal": "Le", "equal": "Eq", "logical_not": "Not", "invert": "Not", "logical_and": "And", "bitwise_and": "And", "logical_or": "Or", "bitwise_or": "Or", "mod": "Mod", "remainder": "Mod"}
_PLAIN = {"Add": numpy.add, "Sub": numpy.subtract, "Mul": numpy.multiply, "Div": numpy.divide, "Neg": numpy.negative, "Pow": numpy.power, "Sin": numpy.sin, "Cos": numpy.cos, "Tan": numpy.tan, "Asin": numpy.arcsin,
          "Acos": numpy.arccos, "Atan": numpy.arctan, "Atan2": numpy.arctan2, "Tanh": numpy.tanh, "Exp": numpy.exp, "Log": numpy.log, "Sqrt": numpy.sqrt, "Abs": numpy.abs, "Floor": numpy.floor, "Ceil": numpy.ceil,
          "Min": numpy.minimum, "Max": numpy.maximum, "Lt": lambda a, b: (a < b) * 1.0, "Le": lambda a, b: (a <= b) * 1.0, "Eq": lambda a, b: (a == b) * 1.0, "Not": lambda a: (a == 0) * 1.0,
          "And": lambda a, b: ((a != 0) & (b != 0)) * 1.0, "Or": lambda a, b: ((a != 0) | (b != 0)) * 1.0, "Mod": numpy.mod, "Select": lambda c, a, b: numpy.where(c != 0, a, b)}

#: The steps over blocks of numbers: what each takes and gives, in doubles. A turn is nine, column after column; a matrix twelve, its place last.
#: `turns.py` has their plain forms, by the same names, and cpp/eval/rig.h the engine's.
BLOCKS: dict[str, tuple] = {}


class V:
    """An array of numbers of a tape: each a float, which is known, or an int, the place of one that is worked out."""

    __slots__ = ("a",)
    __array_priority__ = 1000

    def __init__(self, a):
        self.a = a

    # -- what an array can do ------------------------------------------------------------
    shape = property(lambda s: s.a.shape)
    ndim = property(lambda s: s.a.ndim)
    size = property(lambda s: s.a.size)
    dtype = numpy.dtype(float)
    T = property(lambda s: V(s.a.T))

    def __len__(self):
        return len(self.a)

    def __iter__(self):
        return (self[i] for i in range(len(self.a)))

    def __getitem__(self, at):
        at = tuple(_index(x) for x in at) if isinstance(at, tuple) else _index(at)
        got = self.a[at]
        return V(got) if isinstance(got, numpy.ndarray) else V(_box(got))

    def __setitem__(self, at, x):
        at = tuple(_index(i) for i in at) if isinstance(at, tuple) else _index(at)
        self.a[at] = _objects(x) if numpy.ndim(x) or isinstance(x, V) else float(x)

    def copy(self):
        return V(self.a.copy())

    def ravel(self):
        return V(self.a.ravel())

    def reshape(self, *shape):
        return V(self.a.reshape(*shape))

    def astype(self, kind):
        if (k := self.known()) is None:
            if kind in (bool, float):
                return self != 0 if kind is bool else self
            raise TypeError("a choice by a number that isn't known until it plays")
        return k.astype(kind)

    def known(self):
        """The numbers, where all of them are known already."""
        flat = self.a.ravel()
        return None if any(type(x) is int for x in flat) else flat.astype(float).reshape(self.a.shape)

    def any(self):
        """False only where that is known already."""
        return any(type(x) is int or x != 0 for x in self.a.ravel())

    def all(self, axis=None):
        """True only where that is known already."""
        if axis is not None:
            return functools.reduce(lambda a, b: a & b, [self[(slice(None),) * (axis % self.ndim) + (i,)] for i in range(self.shape[axis])])
        return all(type(x) is not int and x != 0 for x in self.a.ravel())

    def sum(self, axis=None, keepdims=False):
        return np.sum(self, axis=axis, keepdims=keepdims)

    def __bool__(self):
        if self.a.size != 1 or type(x := self.a.ravel()[0]) is int:
            raise TypeError("a choice by a number that isn't known until it plays")
        return bool(x)

    def __float__(self):
        if self.a.size != 1 or type(x := self.a.ravel()[0]) is int:
            raise TypeError("a number that isn't known until it plays")
        return float(x)

    __int__ = lambda s: int(float(s))  # noqa: E731
    __array__ = None

    def __array_ufunc__(self, ufunc, method, *args, **kw):
        if method != "__call__" or kw.get("out") is not None:
            return NotImplemented
        return _ufunc(ufunc.__name__, *args)

    def __array_function__(self, func, types, args, kw):
        return getattr(np, func.__qualname__ if "linalg" not in func.__module__ else "linalg_" + func.__name__)(*args, **kw)


def _operator(name, swap=False):
    return (lambda s, o: _ufunc(name, o, s)) if swap else lambda s, o: _ufunc(name, s, o)


for _n, _u in dict(add="add", sub="subtract", mul="multiply", truediv="divide", pow="power", mod="mod", lt="less", le="less_equal", gt="greater", ge="greater_equal", eq="equal", ne="not_equal", and_="logical_and", or_="logical_or", matmul="matmul").items():
    setattr(V, f"__{_n.rstrip('_')}__", _operator(_u))
    if _n not in ("lt", "le", "gt", "ge", "eq", "ne"):
        setattr(V, f"__r{_n.rstrip('_')}__", _operator(_u, True))
V.__neg__, V.__abs__, V.__invert__ = (lambda s: _ufunc("negative", s)), (lambda s: _ufunc("abs", s)), (lambda s: _ufunc("logical_not", s))
V.__hash__ = object.__hash__


def _box(x):
    out = numpy.empty((), object)
    out[()] = x
    return out


def _index(x):
    if isinstance(x, V):
        k = x.known()
        if k is None:
            raise TypeError("a place in an array by a number that isn't known until it plays")
        return k.astype(int)
    return x


def _objects(x):
    """An array of tape numbers for anything that is one."""
    if isinstance(x, V):
        return x.a
    x = numpy.asarray(x, float)
    out = numpy.empty(x.shape, object)
    out[...] = x.astype(object) if x.ndim else float(x)
    return out


def _any_v(args):
    return any(isinstance(a, V) or isinstance(a, (list, tuple)) and _any_v(a) for a in args)


@contextlib.contextmanager
def plainly():
    """Within it nothing is recorded: for what is worked out once and kept."""
    active, _ACTIVE[:] = _ACTIVE[:], []
    try:
        yield
    finally:
        _ACTIVE[:] = active


def tape() -> "Tape | None":
    return _ACTIVE[-1] if _ACTIVE else None


# -- elementwise -----------------------------------------------------------------------------
def _ufunc(name, *args):
    if name == "matmul":
        return _matmul(*args)
    if name in ("greater", "greater_equal"):
        return _ufunc({"greater": "less", "greater_equal": "less_equal"}[name], *args[::-1])
    if name == "not_equal":
        return _ufunc("logical_not", _ufunc("equal", *args))
    if name == "hypot":
        return _ufunc("sqrt", args[0] * args[0] + args[1] * args[1])
    if name == "square":
        return args[0] * args[0]
    if name == "cbrt":
        return _where(args[0] < 0, -1.0, 1.0) * _ufunc("power", _ufunc("abs", args[0]), 1 / 3)
    if name in ("degrees", "radians"):
        return args[0] * (180 / math.pi if name == "degrees" else math.pi / 180)
    if name == "sign":
        return _where(args[0] > 0, 1.0, _where(args[0] < 0, -1.0, 0.0))
    if name == "trunc":
        return _where(args[0] < 0, _ufunc("ceil", args[0]), _ufunc("floor", args[0]))
    if name == "positive":
        return args[0]
    if name == "isfinite":
        return _ufunc("less", _ufunc("abs", args[0]), math.inf)
    if name not in ELEMENT:
        raise TypeError(f"numpy's {name} is no step of a tape")
    return _element(ELEMENT[name], *args)


def _element(op, *args):
    arrays = numpy.broadcast_arrays(*(_objects(a) for a in args))
    shape = arrays[0].shape
    flat = [list(x.ravel()) for x in arrays]
    if len(shape) >= 2 and shape[-1] in (3, 4) and shape[-2] in (3, 4):  # a matrix: column after column
        order = numpy.arange(arrays[0].size).reshape(shape).swapaxes(-1, -2).ravel()
        flat = [[f[i] for i in order] for f in flat]
        back = numpy.empty(len(order), int)
        back[order] = numpy.arange(len(order))
    else:
        back = None
    got = _ACTIVE[-1].element(op, flat)
    out = numpy.empty(len(got), object)
    out[:] = got
    return V((out if back is None else out[back]).reshape(shape))


def _where(c, a, b):
    if isinstance(c, V) and (k := c.known()) is None:
        return _element("Select", c, a, b)
    c = k if isinstance(c, V) else numpy.asarray(c)
    c, a, b = numpy.broadcast_arrays(c != 0, _objects(a), _objects(b))
    return V(numpy.where(c, a, b))


# -- products --------------------------------------------------------------------------------
def _is_affine(A):
    return A.shape[-2:] == (4, 4) and all(type(x) is float and x == (i == 3) for i, x in enumerate(A.reshape(-1, 4, 4)[0, 3])) and all(type(x) is not int for x in A[..., 3, :].ravel())


def _matmul(A, B):
    A, B = _objects(A), _objects(B)
    if A.ndim == 1:
        return V(_matmul(V(A[None]), V(B)).a[..., 0, :])
    if B.ndim == 1:
        return V(_matmul(V(A), V(B[:, None])).a[..., 0])
    lead = numpy.broadcast_shapes(A.shape[:-2], B.shape[:-2])
    A, B = numpy.broadcast_to(A, lead + A.shape[-2:]), numpy.broadcast_to(B, lead + B.shape[-2:])
    out = numpy.empty(lead + (A.shape[-2], B.shape[-1]), object)
    t = _ACTIVE[-1]
    for i in numpy.ndindex(*lead):
        a, b = A[i], B[i]
        if a.shape == b.shape == (4, 4) and _is_affine(a) and _is_affine(b):
            out[i][3] = [0.0, 0.0, 0.0, 1.0]
            out[i][:3] = _from(t.block("Mul12", 0, [_flat(a[:3]), _flat(b[:3])]), 4)
        elif a.shape == b.shape == (3, 3):
            out[i] = _from(t.block("Mul9", 0, [_flat(a), _flat(b)]), 3)
        elif a.shape == (3, 3) and b.shape[0] == 3:
            for c in range(b.shape[1]):
                out[i][:, c] = t.block("Turn", 0, [_flat(a), list(b[:, c])])
        else:
            out[i] = np.sum(V(a[:, None, :]) * V(b.T[None]), axis=-1).a
    return V(out)


def _flat(M):
    """A turn's nine or a matrix' twelve numbers, column after column."""
    return list(M.T.ravel())


def _from(x, columns):
    out = numpy.empty(len(x), object)
    out[:] = x
    return out.reshape(columns, -1).T


def _row(x):
    out = numpy.empty((1, len(x)), object)
    out[0] = x
    return V(out)


def block(name, takes, gives):
    """Makes of a function of turns.py a step of its own. `takes` has for each argument what it is: "turn", "matrix", or a number of
    doubles; a name in quotes otherwise is an option, which has to be known; `gives` likewise, or a tuple of them."""
    sizes = {"turn": 9, "matrix": 12}

    def way(f):
        BLOCKS[name] = (f, takes, gives)

        @functools.wraps(f)
        def go(*args, **kw):
            t = tape()
            args = [*args, *(f.__defaults__ or ())[len(args) - f.__code__.co_argcount:]] if len(args) + len(kw) < f.__code__.co_argcount else list(args)
            names = f.__code__.co_varnames[:f.__code__.co_argcount]
            args = [kw.get(n, args[i] if i < len(args) else None) for i, n in enumerate(names)]
            if t is None or not _any_v(args):
                return f(*args)
            options, blocks = [], []
            for a, k in zip(args, takes):
                if k == "option":
                    options.append(a)
                    continue
                a = _objects(a)
                want = {"turn": (1, 3, 3), "matrix": (1, 4, 4)}.get(k, (1, k) if k != 1 else (1,))
                a = numpy.broadcast_to(a[:, :3, :3] if k == "turn" and a.ndim == 3 else a, want)[0]
                blocks.append(_flat(a[:3]) if k == "matrix" else _flat(a) if k == "turn" else list(a) if k != 1 else [a if not isinstance(a, numpy.ndarray) else a.item()])
            many, out, at = gives if isinstance(gives, tuple) else (gives,), [], 0
            many = [m(*options) if callable(m) else m for m in many]
            options = tuple(options)
            got = t.block(name, options, blocks, sum(sizes.get(m, m) for m in many))
            for m in many:
                k = sizes.get(m, m)
                x = got[at:at + k]
                at += k
                if m == "turn":
                    out.append(V(_from(x, 3)[None]))
                elif m == "matrix":
                    M = _objects(numpy.eye(4))
                    M[:3] = _from(x, 4)
                    out.append(V(M[None]))
                else:
                    o = numpy.empty(k, object)
                    o[:] = x
                    out.append(V(o if m == 1 else o[None]))
            return tuple(out) if isinstance(gives, tuple) else out[0]
        return go
    return way


# -- numpy, for both kinds of number -----------------------------------------------------------
def _made(name):
    """A function that makes an array to be written into."""
    plain = getattr(numpy, name)

    def go(self, *args, dtype=None, **kw):
        if dtype is not None and dtype is not float:
            kw["dtype"] = dtype
        if tape() is None or dtype not in (None, float) or any(a is int or a is bool for a in args):
            return plain(*args, **kw)
        return V(_objects(plain(*args, **kw)))
    return go


def _through(name):
    """A function that only moves numbers about."""
    plain = getattr(numpy, name)

    def go(self, a, *args, **kw):
        if isinstance(a, V):
            return V(plain(a.a, *args, **kw))
        if isinstance(a, (list, tuple)) and _any_v(a):
            return V(plain([_objects(x) for x in a], *args, **kw))
        got = plain(a, *args, **kw)
        return V(_objects(got)) if tape() is not None and name in ("tile", "broadcast_to", "repeat", "stack") and got.dtype == float else got
    return go


class _Numpy:
    """numpy; while a tape is recorded, its functions take that tape's numbers, and what makes an array makes one that can hold them."""

    def __getattr__(self, name):
        plain = getattr(numpy, name)
        if isinstance(plain, numpy.ufunc):
            def go(*args, **kw):
                return _ufunc(name, *args) if _any_v(args) else plain(*args, **kw)
        elif callable(plain) and not isinstance(plain, type):
            go = plain
        else:
            return plain
        go = functools.wraps(plain)(go) if go is not plain else go
        self.__dict__[name] = go
        return go

    zeros, ones, eye, empty = map(_made, ("zeros", "ones", "eye", "empty"))

    def full(self, shape, v, **kw):
        return V(numpy.full(shape, _objects(v), object)) if tape() is not None and not kw else numpy.full(shape, v, **kw)

    def zeros_like(self, a, **kw):
        return V(_objects(numpy.zeros(a.shape))) if tape() is not None and not kw else numpy.zeros_like(a, **kw)

    empty_like = zeros_like

    def asarray(self, a, dtype=None):
        if isinstance(a, V):
            return a
        return V(_nested(a)) if _any_v((a,)) else numpy.asarray(a, dtype)

    def array(self, a, dtype=None):
        if isinstance(a, V):
            return a.copy()
        return V(_nested(a)) if _any_v((a,)) else numpy.array(a, dtype)

    def atleast_1d(self, a):
        return V(numpy.atleast_1d(a.a)) if isinstance(a, V) else numpy.atleast_1d(a)

    def ndim(self, a):
        return a.ndim if isinstance(a, V) else numpy.ndim(a)

    broadcast_to, repeat, tile, swapaxes, stack, concatenate, diag = map(_through, ("broadcast_to", "repeat", "tile", "swapaxes", "stack", "concatenate", "diag"))

    def where(self, c, *ab):
        return _where(c, *ab) if _any_v((c, *ab)) else numpy.where(c, *ab)

    def clip(self, x, lo, hi):
        if not _any_v((x, lo, hi)):
            return numpy.clip(x, lo, hi)
        return _ufunc("minimum", _ufunc("maximum", x, lo), hi)

    def sum(self, a, axis=None, keepdims=False, **kw):
        if isinstance(a, (list, tuple)) and _any_v(a):
            a = self.stack([self.broadcast_to(x, (1,)) if numpy.ndim(x) == 0 else x for x in a])
        if not isinstance(a, V):
            return numpy.sum(a, axis=axis, keepdims=keepdims, **kw)
        if axis is None:
            a, axis = a.ravel(), 0
        axis %= a.ndim
        out = functools.reduce(lambda x, y: x + y, [V(numpy.take(a.a, i, axis)) for i in range(a.shape[axis])])
        return V(numpy.expand_dims(out.a, axis)) if keepdims else out

    def mean(self, a, axis=None):
        if not _any_v((a,)):
            return numpy.mean(a, axis=axis)
        a = self.stack(a) if isinstance(a, (list, tuple)) else a
        return self.sum(a, axis=axis) / a.shape[axis or 0]

    def einsum(self, how, *args):
        if not _any_v(args):
            return numpy.einsum(how, *args)
        takes, gives = how.split("->")
        names = takes.split(",")
        args = [_objects(a) for a in args]
        summed = [c for c in dict.fromkeys("".join(names)) if c not in gives]
        if len(args) == 2 and len(summed) == 1:  # a matrix and what it is applied to
            (n1, n2), c, (a, b) = names, summed[0], args
            if len(n1) >= 2 and len(n2) >= 1 and c in n1[-2:]:
                r = n1[-2:].replace(c, "")
                if n1[-1] != c:
                    a = a.swapaxes(-1, -2)
                left = n1[:-2] or ""
                if gives == left + r and n2 in (left + c, c):
                    b = numpy.broadcast_to(b, a.shape[:-2] + b.shape[-1:]) if n2 == c else b
                    return V(_matmul(V(a), V(b[..., None])).a[..., 0])
        order = gives + "".join(summed)
        size = {c: s for n, a in zip(names, args) for c, s in zip(n, a.shape)}
        out = None
        for n, a in zip(names, args):
            a = a.transpose([n.index(c) for c in order if c in n]).reshape([size[c] if c in n else 1 for c in order])
            out = V(a) if out is None else out * V(a)
        out = V(numpy.broadcast_to(out.a, [size[c] for c in order]))
        for _ in summed:
            out = self.sum(out, axis=-1)
        return out

    def nan_to_num(self, x, **kw):
        if not isinstance(x, V):
            return numpy.nan_to_num(x, **kw)
        return _where(_ufunc("isfinite", x), x, 0.0)

    def outer(self, a, b):
        return a[:, None] * b[None] if _any_v((a, b)) else numpy.outer(a, b)

    def any(self, a):
        return a.any() if isinstance(a, V) else numpy.any(a)

    def cross(self, a, b):
        if not _any_v((a, b)):
            return numpy.cross(a, b)
        a, b = numpy.broadcast_arrays(_objects(a), _objects(b))
        if a.shape == (1, 3):
            return _row(_ACTIVE[-1].block("Cross", 0, [list(a[0]), list(b[0])]))
        x = lambda i, j: V(a[..., i]) * V(b[..., j]) - V(a[..., j]) * V(b[..., i])  # noqa: E731
        return self.stack([x(1, 2), x(2, 0), x(0, 1)], -1)

    class _Linalg:
        def norm(self, a, axis=None, keepdims=False):
            if not isinstance(a, V):
                return numpy.linalg.norm(a, axis=axis, keepdims=keepdims)
            if a.shape == (1, 3) and axis in (1, -1):
                x = numpy.empty((1, 1) if keepdims else 1, object)
                x[...] = _ACTIVE[-1].block("Length", 0, [list(a.a[0])])[0]
                return V(x)
            return _ufunc("sqrt", np.sum(a * a, axis=axis, keepdims=keepdims))

        def inv(self, a):
            if not isinstance(a, V):
                return numpy.linalg.inv(a)
            out = numpy.empty(a.shape, object)
            for i in numpy.ndindex(*a.shape[:-2]):
                m = a.a[i]
                if m.shape == (4, 4) and _is_affine(m):
                    out[i][3] = [0.0, 0.0, 0.0, 1.0]
                    out[i][:3] = _from(_ACTIVE[-1].block("Back12", 0, [_flat(m[:3])]), 4)
                else:
                    raise TypeError(f"the inverse of what is no matrix of three axes and a place: its last row is {m[-1]}")
            return V(out)

        def det(self, a):
            if not isinstance(a, V):
                return numpy.linalg.det(a)
            return _ufunc("add", _ufunc("add", *(a[..., 0, i] * (a[..., 1, (i + 1) % 3] * a[..., 2, (i + 2) % 3] - a[..., 1, (i + 2) % 3] * a[..., 2, (i + 1) % 3]) for i in (0, 1))),
                          a[..., 0, 2] * (a[..., 1, 0] * a[..., 2, 1] - a[..., 1, 1] * a[..., 2, 0]))

        svd = staticmethod(numpy.linalg.svd)

    linalg = _Linalg()
    linalg_norm = linalg.norm


def _nested(a):
    if isinstance(a, V):
        return a.a
    if isinstance(a, (list, tuple)):
        parts = [_nested(x) for x in a]
        return numpy.stack(parts)
    return _objects(a)


np = _Numpy()


# -- the tape --------------------------------------------------------------------------------
class Tape:
    """Steps over one row of doubles. The first of them are the numbers that are known, then the inputs, then what the steps give."""

    def __init__(self):
        self.steps, self.made, self.pool, self.inputs, self.outputs = [], {}, {}, {}, {}
        self.tables = []
        self.count = 0       # places given out: the known ones have theirs below 0 until the program is laid out
        self.fixed = []      # the known numbers

    def __enter__(self):
        _ACTIVE.append(self)
        return self

    def __exit__(self, *_):
        _ACTIVE.remove(self)

    def input(self, name, rest=0.0):
        """A number that is told, at `rest` where nobody tells it."""
        if name not in self.inputs:
            self.inputs[name] = (self.count, float(rest))
            self.count += 1
        out = numpy.empty(1, object)
        out[0] = self.inputs[name][0]
        return V(out)

    def output(self, name, value):
        self.outputs[name] = value

    def lay(self, name, block):
        """An output whose numbers lie in the row one after another, whether they are worked out or known."""
        kind, at = self.place(tuple(x if type(x) is int else float(x) for x in block))
        out = numpy.empty((1, len(block)), object)
        for i in range(len(block)):
            out[0, i] = at + i if kind == "r" else at - i  # the k-th known number is -1 - k
        self.outputs[name] = V(out)

    def table(self, values):
        """Numbers beside the steps, for one that reads a list."""
        self.tables.append(numpy.asarray(values, float))
        return len(self.tables) - 1

    # Known numbers have places of their own: -1 - k is the k-th.
    def known(self, block):
        block = tuple(block)
        if block not in self.pool:
            self.pool[block] = -1 - len(self.fixed)
            self.fixed.extend(block)
        return self.pool[block]

    def place(self, block):
        """Where a block of numbers lies, one after another; those that don't are first brought together."""
        if not any(type(x) is int for x in block):
            return ("k", self.known(block))
        if type(block[0]) is int and all(type(x) is int and x == block[0] + i for i, x in enumerate(block)):
            return ("r", block[0])
        parts = tuple(("r", x) if type(x) is int else ("k", self.known((x,))) for x in block)
        return ("r", self.emit("Pack", 0, parts, len(block))[0])

    def emit(self, op, how, args, gives):
        key = (op, how, args)
        if key not in self.made:
            self.made[key] = self.count
            self.steps.append((op, how, args, self.count, gives))
            self.count += gives
        first = self.made[key]
        return list(range(first, first + gives))

    _GIVES = {"Mul12": 12, "Mul9": 9, "Turn": 3, "Back12": 12, "Cross": 3, "Length": 1}

    def block(self, op, how, blocks, gives=None):
        if not any(type(x) is int for b in blocks for x in b):
            return [float(x) for x in _worked_out(op, how, blocks, gives)]
        if op in ("Mul12", "Mul9"):
            side = {"Mul12": _ONE12, "Mul9": _ONE12[:9]}[op]
            for a, b in (blocks, blocks[::-1]):
                if all(type(x) is not int for x in a) and [float(x) for x in a] == side:
                    return b
        return self.emit(op, how, tuple(self.place(b) for b in blocks), gives or self._GIVES[op])

    def element(self, op, flat):
        n, out = len(flat[0]), [None] * len(flat[0])
        left = []
        for i in range(n):
            x = _simple(op, *(f[i] for f in flat))
            if x is None:
                left.append(i)
            else:
                out[i] = x
        if not left:
            return out
        if len(left) == n and n > 1:
            places = []
            for f in flat:
                if len(set(map(_key, f))) == 1:
                    places.append(("r1", f[0]) if type(f[0]) is int else ("k1", self.known((f[0],))))
                elif all(type(x) is not int for x in f):
                    places.append(("k", self.known(f)))
                elif type(f[0]) is int and all(type(x) is int and x == f[0] + i for i, x in enumerate(f)):
                    places.append(("r", f[0]))
                else:
                    places = None
                    break
            if places and not all(p[0][-1] == "1" for p in places):
                return self.emit(op, n, tuple(places), n)
        for i in left:
            out[i] = self.emit(op, 1, tuple(("r1", f[i]) if type(f[i]) is int else ("k1", self.known((f[i],))) for f in flat), 1)[0]
        return out

    def program(self) -> "Program":
        return Program(self)


def _key(x):
    return (type(x) is int, x)


def _simple(op, *a):
    """What a step comes to that needn't be one: a number, or the place that it would copy."""
    if not any(type(x) is int for x in a):
        with numpy.errstate(all="ignore"):
            return float(_PLAIN[op](*(numpy.float64(x) for x in a)))
    if op == "Mul":
        for x, y in (a, a[::-1]):
            if type(x) is float and x in (0.0, 1.0):
                return 0.0 if x == 0 else y
    elif op == "Add":
        for x, y in (a, a[::-1]):
            if type(x) is float and x == 0:
                return y
    elif op in ("Sub", "Div"):
        if type(a[1]) is float and a[1] == (op == "Div"):
            return a[0]
        if op == "Div" and type(a[0]) is float and a[0] == 0:
            return 0.0
    elif op == "Pow" and type(a[1]) is float and a[1] == 1:
        return a[0]
    elif op == "Select":
        if type(a[0]) is float:
            return a[1] if a[0] else a[2]
        if _key(a[1]) == _key(a[2]):
            return a[1]
    elif op in ("Lt", "Le") and any(type(x) is float and math.isinf(x) for x in a):  # what is worked out never is
        return float((a[0] if type(a[0]) is float else 0.0) < (a[1] if type(a[1]) is float else 0.0))
    elif op in ("Min", "Max") and _key(a[0]) == _key(a[1]):
        return a[0]
    elif op in ("Min", "Max") and any(type(x) is float and math.isinf(x) for x in a):
        x, end = a if type(a[1]) is float else a[::-1]
        return x if (end > 0) == (op == "Min") else end
    elif op == "And":
        for x, y in (a, a[::-1]):
            if type(x) is float and x == 0:
                return 0.0
    elif op == "Or":
        for x, y in (a, a[::-1]):
            if type(x) is float and x:
                return 1.0
    return None


_TAKES = {"Mul12": (12, 12), "Mul9": (9, 9), "Turn": (9, 3), "Back12": (12,), "Cross": (3, 3), "Length": (3,)}
_ONE12 = [1.0, 0, 0, 0, 1, 0, 0, 0, 1, 0, 0, 0]


def _shaped(kind, x):
    """Doubles of a step (their count first, then moments) as the plain form has them."""
    n = x.shape[1]
    if kind == "turn":
        return x.T.reshape(n, 3, 3).swapaxes(1, 2)
    if kind == "matrix":
        M = numpy.zeros((n, 4, 4))
        M[:, 3, 3], M[:, :3] = 1, x.T.reshape(n, 4, 3).swapaxes(1, 2)
        return M
    return x[0] if kind == 1 else x.T


def _doubles(kind, v):
    if kind == "turn":
        return v[:, :3, :3].swapaxes(1, 2).reshape(len(v), 9).T
    if kind == "matrix":
        return v[:, :3].swapaxes(1, 2).reshape(len(v), 12).T
    return v[None] if kind == 1 else v.T


def _plain(op, how, blocks):
    """A step over blocks worked out by its plain form, for moments side by side."""
    n = max(b.shape[1] for b in blocks)
    blocks = [numpy.broadcast_to(b, (len(b), n)) for b in blocks]
    if op in ("Mul12", "Mul9"):
        kind = "turn" if op == "Mul9" else "matrix"
        return _doubles(kind, _shaped(kind, blocks[0]) @ _shaped(kind, blocks[1]))
    if op == "Cross":
        return numpy.cross(blocks[0].T, blocks[1].T).T
    if op == "Length":
        return numpy.linalg.norm(blocks[0], axis=0)[None]
    if op == "Turn":
        return (_shaped("turn", blocks[0]) @ blocks[1].T[:, :, None])[:, :, 0].T
    if op == "Back12":
        return _doubles("matrix", numpy.linalg.inv(_shaped("matrix", blocks[0])))
    if op == "Pack":
        return numpy.concatenate(blocks)
    f, takes, gives = BLOCKS[op]
    options, blocks = list(how or ()), list(blocks)
    args = [options.pop(0) if k == "option" else _shaped(k, blocks.pop(0)) for k in takes]
    got = f(*args)
    many = gives if isinstance(gives, tuple) else (gives,)
    many = [m(*(how or ())) if callable(m) else m for m in many]
    return numpy.concatenate([_doubles(m, numpy.asarray(g)) for m, g in zip(many, got if isinstance(gives, tuple) else (got,))])


def _worked_out(op, how, blocks, gives):
    with plainly():
        return _plain(op, how, [numpy.array(b, float)[:, None] for b in blocks])[:, 0]


class Program:
    """A tape laid out: `numbers` (the known ones, then the inputs at rest), `steps` in order, and where inputs and outputs lie. Steps that no
    output reads are gone."""

    def __init__(self, t: Tape):
        known = len(t.fixed)
        used, need = set(), set()
        shapes = {n: v.a if isinstance(v, V) else _objects(v) for n, v in t.outputs.items()}
        for a in shapes.values():
            need.update(x for x in a.ravel() if type(x) is int)
        by = {}
        for k, (_, _, _, first, gives) in enumerate(t.steps):
            for i in range(gives):
                by[first + i] = k
        todo = [by[x] for x in need if x in by]
        while todo:
            k = todo.pop()
            if k in used:
                continue
            used.add(k)
            _, how, args, _, gives = t.steps[k]
            for kind, at in args:
                if kind[0] == "r":
                    n = 1 if kind == "r1" or t.steps[k][0] == "Pack" else self._width(t.steps[k], args.index((kind, at)))
                    todo += [by[at + i] for i in range(n) if at + i in by]
        place, at = {}, known + len(t.inputs)
        for i, (first, _) in enumerate(t.inputs.values()):
            place[first] = known + i
        self.steps = []
        for k in sorted(used):
            op, how, args, first, gives = t.steps[k]
            for i in range(gives):
                place[first + i] = at + i
            self.steps.append((op, how, [(-1 - p if kind[0] == "k" else place[p], kind[-1] == "1") for kind, p in args], at, gives))
            at += gives
        self.size = at
        self.numbers = numpy.array([*t.fixed, *(rest for _, rest in t.inputs.values())], float)
        self.inputs = {n: known + i for i, n in enumerate(t.inputs)}
        self.outputs = {}
        for n, a in shapes.items():
            out = numpy.empty(a.shape, object)
            out[...] = numpy.array([(place[x] if x >= 0 else -1 - x) if type(x) is int else x for x in a.ravel()] + [None], object)[:-1].reshape(a.shape) if a.ndim else a
            self.outputs[n] = out
        self.tables = t.tables

    def reach(self, places) -> list:
        """The inputs that some numbers of the row come from, by their place among the inputs."""
        first = len(self.numbers) - len(self.inputs)
        starts = [s[3] for s in self.steps]
        seen, out, todo = set(), set(), list(places)
        while todo:
            p = todo.pop()
            if p < len(self.numbers):
                if p >= first:
                    out.add(p - first)
                continue
            k = bisect.bisect_right(starts, p) - 1
            if k in seen:
                continue
            seen.add(k)
            step = self.steps[k]
            for i, (at, one) in enumerate(step[2]):
                n = 1 if one or step[0] == "Pack" else step[4] if step[0] in _PLAIN else self._width(step, i)
                todo += {at, at + n - 1} if n < 3 else range(at, at + n)
        return sorted(out)

    @staticmethod
    def _width(step, i):
        op, how, args, _, gives = step
        if op in _TAKES:
            return _TAKES[op][i]
        if op in BLOCKS:
            return [{"turn": 9, "matrix": 12}.get(k, k) for k in BLOCKS[op][1] if k != "option"][i]
        return how  # elementwise: as many as it gives

    def run(self, inputs: dict, n: int = 1) -> dict:
        """The plain form of the engine's evaluator, for moments side by side: every output by name."""
        R = numpy.empty((self.size, n))
        R[:len(self.numbers)] = self.numbers[:, None]
        for name, v in inputs.items():
            R[self.inputs[name]] = v
        with numpy.errstate(all="ignore"):
            for step in self.steps:
                op, how, args, at, gives = step
                if op in _PLAIN:
                    R[at:at + gives] = _PLAIN[op](*(R[p:p + 1] if one else R[p:p + gives] for p, one in args))
                elif op == "Pack":
                    R[at:at + gives] = R[[p for p, _ in args]]
                else:
                    R[at:at + gives] = _plain(op, how, [R[p:p + self._width(step, i)] for i, (p, _) in enumerate(args)])
        out = {}
        for name, a in self.outputs.items():
            o = numpy.empty((n, *a.shape[1:]))
            for i, x in numpy.ndenumerate(a[0]) if a.ndim > 1 else [((), a[0])]:
                o[(slice(None), *i)] = R[x] if type(x) is int else x
            out[name] = o
        return out


#: The engine's numbers of the steps: schema.ExprOp's, and from 256 on cpp/eval/rig.h RigOp's.
OPS = {n: i for i, n in enumerate("Const Time Param Add Sub Mul Div Neg Pow Sin Cos Tan Asin Acos Atan Atan2 Sinh Cosh Tanh Exp Log Sqrt Abs Floor Ceil Min Max Lt Le Eq Not And Or Select".split())} | {"Mod": 39}
OPS |= {n: 256 + i for i, n in enumerate("Pack Mul12 Mul9 Turn Back12 Cross Length Unit About FromEuler ToEuler ToNearEuler Near FromQuat ToQuat FromAxis Straight Size Volume Split Columns RightAngles Between AlongY Curve Pieces".split())}
_ORDERS = "XYZ", "XZY", "YXZ", "YZX", "ZXY", "ZYX"


def laid_out(p: Program) -> dict:
    """A program as the engine has it: `numbers`, how many of them are `inputs`, `steps` (op, how, count), `args`, `curves` (each with its
    numbers in a row: how many keys, the slopes before and after, then x, y, and a way and eight numbers for each stretch)."""
    steps, args, curves = numpy.zeros((len(p.steps), 3), numpy.uint32), [], {}
    for i, (op, how, operands, _, gives) in enumerate(p.steps):
        way = 0
        if op == "Curve":
            way = curves.setdefault(how[0], len(curves))
        elif op == "RightAngles":
            way = how[0] + 4 * bool(how[1])
        elif op in BLOCKS and how:
            way = _ORDERS.index(how[0]) if isinstance(how[0], str) else int(how[0])
        steps[i] = OPS[op], way, gives
        args += [at | (1 << 31 if one and op not in BLOCKS and op not in _TAKES and op != "Pack" else 0) for at, one in operands]
    return dict(numbers=p.numbers, inputs=len(p.inputs), steps=steps, args=numpy.array(args, numpy.uint32), curves=[c.row() for c in curves])
