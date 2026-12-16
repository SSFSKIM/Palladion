"""A sound enclosure of an expression's values while one parameter runs over an interval
(interval arithmetic over ExprIR), for a check that must hold at every instant a
renderer may sample, not at a list of them: a morph's progress anywhere inside a frame,
whatever shutter steps a preset takes there (`Morphing._check_overshoot`).

`enclose(e, lo, hi)` gives `(a, b)` with every value of `e` for `param(0)` in [lo, hi]
inside [a, b], or None where an operation it does not bound is reached (a read, a time,
a loop, a table: `unbounded_ops`), which a caller takes as unbounded. Every bound is
rounded outward by two units in the last place, which covers the C library's error on
the functions it calls.

Interval arithmetic alone overestimates where a variable is read more than once
(3t² - 2t³ over [0.97, 1] gives up to 1.19), so the derivative is carried too (forward
mode, as an interval; a generalized one at a kink of `abs`, `min` and `max`, which keeps
the mean value theorem; none across a `where` that may switch inside the interval, where
the value may jump): where its sign is known the range is the values at the two ends,
and otherwise the mean value form `f(c) + f'([x])·([x] - c)` narrows the plain one. A
caller narrows further by splitting the interval (`bounded`). Its outward rounding can
put a value reached exactly (a rate's 1 at its end) a few units in the last place past it;
the morph's check counts a progress within 1e-12 of 0..1 as inside it."""

from __future__ import annotations

import math

from palladion.expr import Expr, Op

_INF = math.inf
_ZERO = (0.0, 0.0)


def _out(lo: float, hi: float):
    """[lo, hi] widened by two units in the last place each way, a bound of exactly 0 kept
    (a sum, difference or product is 0 only where it is exact; a libm result or an
    underflow rounded to 0 is off by less than the smallest normal number); None where it
    is not a pair of numbers in order (a NaN reached). Widening a 0 would let a condition
    such as `t >= 0` at t = 0 go either way, and no splitting would settle it."""
    if math.isnan(lo) or math.isnan(hi) or lo > hi:
        return None
    for _ in range(2):
        lo = lo if lo == 0.0 else math.nextafter(lo, -_INF)
        hi = hi if hi == 0.0 else math.nextafter(hi, _INF)
    return lo, hi


def _add(a, b):
    return None if a is None or b is None else _out(a[0] + b[0], a[1] + b[1])


def _sub(a, b):
    return None if a is None or b is None else _out(a[0] - b[1], a[1] - b[0])


def _neg(a):
    return None if a is None else (-a[1], -a[0])


def _hull(a, b):
    return None if a is None or b is None else (min(a[0], b[0]), max(a[1], b[1]))


def _mul(a, b):
    if a is None or b is None:
        return None
    ps = [x * y for x in a for y in b if not ((x == 0 and math.isinf(y)) or (y == 0 and math.isinf(x)))]
    if len(ps) < 4:  # 0 · inf: any value
        return -_INF, _INF
    return _out(min(ps), max(ps))


def _div(a, b):
    if a is None or b is None or b[0] <= 0 <= b[1]:
        return None  # a divisor that may be 0: unbounded (or a pole)
    return _mul(a, _out(1 / b[1], 1 / b[0]))


def _apply(f, a, increasing=True, domain=(-_INF, _INF)):
    """A monotone function over `a`, cut to its domain: a value outside it is NaN where it
    is evaluated, which is no value to bound (a branch a `where` does not take, or an
    interval widened by rounding past the domain's end)."""
    if a is None:
        return None
    a = (max(a[0], domain[0]), min(a[1], domain[1]))
    if a[0] > a[1]:
        return None
    try:
        lo, hi = f(a[0]), f(a[1])
    except (ValueError, OverflowError):
        return None
    return _out(lo, hi) if increasing else _out(hi, lo)


