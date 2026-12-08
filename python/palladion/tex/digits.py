"""The digits a number shows, written once over the operations (C3 AD3, AD10; V6 M2).

Manim's `DecimalNumber` shows `format(v, "[+][,].{p}f")` and then drops a leading
minus (or turns it into a plus, with `include_sign`) when `np.round(v, p) == 0`
(`manim/mobject/text/numbers.py`, `_get_num_string`). This module computes the same
digits as arithmetic that runs on numbers and on expressions alike, so a constant
number and a number that follows a value are the same code:

- **The rounded magnitude.** `N` is the integer `format` shows without its point,
  `round(|v| · 10^p)` with the exact product: Python's `format` rounds the binary
  value exactly, half to even only on an exact tie, while `fl(|v| · 10^p)` can land
  on a tie that is not one (`0.35 · 10` is 3.5 in floating point and `format(0.35,
  ".1f")` is "0.3"). The product's rounding error comes from Dekker's split, and the
  parity on a tie from the remainder: every step is one IEEE operation, sound
  because every unit of the build compiles with `-ffp-contract=off -fno-fast-math`.
- **The sign.** Manim's rule, quirk included: the minus shows when `v < 0` and
  `fl(|v| · 10^p) > 0.5` (what its `np.round` reads), so `-0.005` at two places shows
  "0.01"; the plus shows with `include_sign` whenever the minus does not.
- **The slots.** Integer slot `k` (the units are `k = 0`) shows when `k = 0` or
  `N >= 10^(p+k)`; decimal slots always show. Its digit is
  `(N mod 10^(q+1) - N mod 10^q) / 10^q` for its power `q`, exact for `N < 2^52`,
  which is why integer slots plus places are at most 15.
- **Outside the declared slots** (a named difference from Manim, which grows the
  string): the number shows a comparison sign with all nines, or with the smallest
  value it can show (`"<0.00"` under a range without negatives), true and visible and
  never a wrong digit (AD3).

On numbers the remainder is C's `fmod`; on expressions it is `%`, `K1.g`'s `Mod`,
reached only through `remainder`, which raises naming `K1.g` until `Expr` has it.
"""

from __future__ import annotations

import math
from dataclasses import dataclass

import numpy as np

from palladion.expr import (Expr, call_site, eq, floor, lift, logical_and, logical_not, logical_or, maximum, minimum,
                            where)

MAX_DIGITS = 15  # integer slots plus decimal places: N stays below 2^52, where every step is exact

# What a slot, the sign and the range mark show. A digit slot shows its digit, or NONE.
NONE = -1.0
MINUS, PLUS = 0.0, 1.0
ABOVE, BELOW = 0.0, 1.0  # ">" and "<"

_SPLIT = 134217729.0  # 2^27 + 1, Veltkamp's split of a double


# -- the operations ------------------------------------------------------------------------

def _table_min(a: float, b: float) -> float:
    """The operation table's Min: NaN propagates and -0 is below +0."""
    if math.isnan(a) or math.isnan(b):
        return a if math.isnan(a) else b
    return a if a < b or (a == b and math.copysign(1.0, a) < 0) else b


def _table_max(a: float, b: float) -> float:
    if math.isnan(a) or math.isnan(b):
        return a if math.isnan(a) else b
    return a if a > b or (a == b and math.copysign(1.0, a) > 0) else b


