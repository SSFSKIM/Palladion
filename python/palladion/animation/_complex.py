"""Complex numbers whose parts are expressions, for tracing a function of a complex
variable into a warp's map (C3 V5, M4: `ComplexHomotopy`, `ApplyComplexFunction`).

Manim hands such a function `complex(x, y)` for each point and reads `.real` and `.imag`
of what it returns. Here the function is called once with a `Traced` whose parts are the
map's parameters, and its arithmetic builds the two parts' expressions: Python's
operators (an integer power as CPython's complex power takes it, by repeated products;
another power in polar form, as `_Py_c_pow` does, a zero base and a zero exponent
included), equality as a condition on both parts, the parts and the conjugate, and
numpy's `exp`, `log`, `sqrt`, `sin`, `cos`, `sinh`, `cosh`, `absolute`, `conjugate`,
`real` and `imag`. What has no traced form (an order of complex values, `complex()` of
a part, another numpy function, a Python branch on a traced condition) raises, naming what
does.
"""

from __future__ import annotations

import numbers

import numpy as np

from palladion import expr as X


def _parts(v) -> tuple:
    """`(real, imag)` of a number, an expression or a `Traced`."""
    if isinstance(v, Traced):
        return v.real, v.imag
    if isinstance(v, X.Expr):
        return v, 0.0
    if isinstance(v, numbers.Complex) and not isinstance(v, bool):
        c = complex(v)
        return c.real, c.imag
    raise TypeError(f"{type(v).__name__} is not a number: a complex map's arithmetic takes numbers and its own values")


def _is_zero(v) -> bool:
    return not isinstance(v, X.Expr) and v == 0.0


def _mul(a, b):
    """`a * b` of two parts, folding a constant 0 or 1 so a real operand stays real."""
    if _is_zero(a) or _is_zero(b):
        return 0.0
    if not isinstance(a, X.Expr) and a == 1.0:
        return b
    if not isinstance(b, X.Expr) and b == 1.0:
        return a
    return a * b


def _add(a, b):
    if _is_zero(a):
        return b
    if _is_zero(b):
        return a
    return a + b


def _sub(a, b):
    if _is_zero(b):
        return a
    if _is_zero(a):
        return -b
    return a - b


