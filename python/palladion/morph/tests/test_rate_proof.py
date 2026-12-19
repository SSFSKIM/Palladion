"""`morphing.LIBRARY_RATES` is proved: each library rate, as the renderer computes it, lies in
its bound for every argument a pair's clock can give it (`rate_proof.prove_rate`), and the
proof's enclosure holds every value the evaluator computes, a cancellation's included."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion import rate as R
from palladion.morph.morphing import LIBRARY_RATES
from palladion.morph.tests.rate_proof import Unproved, enclose, prove_rate

P = X.param(0)
U30 = 30 * P
# the review's two forms: the real function is p (or 0.5), the computed one strays from it by
# the rounding of 2^52 + u (or 2^51 + u), to -1.98 at p = 1/60 (and -0.5 at p = 1/120)
CANCELLING = {
    "p + 4(((2^52 + 30p) - 2^52) - 30p)": P + 4 * (((2.0 ** 52 + U30) - 2.0 ** 52) - U30),
    "0.5 + 4(((2^51 + 30p) - 2^51) - 30p)": 0.5 + 4 * (((2.0 ** 51 + U30) - 2.0 ** 51) - U30),
    "(p + 1e16) - 1e16": (P + 1e16) - 1e16,
}


def _value(e, p: float) -> float:
    return float(X._evaluate(X.substitute([e], {0: float(p)})[0]))


@pytest.mark.parametrize("name", list(LIBRARY_RATES))
def test_every_library_rate_is_proved_within_its_bound_for_every_argument(name) -> None:
    assert prove_rate(getattr(R, name), LIBRARY_RATES[name]) is None


@pytest.mark.parametrize("name", ["ease_out_back", "ease_in_back", "ease_in_out_back", "running_start", "wiggle",
                                  "ease_in_expo", "ease_out_elastic", "ease_out_circ"])
def test_a_rate_left_out_is_not_proved(name) -> None:
    """Past 0..1 (the `back` eases, `running_start`, `wiggle`); not taken by the proof (a
    power whose exponent varies, a comparison for equality: the `expo` and `elastic` eases);
    or defined only where a C library returns pow(-1, 2) as exactly 1, which no contract
    gives (`ease_out_circ`'s root of 1 - pow(t - 1, 2) at t = 0)."""
    assert prove_rate(getattr(R, name), (-2.0 ** -30, 1.0 + 2.0 ** -30)) is not None


@pytest.mark.parametrize("name", list(LIBRARY_RATES) + list(CANCELLING))
def test_every_value_computed_over_a_piece_lies_inside_its_enclosure(name) -> None:
    e = CANCELLING[name] if name in CANCELLING else X.lift(getattr(R, name)(P))
    rng = np.random.default_rng(7)
    for _ in range(150):
        lo, hi = sorted(rng.uniform(-0.05, 1.05, 2))
        if rng.random() < 0.3:  # a narrow piece, where the narrowing decides
            hi = lo + 10.0 ** rng.uniform(-12, -4)
        try:
            got = enclose(e, float(lo), float(hi))
        except (Unproved, OverflowError, ValueError, ZeroDivisionError):
            continue  # refused: no claim made
        for p in np.linspace(lo, hi, 41):
            v = _value(e, p)
            assert got[0] <= v <= got[1], (name, lo, hi, p, v, got)


def test_the_reviews_cancelling_forms_are_enclosed_where_they_stray() -> None:
    for (name, e), at, want in zip(list(CANCELLING.items())[:2], (1 / 60, 1 / 120), (-1.9833333333333334, -0.5),
                                   strict=True):
        assert _value(e, at) == pytest.approx(want)
        got = enclose(e, 0.0, 0.05)
        assert got[0] <= want, (name, got)


@pytest.mark.parametrize("name", list(LIBRARY_RATES))
def test_every_library_rate_computed_at_arguments_of_every_clock_lies_in_its_bound(name) -> None:
    """The bound at sampled arguments, those of a lagged pair's clock (outside 0..1) included."""
    e = X.lift(getattr(R, name)(P))
    lo, hi = LIBRARY_RATES[name]
    rng = np.random.default_rng(11)
    for t in [*rng.uniform(-3.0, 4.0, 300), *rng.uniform(0.0, 1.0, 300), 0.0, 0.5, 1.0, np.nextafter(1.0, 0.0)]:
        assert lo <= _value(e, t) <= hi, (name, t)