class NumberOps:
    """The arithmetic on Python floats: one IEEE double operation each, with the
    operation table's rules (`pld-ir ops`), the remainder C's `fmod`."""

    @staticmethod
    def add(a, b): return float(a) + float(b)
    @staticmethod
    def sub(a, b): return float(a) - float(b)
    @staticmethod
    def mul(a, b): return float(a) * float(b)
    @staticmethod
    def div(a, b): return float(a) / float(b)
    @staticmethod
    def floor(a): return float(np.floor(float(a)))
    @staticmethod
    def abs(a): return math.fabs(a)
    @staticmethod
    def mod(a, b):
        """C's `fmod` (NaN for an infinite operand, where Python's raises)."""
        return math.fmod(a, b) if math.isfinite(a) else math.nan
    @staticmethod
    def min(a, b): return _table_min(float(a), float(b))
    @staticmethod
    def max(a, b): return _table_max(float(a), float(b))
    @staticmethod
    def lt(a, b): return a < b
    @staticmethod
    def le(a, b): return a <= b
    @staticmethod
    def eq(a, b): return a == b
    @staticmethod
    def and_(a, b): return bool(a) and bool(b)
    @staticmethod
    def or_(a, b): return bool(a) or bool(b)
    @staticmethod
    def not_(a): return not a
    @staticmethod
    def sel(c, a, b): return a if c else b

    @staticmethod
    def lookup(d, table):
        """`table[d]` for an integer-valued `d` in 0..9; NaN otherwise (a slot not shown,
        whose width is never used)."""
        return table[int(d)] if 0 <= d <= 9 else math.nan


def remainder(a, b) -> Expr:
    """`a mod b` on expressions: `K1.g`'s `Mod`, as Python's `%` on `Expr`. The digits
    take it only of a finite non-negative integer-valued operand by a positive
    constant, where it is C's `fmod`. The one place the expression form reaches it."""
    if getattr(Expr, "__mod__", None) is None:
        file, line = call_site()
        raise NotImplementedError(f"{file}:{line}: the digits of a number that follows a value take the exact "
                                  "remainder of an expression, K1.g's Mod (Python's % on Expr), which is not on this "
                                  "trunk yet")
    return lift(a) % b


class ExprOps:
    """The arithmetic on expressions (ExprIR's table), folding what holds no
    expression with `NumberOps`, whose rules are the table's. `remainder` is the
    expression form's `mod`: `digits.remainder` unless a test supplies one."""

    def __init__(self, remainder=remainder):
        self.remainder = remainder

    @staticmethod
    def _any(*a) -> bool:
        return any(isinstance(x, Expr) for x in a)

    def _two(self, name, op, a, b):
        return op(lift(a), lift(b)) if self._any(a, b) else getattr(NumberOps, name)(a, b)

    def add(self, a, b): return self._two("add", lambda x, y: x + y, a, b)
    def sub(self, a, b): return self._two("sub", lambda x, y: x - y, a, b)
    def mul(self, a, b): return self._two("mul", lambda x, y: x * y, a, b)
    def div(self, a, b): return self._two("div", lambda x, y: x / y, a, b)
    def min(self, a, b): return self._two("min", minimum, a, b)
    def max(self, a, b): return self._two("max", maximum, a, b)
    def lt(self, a, b): return self._two("lt", lambda x, y: x < y, a, b)
    def le(self, a, b): return self._two("le", lambda x, y: x <= y, a, b)
    def eq(self, a, b): return self._two("eq", eq, a, b)
    def and_(self, a, b): return self._two("and_", logical_and, a, b)
    def or_(self, a, b): return self._two("or_", logical_or, a, b)
    def floor(self, a): return floor(a) if self._any(a) else NumberOps.floor(a)
    def abs(self, a): return abs(a) if self._any(a) else NumberOps.abs(a)
    def not_(self, a): return logical_not(a) if self._any(a) else NumberOps.not_(a)

    def mod(self, a, b):
        return self.remainder(a, b) if self._any(a, b) else NumberOps.mod(a, b)

    def sel(self, c, a, b):
        if not self._any(c):
            return a if c else b
        if not self._any(a, b) and a == b:
            return a
        return where(c, a, b)

    def lookup(self, d, table):
        """`table[d]` for an integer-valued `d` in 0..9, as a chain of `Select`s (equal
        entries share one test); the commonest entry otherwise."""
        if not self._any(d):
            return NumberOps.lookup(d, table)
        groups: dict[float, list[int]] = {}
        for i, v in enumerate(table):
            groups.setdefault(float(v), []).append(i)
        values = sorted(groups, key=lambda v: (-len(groups[v]), groups[v][0]))
        out = values[0]
        for v in values[1:]:
            c = None
            for i in groups[v]:
                t = self.eq(d, float(i))
                c = t if c is None else self.or_(c, t)
            out = self.sel(c, v, out)
        return out


