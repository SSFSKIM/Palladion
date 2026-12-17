"""The proof behind `morphing.LIBRARY_RATES`: a library rate function, as the renderer
computes it, stays within a bound for every argument a pair's clock can give it (`prove`).

The renderer evaluates a rate's expression op by op in doubles: scalar, rounded to
nearest, no contraction (`cmake/Palladion.cmake`), and a C library within 2 units in the
last place for exp, sin, cos and pow. Over a piece [lo, hi] of the argument each node of
the expression carries:

- `v`, an interval holding every value the renderer computes there. A sum, difference,
  product, quotient or square root is its op of the ends of its operands' `v`, rounded to
  nearest as the renderer rounds it: rounding is monotone, so that bounds every rounded op
  between. A C library function's is widened by 2 units in the last place, except a power
  C's Annex F fixes (pow(1, y) = 1, pow(0, y) = 0).
- where it is known, the real function `g` the node computes without rounding (each
  `where` taking the branch its condition takes in doubles over the whole piece): `r`, an
  outward enclosure of `g` over the piece; `e`, a bound on |computed - g| over the piece
  (forward error analysis: a unit roundoff of 2^-53 per op and 2^-1074 for an underflow,
  4 units for a library function); and `d`, an outward enclosure of g' (None where not
  known).

At the root the computed values lie in `v`, and in the narrowed `g` widened by `e`: where
`d` has one sign, g is monotone over the piece and lies between its values at the ends;
otherwise the mean value form g(c) + d·([lo, hi] - c) holds. Rounding enters the narrowing
only through `e`, so an expression whose computed value strays from `g` (a cancellation,
`((2^52 + u) - 2^52) - u`) widens with it. A `where` whose condition the piece leaves
undecided takes the hull of both branches' `v`, with no `g`. An op not listed here, or a
domain the computed argument may leave (a square root of a value that may be negative, a
division by one that may be 0), raises `Unproved`.
"""

from __future__ import annotations

import math
import struct
import sys

from palladion.expr import Expr, Op

U = 2.0 ** -53  # unit roundoff
ETA = 2.0 ** -1074  # an underflow's absolute error
_INF = math.inf
# the regions of the argument: below 0, the unit interval, above 1 (a pair's clock with a lag
# gives any finite argument; a library rate is 0 or 1 outside the unit interval by its wrapper)
REGIONS = ((-sys.float_info.max, -ETA), (0.0, 1.0), (math.nextafter(1.0, 2.0), sys.float_info.max))


class Unproved(Exception):
    pass


def _dn(x: float, k: int = 1) -> float:
    for _ in range(k):
        x = math.nextafter(x, -_INF)
    return x


def _up(x: float, k: int = 1) -> float:
    for _ in range(k):
        x = math.nextafter(x, _INF)
    return x


def _out(lo: float, hi: float, k: int = 1):
    """A real enclosure from floats each within half a unit (k = 1) or two units (k = 2) of
    the real ends."""
    return _dn(lo, k), _up(hi, k)


def _mag(i) -> float:
    return max(abs(i[0]), abs(i[1]))


def _low(i) -> float:
    """min |x| over i (0 where it holds 0)."""
    return 0.0 if i[0] <= 0.0 <= i[1] else min(abs(i[0]), abs(i[1]))


def _sum_up(*xs: float) -> float:
    s = 0.0
    for x in xs:
        s = _up(s + x)
    return s


def _prod_up(*xs: float) -> float:
    p = 1.0
    for x in xs:
        p = _up(p * x)
    return p


def _ordinal(x: float) -> int:
    """x's place among the doubles, in order."""
    i = struct.unpack("<q", struct.pack("<d", x))[0]
    return i if i >= 0 else -(i & 0x7FFFFFFFFFFFFFFF)


def _doubles(i, cap: int):
    """The doubles in the interval i, where there are at most `cap` of them; else None."""
    if _ordinal(i[1]) - _ordinal(i[0]) >= cap:
        return None
    out, x = [], i[0]
    while x <= i[1]:
        out.append(x)
        x = math.nextafter(x, _INF)
    return out


def _corners(f, a, b):
    vals = [f(x, y) for x in a for y in b]
    return min(vals), max(vals)


def _hull(a, b):
    return min(a[0], b[0]), max(a[1], b[1])


def _iadd(a, b):
    return None if a is None or b is None else _out(a[0] + b[0], a[1] + b[1])


def _isub(a, b):
    return None if a is None or b is None else _out(a[0] - b[1], a[1] - b[0])


def _imul(a, b):
    return None if a is None or b is None else _out(*_corners(lambda x, y: x * y, a, b))


def _idiv(a, b):
    if a is None or b is None or b[0] <= 0.0 <= b[1]:
        return None
    return _out(*_corners(lambda x, y: x / y, a, b))