def _periodic(f, a, peak, trough):
    """sin or cos over `a`: its ends, and 1 or -1 where a peak or trough lies inside."""
    if a is None:
        return None
    if a[1] - a[0] >= 2 * math.pi or math.isinf(a[0]) or math.isinf(a[1]):
        return -1.0, 1.0

    def inside(phase):
        return phase + 2 * math.pi * math.ceil((a[0] - phase) / (2 * math.pi)) <= a[1]
    vals = [f(a[0]), f(a[1])]
    got = _out(-1.0 if inside(trough) else min(vals), 1.0 if inside(peak) else max(vals))
    return None if got is None else (max(got[0], -1.0), min(got[1], 1.0))


def _ipow(a, n: int):
    if a is None:
        return None
    if n == 0:
        return 1.0, 1.0
    if n < 0:
        return _div((1.0, 1.0), _ipow(a, -n))

    def f(x):
        return x ** n
    if n % 2 or a[0] >= 0:
        return _apply(f, a)
    if a[1] <= 0:
        return _apply(f, a, increasing=False)
    return _out(0.0, max(a[0] ** n, a[1] ** n))


def _pow(a, b):
    if a is None or b is None:
        return None
    if b[0] == b[1] and float(b[0]).is_integer():
        return _ipow(a, int(b[0]))
    a = (max(a[0], 0.0), a[1])  # a fractional power of a negative value is NaN: no value to bound
    if a[0] > a[1] or (a[0] == 0 and b[0] <= 0):
        return None
    ends = [x ** y for x in a for y in b]
    return _out(min(ends), max(ends))  # x^y is monotone in each argument for x >= 0


def _compare(op, a, b):
    """A condition over the interval: (1, 1) always, (0, 0) never, (0, 1) either."""
    if op == Op.Lt:
        yes, no = a[1] < b[0], a[0] >= b[1]
    elif op == Op.Le:
        yes, no = a[1] <= b[0], a[0] > b[1]
    else:  # Eq
        yes, no = a[0] == a[1] == b[0] == b[1], a[1] < b[0] or b[1] < a[0]
    return (1.0, 1.0) if yes else _ZERO if no else (0.0, 1.0)


def _bool(a):
    return (1.0, 1.0) if a[0] > 0 or a[1] < 0 else _ZERO if a == _ZERO else (0.0, 1.0)


def _cosh(a):
    if a is None:
        return None
    top = max(math.cosh(a[0]), math.cosh(a[1]))
    return _out(1.0 if a[0] <= 0 <= a[1] else min(math.cosh(a[0]), math.cosh(a[1])), top)


def _root_of_one_minus_square(v):
    return _apply(math.sqrt, _sub((1.0, 1.0), _ipow(v, 2)), domain=(0.0, _INF))


_ALL, _UNIT = (-_INF, _INF), (-1.0, 1.0)
# by op: the value's function, whether it increases, its domain, and its derivative (an
# interval of the argument's interval)
_MONOTONE = {
    Op.Exp: (math.exp, True, _ALL, lambda v: _apply(math.exp, v)),
    Op.Log: (math.log, True, (math.ulp(0.0), _INF), lambda v: _div((1.0, 1.0), v)),
    Op.Sqrt: (math.sqrt, True, (0.0, _INF), lambda v: _div((0.5, 0.5), _apply(math.sqrt, v, domain=(0.0, _INF)))),
    Op.Tanh: (math.tanh, True, _ALL, lambda v: _sub((1.0, 1.0), _ipow(_apply(math.tanh, v), 2))),
    Op.Atan: (math.atan, True, _ALL, lambda v: _div((1.0, 1.0), _add((1.0, 1.0), _ipow(v, 2)))),
    Op.Sinh: (math.sinh, True, _ALL, _cosh),
    Op.Asin: (math.asin, True, _UNIT, lambda v: _div((1.0, 1.0), _root_of_one_minus_square(v))),
    Op.Acos: (math.acos, False, _UNIT, lambda v: _neg(_div((1.0, 1.0), _root_of_one_minus_square(v)))),
}