NUMBERS = NumberOps()
EXPRESSIONS = ExprOps()


# -- the format --------------------------------------------------------------------------

@dataclass(frozen=True)
class Slot:
    """A digit slot: integer slot `k` (units `k = 0`) or decimal slot `j` (tenths
    `j = 1`), its power of ten `q`, whether it always shows, and what follows it."""

    integer: bool
    k: int
    q: int
    always: bool
    separator_after: bool
    point_after: bool


@dataclass(frozen=True)
class NumberFormat:
    """What a number can show: `places` decimal places, `int_slots` integer slots,
    whether negatives are declared, Manim's sign, separator, ellipsis and unit options."""

    places: int = 2
    int_slots: int = 6
    negatives: bool = True
    include_sign: bool = False
    group_with_commas: bool = True
    show_ellipsis: bool = False
    unit: str | None = None

    def __post_init__(self) -> None:
        if not isinstance(self.places, (int, np.integer)) or isinstance(self.places, bool) or self.places < 0:
            raise ValueError(f"num_decimal_places is a non-negative integer, not {self.places!r}")
        if self.int_slots < 1:
            raise ValueError("a number has at least one integer slot")
        if self.int_slots + self.places > MAX_DIGITS:
            raise ValueError(f"{self.int_slots} integer slots and {self.places} decimal places are "
                             f"{self.int_slots + self.places} digits; a number shows at most {MAX_DIGITS}, where its "
                             "digits are exact (narrow value_range or num_decimal_places)")

    @property
    def unit_raised(self) -> bool:
        """Manim aligns a unit starting with "^" to the top, any other to the bottom."""
        return self.unit is not None and self.unit.startswith("^")

    def slots(self) -> list[Slot]:
        """The digit slots in reading order."""
        p, out = self.places, []
        for k in range(self.int_slots - 1, -1, -1):
            out.append(Slot(True, k, p + k, k == 0, self.group_with_commas and k > 0 and k % 3 == 0,
                            k == 0 and p > 0))
        for j in range(1, p + 1):
            out.append(Slot(False, j, p - j, True, False, False))
        return out


def check_range(value_range) -> tuple[float, float] | None:
    """`value_range` as `(lo, hi)`, finite and ordered (None: the default)."""
    if value_range is None:
        return None
    try:
        lo, hi = (float(x) for x in value_range)
    except (TypeError, ValueError):
        raise ValueError(f"value_range is (lo, hi) with finite lo <= hi, not {value_range!r}") from None
    if not (math.isfinite(lo) and math.isfinite(hi)) or lo > hi:
        raise ValueError(f"value_range is (lo, hi) with finite lo <= hi, not {value_range!r}")
    return lo, hi


def slots_for_range(value_range, places: int) -> tuple[int, bool]:
    """Integer slots and whether negatives are declared, for `value_range=(lo, hi)`:
    enough slots for the larger magnitude as it shows at `places`; None is the
    default, |v| < 10^6 with negatives. A range wider than any format can show asks
    for more than `MAX_DIGITS`, which `NumberFormat` refuses."""
    checked = check_range(value_range)
    if checked is None:
        return 6, True
    lo, hi = checked
    n, _ = rounded(NUMBERS, max(abs(lo), abs(hi)), places)
    if not n < 10.0 ** (MAX_DIGITS + 1):
        return MAX_DIGITS + 1, lo < 0
    return max(1, len(str(int(n))) - places), lo < 0


# -- the arithmetic -------------------------------------------------------------------------

def _split(ops, a):
    c = ops.mul(_SPLIT, a)
    hi = ops.sub(c, ops.sub(c, a))
    return hi, ops.sub(a, hi)


