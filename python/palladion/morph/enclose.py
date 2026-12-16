"""A sound enclosure of an expression's values while one parameter runs over an interval
(interval arithmetic over ExprIR), for a check that must hold at every instant a
renderer may sample, not at a list of them: a morph's progress anywhere inside a frame,
whatever shutter steps a preset takes there (`Morphing._check_overshoot`).

`enclose(e, lo, hi)` gives `(a, b)` with every value of `e` for `param(0)` in [lo, hi]
inside [a, b], or raises `Unbounded`, naming in an author's words what it does not bound.
It bounds an allow-list (`_ALLOWED`): arithmetic, the operations the library's rate
functions are written in (their `where` and its comparisons included), and a power with a
single exponent. Everything else is refused: an operation off the list (a time, a read of
the scene, a loop, a table, `mod`...), a power whose exponent varies, and an operation
whose argument may leave its domain (a square root of a value that may be negative, a
division by a value that may be 0), where the renderer computes NaN or infinity and no
interval of values follows; and any value that reaches NaN or an infinity, checked after
every op.

The values bound what the renderer computes, op by op in doubles: a sum, difference,
product or quotient is its op of the ends rounded as the renderer rounds it (`_near`:
monotone rounding needs no widening), and a C library function's value is rounded
outward by two units in the last place, which covers either library's error, except
where every library returns it exactly (`_ipow`). A comparison, a domain and a `where`
are decided on these values, so on what the renderer computes there.

Interval arithmetic alone overestimates where a variable is read more than once
(3t² - 2t³ over [0.97, 1] gives up to 1.19), so the derivative is carried too (forward
mode, as an interval; a generalized one at a kink of `abs`, `min` and `max`, which keeps
the mean value theorem; none across a `where` that may switch inside the interval, where
the value may jump): where its sign is known the range is the values at the two ends,
and otherwise the mean value form `f(c) + f'([x])·([x] - c)` narrows the plain one. A
caller narrows further by splitting the interval (`bounded`). These two forms bound the
real function, whose computed value differs from it by its rounding (units in the last
place for a rate function), and a C library's outward rounding can put a value reached
exactly (a rate's 1 at its end) a few units past it: the morph's check counts a progress
within 1e-12 of 0..1 as inside it, which covers both."""

from __future__ import annotations

import math
from fractions import Fraction

from palladion.expr import Expr, Op

_INF = math.inf
_ZERO = (0.0, 0.0)


class Unbounded(Exception):
    """An expression `enclose` does not bound: `words`, what it does, as its author wrote it
    (`"takes a remainder (mod)"`), `without`, the remedy's words for one that does not, and
    `settles`, whether a narrower interval may bound it (an argument that may leave its
    domain over this one may not over a part of it; an operation off the list stays off)."""

    def __init__(self, words: str, without: str, settles: bool = True):
        super().__init__(words)
        self.words, self.without, self.settles = words, without, settles


def _out(lo: float, hi: float, exact_zero: bool = True):
    """[lo, hi] widened by two units in the last place each way; None where it is not a
    pair of numbers in order (a NaN reached). A bound of exactly 0 is kept where it is
    exact wherever computed (`exact_zero`): a sum, difference or product, which the renderer
    rounds as here, and a function that is 0 only at a point every C library returns
    exactly (sin 0, sqrt 0, log 1). Widening such a 0 would let a condition such as `t >= 0`
    at t = 0 go either way, and no splitting would settle it. A function that reaches 0 by
    underflow (exp, pow) passes False: another C library may round that one away from 0."""
    if math.isnan(lo) or math.isnan(hi) or lo > hi:
        return None
    for _ in range(2):
        lo = lo if lo == 0.0 and exact_zero else math.nextafter(lo, -_INF)
        hi = hi if hi == 0.0 and exact_zero else math.nextafter(hi, _INF)
    return lo, hi