def _ineg(a):
    return None if a is None else (-a[1], -a[0])


def _ipow_real(a, n: int):
    """An outward enclosure of x^n over a (Python's float ** int: within 1 unit)."""
    if n == 0:
        return 1.0, 1.0
    ends = [x ** n for x in a]
    if n % 2 == 0 and a[0] < 0.0 < a[1]:
        return 0.0, _up(max(ends), 2)
    return _out(min(ends), max(ends), 2)


def _periodic(f, a, peak: float, trough: float):
    """sin or cos over a, widened 2 units: its ends, and 1 or -1 where a peak or trough lies
    inside (the whole of -1..1 past 1e6, where the peaks' places below drift)."""
    if a[1] - a[0] >= 2 * math.pi or _mag(a) > 1e6:
        return -1.0, 1.0

    def inside(phase):
        return phase + 2 * math.pi * math.ceil((a[0] - phase) / (2 * math.pi)) <= a[1]
    vals = [f(a[0]), f(a[1])]
    lo = -1.0 if inside(trough) else _dn(min(vals), 2)
    hi = 1.0 if inside(peak) else _up(max(vals), 2)
    return max(lo, -1.0), min(hi, 1.0)


class _N:
    """A node over a piece: `v` (computed values), and `r`, `e`, `d` (the real function's
    enclosure, the rounding's bound, the derivative's), None where not known."""

    __slots__ = ("v", "r", "e", "d")

    def __init__(self, v, r=None, e=None, d=None):
        if math.isnan(v[0]) or math.isnan(v[1]) or v[0] > v[1] or math.isinf(v[0]) or math.isinf(v[1]):
            raise Unproved("a value that is not a finite number")
        self.v, self.r, self.e, self.d = v, r, e, d
        if r is not None and (e is None or math.isnan(e) or math.isinf(e)
                              or math.isnan(r[0]) or math.isnan(r[1]) or math.isinf(r[0]) or math.isinf(r[1])):
            self.r, self.e, self.d = None, None, None

    @property
    def real(self) -> bool:
        return self.r is not None


def _three(yes: bool, no: bool):
    return (1.0, 1.0) if yes else (0.0, 0.0) if no else (0.0, 1.0)


def _truth(v):
    """The renderer's truth of a value (x != 0), three-valued over v."""
    return _three(v[0] > 0.0 or v[1] < 0.0, v == (0.0, 0.0))