class Traced:
    """A complex number `real + imag·i` whose parts are expressions or numbers."""

    __array_priority__ = 2000  # numpy defers binary operators to it, before an Expr

    def __init__(self, real, imag=0.0):
        self.real, self.imag = real, imag

    def __repr__(self) -> str:
        return f"Traced({self.real!r}, {self.imag!r})"

    def conjugate(self) -> Traced:
        return Traced(self.real, -self.imag if not _is_zero(self.imag) else 0.0)

    # -- arithmetic --------------------------------------------------------------------
    def __add__(self, o):
        (a, b), (c, d) = _parts(self), _parts(o)
        return Traced(_add(a, c), _add(b, d))

    __radd__ = __add__

    def __sub__(self, o):
        (a, b), (c, d) = _parts(self), _parts(o)
        return Traced(_sub(a, c), _sub(b, d))

    def __rsub__(self, o):
        return Traced(*_parts(o)) - self

    def __mul__(self, o):
        (a, b), (c, d) = _parts(self), _parts(o)
        return Traced(_sub(_mul(a, c), _mul(b, d)), _add(_mul(a, d), _mul(b, c)))

    __rmul__ = __mul__

    def __truediv__(self, o):
        (a, b), (c, d) = _parts(self), _parts(o)
        if _is_zero(d):
            return Traced(a / c if not _is_zero(a) else 0.0, b / c if not _is_zero(b) else 0.0)
        den = _add(_mul(c, c), _mul(d, d))
        return Traced(_add(_mul(a, c), _mul(b, d)) / den, _sub(_mul(b, c), _mul(a, d)) / den)

    def __rtruediv__(self, o):
        return Traced(*_parts(o)) / self

    def __neg__(self):
        return Traced(-self.real if not _is_zero(self.real) else 0.0, -self.imag if not _is_zero(self.imag) else 0.0)

    def __pos__(self):
        return self

    def __abs__(self):
        a, b = self.real, self.imag
        if _is_zero(b):
            return abs(a)
        return X.sqrt(_add(_mul(a, a), _mul(b, b)))

    def __pow__(self, o):
        c, d = _parts(o)
        if not isinstance(c, X.Expr) and not isinstance(d, X.Expr) and d == 0 and c == int(c) and abs(c) <= 100:
            return _integer_power(self, int(c))  # CPython's c_powi
        if not isinstance(d, X.Expr) and d == 0:  # _Py_c_pow with a real exponent: the polar form
            a, b = self.real, self.imag
            length = X.sqrt(_add(_mul(a, a), _mul(b, b))) ** c
            phase = _mul(X.arctan2(b, a), c)
            return Traced(length * X.cos(phase), length * X.sin(phase))
        return _c_pow(self.real, self.imag, c, d)

    def __rpow__(self, o):
        return _c_pow(*_parts(o), self.real, self.imag)

    # Equality is a condition on both parts, as `<` is on the real part: a branch on it
    # meets the tracer's refusal, which names `where(...)`.
    def __eq__(self, o):
        try:
            (a, b), (c, d) = _parts(self), _parts(o)
        except TypeError:
            return NotImplemented
        return _and(_equal(a, c), _equal(b, d))

    def __ne__(self, o):
        same = self.__eq__(o)
        if same is NotImplemented:
            return same
        return X.logical_not(same) if isinstance(same, X.Expr) else not same

    __hash__ = None

    # A real value (a homotopy's time) compares and converts as its real part does: a
    # branch on it meets the tracer's own refusal, which names the traced forms.
    def _real(self, what: str):
        if not _is_zero(self.imag):
            raise TypeError(f"{what} of a complex value: complex numbers have no order")
        return self.real

    def __lt__(self, o): return self._real("a comparison") < _parts(o)[0]
    def __le__(self, o): return self._real("a comparison") <= _parts(o)[0]
    def __gt__(self, o): return self._real("a comparison") > _parts(o)[0]
    def __ge__(self, o): return self._real("a comparison") >= _parts(o)[0]

    def __bool__(self):
        return bool(self.real) or bool(self.imag)

    def __float__(self):
        return float(self._real("float()"))

    def __complex__(self):
        return complex(complex(self.real).real, complex(self.imag).real)

    # -- numpy ---------------------------------------------------------------------------
    def __array_ufunc__(self, ufunc, method, *inputs, **kwargs):
        fn = _UFUNCS.get(ufunc)
        if fn is None or method != "__call__" or kwargs:
            raise TypeError(f"numpy.{ufunc.__name__} has no traced form on a complex value; traced: "
                            f"{', '.join(sorted(u.__name__ for u in _UFUNCS))}")
        return fn(*inputs)


def _equal(a, b):
    """`a == b` of two parts: a bool of two numbers, else a traced condition."""
    if isinstance(a, X.Expr) or isinstance(b, X.Expr):
        return X.eq(a, b)
    return a == b


def _and(p, q):
    if p is False or q is False:
        return False
    if p is True:
        return q
    if q is True:
        return p
    return X.logical_and(p, q)


def _pick(cond, then: Traced, other: Traced) -> Traced:
    """`then` where `cond`, else `other`, part by part."""
    if cond is True:
        return then
    if cond is False:
        return other
    return Traced(X.where(cond, then.real, other.real), X.where(cond, then.imag, other.imag))


def _c_pow(a, b, c, d) -> Traced:
    """CPython's `_Py_c_pow` of `a + bi` to `c + di`: 1 for a zero exponent, 0 for a zero
    base, else the polar form, `|z|^c / e^(arg z · d)` at `arg z · c + d · ln|z|`. (A zero
    base to an exponent with an imaginary part or a negative real part, where Python
    raises, gives 0 too.) The polar form reads its base through 1 where the base is 0, so
    no branch evaluates a logarithm of 0."""
    zero_base, zero_exp = _and(_equal(a, 0.0), _equal(b, 0.0)), _and(_equal(c, 0.0), _equal(d, 0.0))
    if zero_exp is True:
        return Traced(1.0)
    if zero_base is True:
        return Traced(0.0) if zero_exp is False else _pick(zero_exp, Traced(1.0), Traced(0.0))
    if zero_base is not False:
        a = X.where(zero_base, 1.0, a)
    size = X.sqrt(_add(_mul(a, a), _mul(b, b)))
    turn = X.arctan2(b, a)
    length = X.exp(_sub(_mul(c, X.log(size)), _mul(turn, d)))
    phase = _add(_mul(turn, c), _mul(d, X.log(size)))
    polar = Traced(length * X.cos(phase), length * X.sin(phase))
    return _pick(zero_exp, Traced(1.0), _pick(zero_base, Traced(0.0), polar))