def _near(lo: float, hi: float):
    """[lo, hi] as computed, None where it is not a pair of numbers in order: the bound of
    a sum, difference, product or quotient of the ends, which the renderer rounds as here
    (each op in turn, rounded to nearest, no contraction: `cmake/Palladion.cmake`). Rounding
    is monotone, so the rounded op of the ends bounds the rounded op of every value between
    them: no widening, and a value the renderer reaches exactly (1 - 1 = 0 under a square
    root) is bounded exactly."""
    return None if math.isnan(lo) or math.isnan(hi) or lo > hi else (lo, hi)


def _add(a, b, r=_out):
    """a + b; `r` the rounding: outward for a derivative (a real number), `_near` for a value."""
    return None if a is None or b is None else r(a[0] + b[0], a[1] + b[1])


def _sub(a, b, r=_out):
    return None if a is None or b is None else r(a[0] - b[1], a[1] - b[0])


def _neg(a):
    return None if a is None else (-a[1], -a[0])


def _hull(a, b):
    return None if a is None or b is None else (min(a[0], b[0]), max(a[1], b[1]))


def _mul(a, b, r=_out):
    if a is None or b is None:
        return None
    ps = [x * y for x in a for y in b if not ((x == 0 and math.isinf(y)) or (y == 0 and math.isinf(x)))]
    if len(ps) < 4:  # 0 · inf (a derivative's: a value is finite): any value
        return -_INF, _INF
    return r(min(ps), max(ps))


def _div(a, b, r=_out):
    """a / b, each quotient of the ends rounded once, as the renderer's is; a divisor that
    may be 0 is refused (the renderer's infinity or NaN)."""
    if a is None or b is None:
        return None
    if b[0] <= 0 <= b[1]:
        raise Unbounded("divides by a value that may be 0", "divides by no value that may be 0")
    qs = [x / y for x in a for y in b]
    return r(min(qs), max(qs))


def _apply(f, a, increasing=True, domain=(-_INF, _INF), leaves=None, exact_zero=True):
    """A monotone function over `a`, which must lie inside its domain: an argument that may
    leave it is refused (`leaves`, the `Unbounded` that names it), as the renderer computes
    NaN there, which no interval of values follows. An overflow raises (`_walk` refuses it)."""
    if a is None:
        return None
    if a[0] < domain[0] or a[1] > domain[1]:
        raise leaves
    lo, hi = f(a[0]), f(a[1])
    return _out(lo, hi, exact_zero) if increasing else _out(hi, lo, exact_zero)


def _periodic(f, a, peak, trough):
    """sin or cos over `a`: its ends, and 1 or -1 where a peak or trough lies inside."""
    if a is None:
        return None
    if a[1] - a[0] >= 2 * math.pi or max(abs(a[0]), abs(a[1])) > 1e6:
        return -1.0, 1.0  # past 1e6 the peaks' places below are off by more than 1e-10 rad

    def inside(phase):
        return phase + 2 * math.pi * math.ceil((a[0] - phase) / (2 * math.pi)) <= a[1]
    vals = [f(a[0]), f(a[1])]
    got = _out(-1.0 if inside(trough) else min(vals), 1.0 if inside(peak) else max(vals))
    return None if got is None else (max(got[0], -1.0), min(got[1], 1.0))


def _ipow(a, n: int):
    """a ** n for a whole n, the C library's pow at the ends (Python's float ** int calls
    it, as the renderer does), each widened by two units in the last place unless it is the
    exact power: a C library within 1 unit of the true value returns a representable one
    exactly (pow(1, 2) = 1, which `1 - t ** 2` under a square root needs), and one that
    underflows to 0 is widened."""
    if a is None:
        return None
    if n == 0:
        return 1.0, 1.0
    if n < 0:  # the renderer's one rounding of pow(x, n) lies within this outward quotient
        return _div((1.0, 1.0), _ipow(a, -n))

    def end(x, up: bool) -> float:
        v = x ** n
        if n <= 64 and Fraction(x) ** n == Fraction(v):
            return v
        return math.nextafter(math.nextafter(v, _INF if up else -_INF), _INF if up else -_INF)
    if n % 2 or a[0] >= 0:
        return end(a[0], False), end(a[1], True)
    if a[1] <= 0:
        return end(a[1], False), end(a[0], True)
    return 0.0, max(end(a[0], True), end(a[1], True))  # 0 at 0: pow(0, n) is 0 in every library