_UNBOUNDED_OPS = (Op.Time, Op.RuntimeInput, Op.Read, Op.LoopIndex, Op.LoopState, Op.Loop, Op.LoopResult,
                  Op.Sampled, Op.Mod, Op.Atan2, Op.Tan)


def _walk(e: Expr, lo: float, hi: float, derivative: bool):
    """`(value, derivative)` enclosures of `e` over [lo, hi]: the derivative None where it
    is not carried (`derivative` False) or not known (a possible jump)."""
    memo: dict[int, tuple] = {}

    def go(x: Expr):
        got = memo.get(id(x))
        if got is None:
            got = memo[id(x)] = rule(x)
        return got

    def rule(x: Expr):
        op = x.op
        if op == Op.Const:
            return ((x.value, x.value) if not math.isnan(x.value) else None), _ZERO
        if op == Op.Param:
            return ((lo, hi) if x.index == 0 else None), (1.0, 1.0)
        if op == Op.Select:
            c = go(x.args[0])[0]
            if c is None:
                return None, None
            c = _bool(c)
            if c != _ZERO and c != (1.0, 1.0):
                return _hull(go(x.args[1])[0], go(x.args[2])[0]), None  # may switch inside: may jump
            return go(x.args[1] if c == (1.0, 1.0) else x.args[2])
        if op in _UNBOUNDED_OPS:
            return None, None
        args = [go(a) for a in x.args]
        vs = [v for v, _ in args]
        ds = [d for _, d in args] if derivative else [None] * len(args)
        if any(v is None for v in vs):
            return None, None
        a, da = vs[0], ds[0]
        if op == Op.Add:
            return _add(*vs), _add(*ds)
        if op == Op.Sub:
            return _sub(*vs), _sub(*ds)
        if op == Op.Mul:
            return _mul(*vs), _add(_mul(ds[0], vs[1]), _mul(vs[0], ds[1]))
        if op == Op.Div:
            v = _div(*vs)
            return v, _div(_sub(ds[0], _mul(v, ds[1])), vs[1])
        if op == Op.Neg:
            return _neg(a), _neg(da)
        if op == Op.Abs:
            v = (0.0 if a[0] <= 0 <= a[1] else min(abs(a[0]), abs(a[1])), max(abs(a[0]), abs(a[1])))
            return v, (da if a[0] >= 0 else _neg(da) if a[1] <= 0 else _hull(da, _neg(da)))
        if op in (Op.Min, Op.Max):
            b, db = vs[1], ds[1]
            pick = min if op == Op.Min else max
            first = (a[1] <= b[0]) if op == Op.Min else (a[0] >= b[1])
            second = (b[1] <= a[0]) if op == Op.Min else (b[0] >= a[1])
            return (pick(a[0], b[0]), pick(a[1], b[1])), (da if first else db if second else _hull(da, db))
        if op == Op.Pow:
            b, db = vs[1], ds[1]
            v = _pow(a, b)
            if b[0] == b[1]:  # x^n: n x^(n-1) x'
                n = b[0]
                d = _mul(_mul((n, n), _pow(a, (n - 1, n - 1))), da) if n != 0 else _ZERO
            elif a[0] == a[1] and a[0] > 0:  # c^y: c^y ln c y'
                d = _mul(_mul(v, _out(math.log(a[0]), math.log(a[0]))), db)
            else:
                d = None
            return v, d
        if op == Op.Sin:
            return (_periodic(math.sin, a, math.pi / 2, -math.pi / 2),
                    _mul(_periodic(math.cos, a, 0.0, math.pi), da))
        if op == Op.Cos:
            return (_periodic(math.cos, a, 0.0, math.pi),
                    _neg(_mul(_periodic(math.sin, a, math.pi / 2, -math.pi / 2), da)))
        if op == Op.Cosh:
            return _cosh(a), _mul(_apply(math.sinh, a), da)
        if op in _MONOTONE:
            f, up, domain, dfn = _MONOTONE[op]
            return _apply(f, a, up, domain), (_mul(dfn(a), da) if da is not None else None)
        if op in (Op.Floor, Op.Ceil):
            f = math.floor if op == Op.Floor else math.ceil
            v = _apply(f, a)
            return v, (_ZERO if v is not None and f(a[0]) == f(a[1]) else None)
        if op in (Op.Lt, Op.Le, Op.Eq):
            return _compare(op, *vs), None
        if op == Op.Not:
            b = _bool(a)
            return (1.0 - b[1], 1.0 - b[0]), None
        if op in (Op.And, Op.Or):
            p, q = _bool(a), _bool(vs[1])
            pick = min if op == Op.And else max
            return (pick(p[0], q[0]), pick(p[1], q[1])), None
        return None, None

    try:
        return go(e)
    except (ValueError, OverflowError, ZeroDivisionError, TypeError):
        return None, None