def _integer_power(z: Traced, n: int) -> Traced:
    """CPython's `c_powi`: `c_powu` by binary exponentiation, and 1 / that for n < 0."""
    if n < 0:
        return 1 / _integer_power(z, -n)
    r, p, mask = Traced(1.0), z, 1
    while 0 < mask <= n:
        if n & mask:
            r = r * p
        mask <<= 1
        if mask <= n:
            p = p * p
    return r


def _exp(z):
    a, b = _parts(z)
    e = X.exp(a) if isinstance(a, X.Expr) else float(np.exp(a))
    if _is_zero(b):
        return Traced(e)
    return Traced(_mul(e, X.cos(b)), _mul(e, X.sin(b)))


def _log(z):
    a, b = _parts(z)
    return Traced(X.log(X.sqrt(_add(_mul(a, a), _mul(b, b)))), X.arctan2(b, a))


def _sqrt(z):
    """The principal root as C99's `csqrt` (numpy's) computes it, without cancellation:
    for a >= 0, t = sqrt((a + |z|) / 2) and the root is t + i·b / (2t) (b itself where
    t = 0, so a zero keeps its sign); for a < 0, t = sqrt((|z| - a) / 2) and the root is
    |b| / (2t) + i·copysign(t, b). The sign of b is read through atan2(b, -1), negative
    for b < 0 and for b = -0, so the side of the cut along the negative reals is kept."""
    a, b = (X.lift(v) for v in _parts(z))
    r = X.sqrt(a * a + b * b)
    t_right = X.sqrt((a + r) / 2)
    t_left = X.sqrt((r - a) / 2)
    over_right = X.where(t_right > 0, t_right, 1.0)  # a divisor that is never 0
    over_left = X.where(t_left > 0, t_left, 1.0)
    below = X.arctan2(b, -1.0) < 0
    right = a >= 0
    real = X.where(right, t_right, abs(b) / (2 * over_left))
    imag = X.where(right, b / (2 * over_right), X.where(below, -t_left, t_left))
    return Traced(real, imag)


def _sin(z):
    a, b = _parts(z)
    return Traced(_mul(X.sin(a), X.cosh(b)), _mul(X.cos(a), X.sinh(b)))


def _cos(z):
    a, b = _parts(z)
    return Traced(_mul(X.cos(a), X.cosh(b)), -_mul(X.sin(a), X.sinh(b)))


def _sinh(z):
    a, b = _parts(z)
    return Traced(_mul(X.sinh(a), X.cos(b)), _mul(X.cosh(a), X.sin(b)))


def _cosh(z):
    a, b = _parts(z)
    return Traced(_mul(X.cosh(a), X.cos(b)), _mul(X.sinh(a), X.sin(b)))


def _binary(op):
    return lambda x, y: op(Traced(*_parts(x)), y)


_UFUNCS = {
    np.add: _binary(Traced.__add__), np.subtract: _binary(Traced.__sub__),
    np.multiply: _binary(Traced.__mul__), np.true_divide: _binary(Traced.__truediv__),
    np.power: _binary(Traced.__pow__), np.negative: lambda z: -Traced(*_parts(z)),
    np.positive: lambda z: Traced(*_parts(z)), np.absolute: lambda z: abs(Traced(*_parts(z))),
    np.conjugate: lambda z: Traced(*_parts(z)).conjugate(),
    np.exp: _exp, np.log: _log, np.sqrt: _sqrt, np.sin: _sin, np.cos: _cos, np.sinh: _sinh, np.cosh: _cosh,
}


def traced_complex(function, z: Traced, *args):
    """`function(z, *args)` as two expressions, its real and imaginary parts (Manim reads
    `.real` and `.imag` of what it returns)."""
    w = function(z, *args)
    if isinstance(w, Traced):
        return X.lift(w.real), X.lift(w.imag)
    if isinstance(w, X.Expr):
        return w, X.const(0.0)
    if isinstance(w, numbers.Complex) and not isinstance(w, bool):
        c = complex(w)
        return X.const(c.real), X.const(c.imag)
    raise TypeError(f"the function returned {type(w).__name__}, not a complex number")


__all__ = ["Traced", "traced_complex"]