def _pow(a, b):
    """`a ** b` for a single exponent `b`: any base for a whole one; a base that cannot be
    negative (nor 0, for an exponent below 0) for another. An exponent that varies is
    refused: a negative base gives NaN at most exponents and a number at whole ones, which
    no monotone rule follows."""
    if a is None or b is None:
        return None
    if b[0] != b[1]:
        raise Unbounded("raises to a power whose exponent varies", "raises to no power whose exponent varies")
    if float(b[0]).is_integer():
        return _ipow(a, int(b[0]))
    if a[0] < 0 or (a[0] == 0 and b[0] < 0):
        raise Unbounded("takes a fractional power of a value that may be negative",
                        "takes no fractional power of a value that may be negative")
    y = b[0]

    def end(x, up: bool) -> float:
        v = x ** y
        if x == 1.0 or (x == 0.0 and y > 0):  # pow(1, y) = 1, pow(+0, y > 0) = +0 (C11 F.10.4.4)
            return v
        return math.nextafter(math.nextafter(v, _INF if up else -_INF), _INF if up else -_INF)
    return (end(a[0], False), end(a[1], True)) if y > 0 else (end(a[1], False), end(a[0], True))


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


_ALL, _UNIT = (-_INF, _INF), (-1.0, 1.0)


def _leaves(name: str, domain: str):
    return Unbounded(f"takes {name} of a value that may be {domain}", f"takes no {name} of a value that may be {domain}")


def _derivative_unknown(v):
    """The derivative of an op whose own is unbounded where its argument reaches its
    domain's end (an arcsine's at 1): not carried, which loses only the narrowing."""
    return None


# by op: the value's function, whether it increases, its domain, the refusal where its
# argument may leave it, and its derivative (an interval of the argument's interval, or None)
_MONOTONE = {
    Op.Exp: (math.exp, True, _ALL, None, lambda v: _apply(math.exp, v, exact_zero=False)),
    Op.Tanh: (math.tanh, True, _ALL, None, lambda v: _sub((1.0, 1.0), _ipow(_apply(math.tanh, v), 2))),
    Op.Atan: (math.atan, True, _ALL, None, lambda v: _div((1.0, 1.0), _add((1.0, 1.0), _ipow(v, 2)))),
    Op.Sinh: (math.sinh, True, _ALL, None, _cosh),
    Op.Sqrt: (math.sqrt, True, (0.0, _INF), _leaves("a square root", "negative"),
              lambda v: _div((0.5, 0.5), _apply(math.sqrt, v, domain=(0.0, _INF))) if v[0] > 0 else None),
    Op.Log: (math.log, True, (math.ulp(0.0), _INF), _leaves("a logarithm", "0 or below"),
             lambda v: _div((1.0, 1.0), v)),
    Op.Asin: (math.asin, True, _UNIT, _leaves("an arcsine", "outside -1 to 1"), _derivative_unknown),
    Op.Acos: (math.acos, False, _UNIT, _leaves("an arccosine", "outside -1 to 1"), _derivative_unknown),
}