def enclose(e: Expr, lo: float, hi: float):
    """`(a, b)` enclosing `e` for `param(0)` over [lo, hi] (the module's docstring), or None."""
    v, d = _walk(e, lo, hi, True)
    if v is None or d is None or lo == hi:
        return v
    if d[0] >= 0 or d[1] <= 0:  # monotone: its values at the ends
        a, b = _walk(e, lo, lo, False)[0], _walk(e, hi, hi, False)[0]
        if a is not None and b is not None:
            return max(v[0], min(a[0], b[0])), min(v[1], max(a[1], b[1]))
    c = lo + (hi - lo) / 2
    at = _walk(e, c, c, False)[0]
    mean = _add(at, _mul(d, _out(lo - c, hi - c))) if at is not None else None
    return v if mean is None else (max(v[0], mean[0]), min(v[1], mean[1]))


# The operations `enclose` does not bound, as an author meets them: what the rate function does,
# and the remedy's words for one that does not.
_UNBOUNDED = {
    Op.Time: ("reads the scene's time", "reads no time"),
    Op.Read: ("reads a value that follows something (a tracker, a property)", "reads no such value"),
    Op.RuntimeInput: ("reads a runtime input", "reads no runtime input"),
    Op.Loop: ("runs a loop", "runs no loop"), Op.LoopResult: ("runs a loop", "runs no loop"),
    Op.Sampled: ("reads a sampled table", "reads no sampled table"),
    Op.Mod: ("takes a remainder (mod)", "takes no remainder"), Op.Atan2: ("takes an atan2", "takes no atan2"),
    Op.Tan: ("takes a tangent", "takes no tangent"),
}


def unbounded_ops(e: Expr) -> list[tuple[str, str]]:
    """The operations of `e` that `enclose` does not bound (`_UNBOUNDED`'s words), each once,
    in the order a walk from `e` meets them."""
    out, seen, stack = [], set(), [e]
    while stack:
        x = stack.pop()
        if id(x) in seen:
            continue
        seen.add(id(x))
        words = _UNBOUNDED.get(x.op)
        if words is not None and words not in out:
            out.append(words)
        stack.extend(x.args)
    return out


# How many enclosures one span may take before what is left unproved is refused: a bound on
# the compile's time where a rate function keeps the enclosure from closing on its values.
BUDGET = 8192


def bounded(e: Expr, lo: float, hi: float, accept, depth: int = 48, budget: list | None = None):
    """None where `accept(a, b)` holds for an enclosure of `e` over every piece of [lo, hi]
    after splitting it in halves (at most `depth` times along any branch, and `BUDGET`
    enclosures in all); else the `(lo, hi, enclosure)` of the first piece it does not hold
    for (its enclosure None where `e` is not bounded there)."""
    budget = [BUDGET] if budget is None else budget
    budget[0] -= 1
    got = enclose(e, lo, hi)
    if got is not None and accept(*got):
        return None
    mid = lo + (hi - lo) / 2
    if depth <= 0 or budget[0] <= 0 or (got is None and unbounded_ops(e)) or not lo < mid < hi:
        return lo, hi, got
    return bounded(e, lo, mid, accept, depth - 1, budget) or bounded(e, mid, hi, accept, depth - 1, budget)