def walk(e: Expr, lo: float, hi: float, derivative: bool = True) -> _N:
    """The root's node over [lo, hi] (the module's docstring)."""
    memo: dict[int, _N] = {}

    def go(x: Expr) -> _N:
        n = memo.get(id(x))
        if n is None:
            n = memo[id(x)] = rule(x)
        return n

    def rule(x: Expr) -> _N:
        op = x.op
        if op == Op.Const:
            c = float(x.value)
            return _N((c, c), (c, c), 0.0, (0.0, 0.0))
        if op == Op.Param:
            if x.index != 0:
                raise Unproved("a parameter other than the argument")
            return _N((lo, hi), (lo, hi), 0.0, (1.0, 1.0) if derivative else None)
        if op == Op.Select:
            c = _truth(go(x.args[0]).v)
            if c == (1.0, 1.0):
                return go(x.args[1])
            if c == (0.0, 0.0):
                return go(x.args[2])
            return _N(_hull(go(x.args[1]).v, go(x.args[2]).v))
        args = [go(a) for a in x.args]
        a = args[0]
        b = args[1] if len(args) > 1 else None
        real = all(n.real for n in args)
        if op in (Op.Lt, Op.Le):
            p, q = a.v, b.v
            yes, no = (p[1] < q[0], p[0] >= q[1]) if op == Op.Lt else (p[1] <= q[0], p[0] > q[1])
            return _N(_three(yes, no))
        if op == Op.Not:
            t = _truth(a.v)
            return _N((1.0 - t[1], 1.0 - t[0]))
        if op in (Op.And, Op.Or):
            p, q = _truth(a.v), _truth(b.v)
            pick = min if op == Op.And else max
            return _N((pick(p[0], q[0]), pick(p[1], q[1])))
        if op == Op.Neg:
            return _N(_ineg(a.v), _ineg(a.r), a.e, _ineg(a.d))
        if op in (Op.Add, Op.Sub):
            plus = op == Op.Add
            v = (a.v[0] + b.v[0], a.v[1] + b.v[1]) if plus else (a.v[0] - b.v[1], a.v[1] - b.v[0])
            if not real:
                return _N(v)
            e = _sum_up(a.e, b.e, _prod_up(U, _sum_up(_mag(a.v), _mag(b.v))), ETA)
            r, d = (_iadd(a.r, b.r), _iadd(a.d, b.d)) if plus else (_isub(a.r, b.r), _isub(a.d, b.d))
            return _N(v, r, e, d)
        if op == Op.Mul:
            v = _corners(lambda p, q: p * q, a.v, b.v)
            if not real:
                return _N(v)
            e = _sum_up(_prod_up(_mag(a.r), b.e), _prod_up(_mag(b.r), a.e), _prod_up(a.e, b.e),
                        _prod_up(U, _mag(a.v), _mag(b.v)), ETA)
            return _N(v, _imul(a.r, b.r), e, _iadd(_imul(a.d, b.r), _imul(a.r, b.d)))
        if op == Op.Div:
            if b.v[0] <= 0.0 <= b.v[1]:
                raise Unproved("a division by a value that may be 0")
            v = _corners(lambda p, q: p / q, a.v, b.v)
            if not real or b.r[0] <= 0.0 <= b.r[1]:
                return _N(v)
            mb, mbv = _low(b.r), _low(b.v)  # |g_b| >= mb, |computed b| >= mbv
            # |a~/b~ - a/b| <= (e_a |b| + |a| e_b) / (|b| |b~|), and the quotient's rounding
            num = _sum_up(_prod_up(a.e, _mag(b.r)), _prod_up(_mag(a.r), b.e))
            e = _sum_up(_up(num / _dn(mb * mbv)), _up(_prod_up(U, _mag(a.v)) / _dn(mbv)), ETA)
            d = _idiv(_isub(_imul(a.d, b.r), _imul(a.r, b.d)), _imul(b.r, b.r))
            return _N(v, _idiv(a.r, b.r), e, d)
        if op in (Op.Min, Op.Max):
            pick = min if op == Op.Min else max
            v = (pick(a.v[0], b.v[0]), pick(a.v[1], b.v[1]))
            if not real:
                return _N(v)
            r = (pick(a.r[0], b.r[0]), pick(a.r[1], b.r[1]))
            first = (a.r[1] <= b.r[0]) if op == Op.Min else (a.r[0] >= b.r[1])
            second = (b.r[1] <= a.r[0]) if op == Op.Min else (b.r[0] >= a.r[1])
            d = a.d if first else b.d if second else (None if a.d is None or b.d is None else _hull(a.d, b.d))
            return _N(v, r, max(a.e, b.e), d)  # 1-Lipschitz in each argument
        if op == Op.Abs:
            def absolute(i):
                return (_low(i), _mag(i))
            if not real:
                return _N(absolute(a.v))
            d = a.d if a.r[0] >= 0 else _ineg(a.d) if a.r[1] <= 0 else (
                None if a.d is None else _hull(a.d, _ineg(a.d)))
            return _N(absolute(a.v), absolute(a.r), a.e, d)
        if op == Op.Pow:
            n = b.v[0]
            if b.v[0] != b.v[1] or not float(n).is_integer() or not 0 <= n <= 64:
                raise Unproved("a power whose exponent is not a whole number from 0 to 64")
            n = int(n)

            few = _doubles(a.v, 16)  # an operand of a few doubles: each one's power, as below

            def end(x, up, single=a.v[0] == a.v[1]):
                """The C library's pow at the end x, widened 2 units (it is within 1 of the
                true power, as Python's is, and the true power is monotone between the
                ends); unwidened only where the operand is the one double x and C's Annex F
                fixes the result: pow(+1, y) = 1, and pow(+-0, y) = +-0 for a whole y > 0
                (no contract makes another exact power exact: pow(-1, 2) is widened)."""
                p = x ** n
                if single and (x == 1.0 or x == 0.0):
                    return p
                return _up(p, 2) if up else _dn(p, 2)
            if n == 0:
                v = (1.0, 1.0)
            elif few is not None:
                ps = [(end(x, False, True), end(x, True, True)) for x in few]
                v = (min(p for p, _ in ps), max(q for _, q in ps))
            elif n % 2 or a.v[0] >= 0:
                v = (end(a.v[0], False), end(a.v[1], True))
            elif a.v[1] <= 0:
                v = (end(a.v[1], False), end(a.v[0], True))
            else:
                v = (0.0, max(end(a.v[0], True), end(a.v[1], True)))
            if not real:
                return _N(v)
            top = _sum_up(_mag(a.r), a.e)  # |x~|, |x| at most this
            e = _sum_up(_prod_up(float(n), _up(top ** (n - 1), 2), a.e) if n else 0.0,
                        _prod_up(5 * U, _mag(v)), ETA)
            d = None if a.d is None else (_imul(_imul((float(n), float(n)), _ipow_real(a.r, n - 1)), a.d)
                                          if n else (0.0, 0.0))
            return _N(v, _ipow_real(a.r, n), e, d)
        if op == Op.Sqrt:
            if a.v[0] < 0.0:
                raise Unproved("a square root of a value that may be negative")
            v = (math.sqrt(a.v[0]), math.sqrt(a.v[1]))  # correctly rounded, so exactly the renderer's
            if not real or a.r[0] < 0.0:
                return _N(v)
            m = min(a.r[0], a.v[0])
            err = _up(a.e / _dn(2 * math.sqrt(m))) if m > 0 else _up(math.sqrt(a.e))
            e = _sum_up(err, _prod_up(U, math.sqrt(a.v[1])), ETA)
            r = _out(math.sqrt(a.r[0]), math.sqrt(a.r[1]))
            d = None if a.d is None or a.r[0] <= 0 else _idiv(a.d, _imul((2.0, 2.0), r))
            return _N(v, r, e, d)
        if op == Op.Exp:
            v = (max(0.0, _dn(math.exp(a.v[0]), 2)), _up(math.exp(a.v[1]), 2))
            if not real:
                return _N(v)
            top = math.exp(_up(max(a.r[1], a.v[1])))
            e = _sum_up(_prod_up(_up(top), _sum_up(a.e, 4 * U)), ETA)
            r = (max(0.0, _dn(math.exp(a.r[0]), 2)), _up(math.exp(a.r[1]), 2))
            return _N(v, r, e, _imul(r, a.d))
        if op in (Op.Sin, Op.Cos):
            if op == Op.Sin:
                f, df, pk, tr, dpk, dtr = math.sin, math.cos, math.pi / 2, -math.pi / 2, 0.0, math.pi
            else:
                f, df, pk, tr, dpk, dtr = math.cos, math.sin, 0.0, math.pi, math.pi / 2, -math.pi / 2
            v = _periodic(f, a.v, pk, tr)
            if not real:
                return _N(v)
            e = _sum_up(a.e, 4 * U, ETA)  # 1-Lipschitz, and the library's 2 units of at most 1
            dd = _periodic(df, a.r, dpk, dtr)
            return _N(v, _periodic(f, a.r, pk, tr), e, _imul(dd if op == Op.Sin else _ineg(dd), a.d))
        raise Unproved(f"an op the proof does not take ({op})")

    return go(e)