# The operations off the allow-list, as an author meets them: what the rate function does, and
# the remedy's words for one that does not.
_OFF_LIST = {
    Op.Time: ("reads the scene's time", "reads no time"),
    Op.Read: ("reads a value of the scene (a tracker, a property)", "reads no value of the scene"),
    Op.RuntimeInput: ("reads a runtime input", "reads no runtime input"),
    Op.LoopIndex: ("runs a loop", "runs no loop"), Op.LoopState: ("runs a loop", "runs no loop"),
    Op.Loop: ("runs a loop", "runs no loop"), Op.LoopResult: ("runs a loop", "runs no loop"),
    Op.Sampled: ("reads a sampled table", "reads no sampled table"),
    Op.Mod: ("takes a remainder (mod)", "takes no remainder"), Op.Atan2: ("takes an atan2", "takes no atan2"),
    Op.Tan: ("takes a tangent", "takes no tangent"), Op.Floor: ("rounds down (floor)", "does not round down"),
    Op.Ceil: ("rounds up (ceil)", "does not round up"),
}
_ALLOWED = frozenset({Op.Const, Op.Param, Op.Add, Op.Sub, Op.Mul, Op.Div, Op.Neg, Op.Abs, Op.Min, Op.Max, Op.Pow,
                      Op.Sin, Op.Cos, Op.Cosh, Op.Select, Op.Lt, Op.Le, Op.Eq, Op.Not, Op.And, Op.Or, *_MONOTONE})


def _walk(e: Expr, lo: float, hi: float, derivative: bool):
    """`(value, derivative)` enclosures of `e` over [lo, hi]: the derivative None where it
    is not carried (`derivative` False) or not known (a possible jump)."""
    memo: dict[int, tuple] = {}

    def go(x: Expr):
        got = memo.get(id(x))
        if got is None:
            got = memo[id(x)] = checked(x)
        return got

    def checked(x: Expr):
        """`rule(x)`, checked after every op: a value that is not an ordered pair of numbers
        (a NaN from inf - inf, 0 · inf, an overflow met by a subtraction), or that reaches
        an infinity, is refused here, whichever admitted op made it, so none reaches a
        comparison (where the renderer reads NaN as true); a derivative that is not one is
        dropped (it only narrows)."""
        v, d = rule(x)
        if v is None or math.isnan(v[0]) or math.isnan(v[1]) or v[0] > v[1]:
            raise Unbounded("reaches a value that is not a number (an infinity met by another, or a NaN)",
                            "stays within finite numbers")
        if math.isinf(v[0]) or math.isinf(v[1]):  # where the next op may meet it with another (inf - inf)
            raise Unbounded("reaches a value past what a number holds (an infinity)", "stays within finite numbers")
        if d is not None and (math.isnan(d[0]) or math.isnan(d[1]) or d[0] > d[1]):
            d = None
        return v, d

    def slope(fn):
        """A derivative's enclosure, None where its own arithmetic is not bounded (a power's
        at 0, where the value is): the derivative only narrows, so the value still stands."""
        try:
            return fn()
        except Unbounded:
            return None

    def rule(x: Expr):
        op = x.op
        if op not in _ALLOWED or (op == Op.Param and x.index != 0):
            words = _OFF_LIST.get(op, (f"uses an operation the build does not bound ({op})", "uses no such operation"))
            raise Unbounded(*words, settles=False)
        if op == Op.Const:
            if math.isnan(x.value) or math.isinf(x.value):
                raise Unbounded("holds a constant that is not a finite number", "holds only finite numbers",
                                settles=False)
            return (x.value, x.value), _ZERO
        if op == Op.Param:
            return (lo, hi), (1.0, 1.0)
        if op == Op.Select:
            c = _bool(go(x.args[0])[0])  # three-valued: always, never, or either
            if c != _ZERO and c != (1.0, 1.0):  # either: the hull of both branches, as it may switch inside
                return _hull(go(x.args[1])[0], go(x.args[2])[0]), None  # and may jump: no derivative
            return go(x.args[1] if c == (1.0, 1.0) else x.args[2])
        args = [go(a) for a in x.args]
        vs = [v for v, _ in args]
        ds = [d for _, d in args] if derivative else [None] * len(args)
        a, da = vs[0], ds[0]
        if op == Op.Add:
            return _add(*vs, r=_near), _add(*ds)
        if op == Op.Sub:
            return _sub(*vs, r=_near), _sub(*ds)
        if op == Op.Mul:
            return _mul(*vs, r=_near), _add(_mul(ds[0], vs[1]), _mul(vs[0], ds[1]))
        if op == Op.Div:
            v = _div(*vs, r=_near)
            return v, slope(lambda: _div(_sub(ds[0], _mul(v, ds[1])), vs[1]))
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
            v = _pow(a, vs[1])  # a single exponent (else refused)
            n = vs[1][0]
            return v, (_ZERO if n == 0 else slope(lambda: _mul(_mul((n, n), _pow(a, (n - 1, n - 1))), da)))
        if op == Op.Sin:
            return (_periodic(math.sin, a, math.pi / 2, -math.pi / 2),
                    _mul(_periodic(math.cos, a, 0.0, math.pi), da))
        if op == Op.Cos:
            return (_periodic(math.cos, a, 0.0, math.pi),
                    _neg(_mul(_periodic(math.sin, a, math.pi / 2, -math.pi / 2), da)))
        if op == Op.Cosh:
            return _cosh(a), _mul(_apply(math.sinh, a), da)
        if op in _MONOTONE:
            f, up, domain, leaves, dfn = _MONOTONE[op]
            v = _apply(f, a, up, domain, leaves, exact_zero=op != Op.Exp)
            return v, (slope(lambda: _mul(dfn(a), da)) if da is not None else None)
        if op in (Op.Lt, Op.Le, Op.Eq):
            return _compare(op, *vs), None
        if op == Op.Not:  # three-valued: either stays either
            b = _bool(a)
            return (1.0 - b[1], 1.0 - b[0]), None
        if op in (Op.And, Op.Or):  # three-valued: never & either is never, always | either is always
            p, q = _bool(a), _bool(vs[1])
            pick = min if op == Op.And else max
            return (pick(p[0], q[0]), pick(p[1], q[1])), None
        raise Unbounded(f"uses an operation the build does not bound ({op})", "uses no such operation", settles=False)

    try:
        return go(e)
    except (ValueError, OverflowError, ZeroDivisionError):
        raise Unbounded("reaches a value past what a number holds (an infinity)", "stays within finite numbers") from None


