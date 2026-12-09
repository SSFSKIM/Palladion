"""The digits a number shows (C3 V6 M2, `digits.py`): Manim's string rule, ties and its
sign quirk included, within the declared slots; the picture outside them; the range."""

from __future__ import annotations

import random

import numpy as np
import pytest

from palladion.expr import Expr, time
from palladion.tex.digits import EXPRESSIONS, NumberFormat, digits_needed, num_string, slots_for_range


def manims_string(number: float, places: int, include_sign: bool, commas: bool) -> str:
    """`DecimalNumber._get_num_string` of the pinned release, for a real number."""
    s = ("{:" + ("+" if include_sign else "") + ("," if commas else "") + "." + str(places) + "f}").format(number)
    if s.startswith("-") and np.round(number, places) == 0:
        s = "+" + s[1:] if include_sign else s[1:]
    return s


def values() -> list[float]:
    rng = random.Random(7)
    out = [0.35, 0.285, 1.005, 2.675, 0.145, 0.005, 0.5, 1.5, 2.5, 0.125, 0.375, 1e-9, 0.0, -0.0,
           0.049999999999999996, 0.05, 999999.996, 9.995]
    for places in range(4):
        out += [(k + 0.5) / 10 ** places for k in range(0, 3000, 11)]  # ties, binary and not
    out += [rng.choice((-1, 1)) * 10 ** rng.uniform(-8, 6) * rng.random() for _ in range(1500)]
    out += [rng.choice((-1, 1)) * rng.randrange(10 ** 7) / 1000.0 for _ in range(700)]
    return out + [-v for v in out]


@pytest.mark.parametrize("places", [0, 1, 2, 3, 6])
def test_digits_are_manims_string(places) -> None:
    bad = []
    fmts = [(sign, commas, NumberFormat(places=places, int_slots=15 - places, include_sign=sign,
                                        group_with_commas=commas))
            for sign in (False, True) for commas in (False, True)]
    for v in values():
        for sign, commas, fmt in fmts:
            want, got = manims_string(v, places, sign, commas), num_string(v, fmt)
            if want != got:
                bad.append((v, sign, commas, want, got))
    assert not bad, bad[:5]


def test_the_quirks_named() -> None:
    two = NumberFormat()
    assert num_string(-0.005, two) == "0.01"  # format gives -0.01; np.round gives -0.0
    assert num_string(0.35, NumberFormat(places=1)) == "0.3"  # fl(0.35 * 10) is exactly 3.5
    assert num_string(0.125, two) == "0.12" and num_string(0.375, two) == "0.38"  # exact ties to even
    assert num_string(-0.0, NumberFormat(include_sign=True)) == "+0.00"


def test_outside_the_declared_slots_a_comparison_shows_true_digits() -> None:
    fmt = NumberFormat(int_slots=3)
    assert num_string(999.994, fmt) == "999.99"
    assert num_string(999.995, fmt) == ">999.99"  # rounds to 1,000.00, one slot too many
    assert num_string(-1234, fmt) == "<-999.99"
    assert num_string(float("inf"), fmt) == ">999.99"
    unsigned = NumberFormat(int_slots=3, negatives=False)
    assert num_string(-2, unsigned) == "<0.00" and num_string(-0.004, unsigned) == "0.00"
    assert num_string(5000, unsigned) == ">999.99"
    assert num_string(-2, NumberFormat(int_slots=3, negatives=False, include_sign=True)) == "<+0.00"
    assert num_string(5000, NumberFormat(int_slots=3, include_sign=True, group_with_commas=False)) == ">+999.99"


def test_the_range_declares_slots_and_negatives() -> None:
    assert slots_for_range(None, 2) == (6, True)
    assert slots_for_range((0, 100), 2) == (3, False)
    assert slots_for_range((-5, 5), 0) == (1, True)
    assert slots_for_range((0, 999.996), 2) == (4, False)  # shows 1,000.00
    assert digits_needed(0.004, 2) == 1 and digits_needed(123456.7, 0) == 6
    for bad in ((1, 0), (0, float("nan")), (0, float("inf"))):
        with pytest.raises(ValueError, match="value_range"):
            slots_for_range(bad, 2)


def test_a_format_holds_at_most_fifteen_digits() -> None:
    NumberFormat(places=3, int_slots=12)
    with pytest.raises(ValueError, match="at most 15"):
        NumberFormat(places=3, int_slots=13)
    with pytest.raises(ValueError, match="non-negative integer"):
        NumberFormat(places=-1)


def test_the_expression_remainder_is_k1gs_mod() -> None:
    """On expressions the remainder is `%` on `Expr` (K1.g's Mod): built when `Expr` has
    it, else refused naming K1.g, with no stand-in."""
    if getattr(Expr, "__mod__", None) is None:
        with pytest.raises(NotImplementedError, match=r"K1\.g's Mod") as e:
            EXPRESSIONS.mod(time(), 10.0)
        assert str(e.value).startswith(__file__)
    else:
        assert isinstance(EXPRESSIONS.mod(time(), 10.0), Expr)
    assert EXPRESSIONS.mod(17.0, 10.0) == 7.0  # numbers fold to C's fmod


def test_below_the_range_without_negatives_is_below_however_far() -> None:
    """The direction is decided before the sign is suppressed: a value far below shows
    `<0.00`, not `>`."""
    unsigned = NumberFormat(int_slots=3, negatives=False)
    for v in (-1234, -999.996, float("-inf")):
        assert num_string(v, unsigned) == "<0.00", v


def test_nan_shows_nothing() -> None:
    for fmt in (NumberFormat(), NumberFormat(places=0, include_sign=True), NumberFormat(negatives=False)):
        assert num_string(float("nan"), fmt) == ""