def enclose(e: Expr, lo: float, hi: float):
    """An interval holding every value the renderer computes for `e` over [lo, hi]."""
    n = walk(e, lo, hi)
    if not n.real or n.d is None or lo == hi:
        return n.v
    if n.d[0] >= 0.0 or n.d[1] <= 0.0:  # g monotone over the piece: between its ends
        a, b = walk(e, lo, lo, False), walk(e, hi, hi, False)
        if not (a.real and b.real):
            return n.v
        g = (min(a.r[0], b.r[0]), max(a.r[1], b.r[1]))
    else:  # mean value form
        c = lo + (hi - lo) / 2
        m = walk(e, c, c, False)
        if not m.real:
            return n.v
        g = _iadd(m.r, _imul(n.d, _out(lo - c, hi - c)))
    near = (_dn(g[0] - n.e), _up(g[1] + n.e))
    return max(n.v[0], near[0]), min(n.v[1], near[1])


def prove(e: Expr, bound, lo: float, hi: float, depth: int = 60, budget: list | None = None):
    """None where every value the renderer computes for `e` over [lo, hi] lies in `bound`
    (split in halves as needed, at most `depth` deep and 200000 pieces); else the first piece
    it does not prove, with its enclosure or the reason."""
    budget = [200000] if budget is None else budget
    budget[0] -= 1
    try:
        got = enclose(e, lo, hi)
    except (Unproved, OverflowError, ValueError, ZeroDivisionError) as why:
        got = why
    if isinstance(got, tuple) and bound[0] <= got[0] and got[1] <= bound[1]:
        return None
    mid = lo + (hi - lo) / 2
    if lo < hi and not lo < mid < hi:  # two adjacent doubles: each alone
        return prove(e, bound, lo, lo, 0, budget) or prove(e, bound, hi, hi, 0, budget)
    if depth <= 0 or budget[0] <= 0 or lo == hi:
        return lo, hi, got
    return prove(e, bound, lo, mid, depth - 1, budget) or prove(e, bound, mid, hi, depth - 1, budget)


def prove_rate(rate, bound):
    """None where `rate`, as the renderer computes it, lies in `bound` for every argument
    (`REGIONS`); else the first piece it does not prove."""
    from palladion import expr as X

    e = X.lift(rate(X.param(0)))
    for lo, hi in REGIONS:
        bad = prove(e, bound, lo, hi)
        if bad is not None:
            return bad
    return None