def enclose(e: Expr, lo: float, hi: float):
    """`(a, b)` enclosing `e` for `param(0)` over [lo, hi] (the module's docstring); raises
    `Unbounded` where `e` is not bounded there."""
    v, d = _walk(e, lo, hi, True)
    if d is None or lo == hi:
        return v
    if d[0] >= 0 or d[1] <= 0:  # monotone: its values at the ends (a subset's walk: bounded too)
        a, b = _walk(e, lo, lo, False)[0], _walk(e, hi, hi, False)[0]
        return max(v[0], min(a[0], b[0])), min(v[1], max(a[1], b[1]))
    c = lo + (hi - lo) / 2
    mean = _add(_walk(e, c, c, False)[0], _mul(d, _out(lo - c, hi - c)))
    if mean is None or math.isnan(mean[0]) or math.isnan(mean[1]):
        return v
    return max(v[0], mean[0]), min(v[1], mean[1])


# How many enclosures one span may take before what is left unproved is refused: a bound on
# the compile's time where a rate function keeps the enclosure from closing on its values.
BUDGET = 8192


def bounded(e: Expr, lo: float, hi: float, accept, depth: int = 48, budget: list | None = None):
    """None where `accept(a, b)` holds for an enclosure of `e` over every piece of [lo, hi]
    after splitting it in halves (at most `depth` times along any branch, and `BUDGET`
    enclosures in all, and none past an `Unbounded` no narrower piece settles); else
    `(lo, hi, enclosure, unbounded)` of the first piece it does not hold for: its
    enclosure, or None with the `Unbounded` that refused it."""
    budget = [BUDGET] if budget is None else budget
    budget[0] -= 1
    try:
        got, why = enclose(e, lo, hi), None
    except Unbounded as refused:
        got, why = None, refused
    if got is not None and accept(*got):
        return None
    mid = lo + (hi - lo) / 2
    if depth <= 0 or budget[0] <= 0 or not lo < mid < hi or (why is not None and not why.settles):
        return lo, hi, got, why
    return bounded(e, lo, mid, accept, depth - 1, budget) or bounded(e, mid, hi, accept, depth - 1, budget)