def rounded(ops, value, places: int):
    """`(N, minus)`: the integer `format(|v|, f".{places}f")` shows without its point,
    and whether Manim shows a minus for `v`."""
    a = ops.abs(value)
    m = 10.0 ** places
    hi = ops.mul(a, m)
    ah, al = _split(ops, a)
    bh, bl = _split(NUMBERS, m)
    lo = ops.add(ops.add(ops.add(ops.sub(ops.mul(ah, bh), hi), ops.mul(ah, bl)), ops.mul(al, bh)), ops.mul(al, bl))
    f = ops.floor(hi)
    frac = ops.sub(hi, f)
    odd = ops.eq(ops.mod(f, 2.0), 1.0)
    up = ops.or_(ops.lt(0.5, frac), ops.and_(ops.eq(frac, 0.5),
                                              ops.or_(ops.lt(0.0, lo), ops.and_(ops.eq(lo, 0.0), odd))))
    n = ops.sel(up, ops.add(f, 1.0), f)
    minus = ops.and_(ops.lt(value, 0.0), ops.lt(0.5, hi))
    return n, minus


def digit(ops, n, q: int):
    """The digit of `10^q` in the integer-valued `n`."""
    if q == 0:
        return ops.mod(n, 10.0)
    return ops.div(ops.sub(ops.mod(n, 10.0 ** (q + 1)), ops.mod(n, 10.0 ** q)), 10.0 ** q)


class View:
    """What a number shows, from `(N, minus)`: the range mark, the sign, and each
    slot's digit (NONE when the slot does not show). `valid` is false for a NaN value,
    which shows nothing: it is masked before any digit is taken."""

    def __init__(self, ops, n, minus, fmt: NumberFormat):
        self.ops, self.fmt = ops, fmt
        self.valid = ops.eq(n, n)
        n = ops.sel(self.valid, n, 0.0)
        top = 10.0 ** (fmt.int_slots + fmt.places)
        over = ops.le(top, n)
        above = ops.and_(over, ops.not_(minus))  # the direction, before a sign is suppressed
        if fmt.negatives:
            below = ops.and_(over, minus)
            self.n = ops.sel(over, top - 1.0, n)
        else:  # a value that would show a minus shows "<0.00"
            below = minus
            self.n = ops.sel(minus, 0.0, ops.sel(over, top - 1.0, n))
            minus = False
        self.mark = ops.sel(above, ABOVE, ops.sel(below, BELOW, NONE))
        self.sign = ops.sel(self.valid, ops.sel(minus, MINUS, PLUS if fmt.include_sign else NONE), NONE)

    def shown(self, slot: Slot):
        if slot.always:
            return self.valid
        return self.ops.and_(self.valid, self.ops.le(10.0 ** slot.q, self.n))

    def digit(self, slot: Slot):
        return self.ops.sel(self.shown(slot), digit(self.ops, self.n, slot.q), NONE)


def num_string(value: float, fmt: NumberFormat) -> str:
    """The string the arithmetic shows for a number (Manim's `_get_num_string` within
    the declared slots), with its range mark."""
    n, minus = rounded(NUMBERS, value, fmt.places)
    v = View(NUMBERS, n, minus, fmt)
    out = {ABOVE: ">", BELOW: "<"}.get(v.mark, "") + {MINUS: "-", PLUS: "+"}.get(v.sign, "")
    for s in fmt.slots():
        d = v.digit(s)
        if d != NONE:
            out += str(int(d))
            if s.separator_after:
                out += ","
        if s.point_after and v.valid:
            out += "."
    return out


def digits_needed(value: float, places: int) -> int:
    """The integer slots a constant shows at `places` (at least one)."""
    n, _ = rounded(NUMBERS, value, places)
    return max(1, len(str(int(n))) - places)


__all__ = ["NumberOps", "ExprOps", "NUMBERS", "EXPRESSIONS", "remainder", "NumberFormat", "Slot", "View", "rounded",
           "digit", "num_string", "slots_for_range", "check_range", "digits_needed", "NONE", "MINUS", "PLUS", "ABOVE",
           "BELOW", "MAX_DIGITS"]
