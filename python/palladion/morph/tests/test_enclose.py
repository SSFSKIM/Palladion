"""`enclose`'s bound is sound: every value a rate function takes over an interval, as the
build's evaluator computes it, lies inside the enclosure of its expression there; and
what it does not bound (`enclose.Unbounded`) is refused by name, not guessed."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion import rate as R
from palladion.morph.enclose import Unbounded, bounded, enclose

P = X.param(0)
_FACTORIES = ("not_quite_there", "squish_rate_func")
RATES = {name: getattr(R, name) for name in R.RATE_FUNCTIONS if name not in _FACTORIES}
RATES.update({
    "not_quite_there(smooth)": R.not_quite_there(R.smooth),
    "squish_rate_func(ease_out_back, 0.34, 0.345)": R.squish_rate_func(R.ease_out_back, 0.34, 0.345),
    "p + 6p(1 - p)": lambda p: p + 6 * p * (1 - p),
})


def _value(e, p: float) -> float:
    return float(X._evaluate(X.substitute([e], {0: float(p)})[0]))


def _inside(lo, hi) -> bool:
    return 0.0 <= lo and hi <= 1.0


@pytest.mark.parametrize("name", list(RATES))
def test_every_value_over_an_interval_lies_inside_its_enclosure(name) -> None:
    e = X.lift(RATES[name](P))
    rng = np.random.default_rng(7)
    for _ in range(200):
        lo, hi = sorted(rng.uniform(-0.05, 1.05, 2))
        try:
            got = enclose(e, float(lo), float(hi))
        except Unbounded:
            continue  # refused: no claim made
        for p in np.linspace(lo, hi, 41):
            v = _value(e, p)
            assert got[0] <= v <= got[1], (name, lo, hi, p, v, got)


@pytest.mark.parametrize("name", ["smoothstep", "smoothererstep"])
def test_splitting_proves_a_rate_flat_at_its_end_within_1_that_plain_intervals_do_not(name) -> None:
    """A polynomial rate over its last frame of 30 encloses past 1 in plain interval
    arithmetic (t read several times); with its derivative and split, every piece proves
    it within 1, up to the slack the caller allows, inside the budget."""
    from palladion.morph.enclose import _walk

    e = X.lift(getattr(R, name)(P))
    assert _walk(e, 29 / 30, 1.0, False)[0][1] > 1.0
    assert bounded(e, 29 / 30, 1.0, lambda a, b: a >= 0 and b <= 1 + 1e-6) is None
    assert bounded(e, 29 / 30, 1.0, lambda a, b: a >= 0 and b <= 1.0) is not None  # 1 is reached: only bounded


def _refused(e, lo=0.0, hi=1.0) -> Unbounded | None:
    """The `Unbounded` that refused a piece of [lo, hi], or None where every piece was
    proved inside 0..1; a piece bounded outside 0..1 fails the test (not what is asked)."""
    bad = bounded(e, lo, hi, _inside)
    assert bad is not None, "proved inside 0..1"
    return bad[3]


def test_a_power_whose_exponent_a_where_switches_is_refused() -> None:
    """`where(c, -1.1, p) ** where(c, 2, 3)`, `c` true only within 0.005 of 0.35: where `c`
    is undetermined the exponent's hull holds 2 and 3, and a negative base gives NaN at most
    exponents between, so the varying exponent is refused by name, not given the ends."""
    c = abs(P - 0.35) < 0.005
    e = X.where(c, -1.1, P) ** X.where(c, 2.0, 3.0)
    assert _value(e, 0.35) == pytest.approx(1.21)  # what the renderer draws there: past 1
    with pytest.raises(Unbounded, match="raises to a power whose exponent varies"):
        enclose(e, 0.3, 0.4)
    assert bounded(e, 0.0, 1.0, _inside) is not None


def test_a_condition_on_a_square_root_of_a_negative_value_is_refused() -> None:
    """`where(sqrt(|p - 0.35| - 0.005) >= 0, p, 1.2)`: within 0.005 of 0.35 the root is
    NaN, the comparison false, and the renderer draws 1.2; the root's argument leaves its
    domain there, so the piece is refused by name (no comparison on a NaN is guessed)."""
    e = X.where(X.sqrt(abs(P - 0.35) - 0.005) >= 0, P, 1.2)
    assert _value(e, 0.35) == 1.2
    why = _refused(e)
    assert why is not None and why.words == "takes a square root of a value that may be negative"
    assert bounded(e, 0.0, 0.3, _inside) is None  # where the root is defined: proved


def test_an_undetermined_where_takes_the_hull_of_both_branches() -> None:
    """Over a piece where the condition may switch, the bound is both branches' hull: a
    branch outside 0..1 (2) is inside it, though the other branch stays within."""
    e = X.where(P < 0.5, P, 2.0)
    got = enclose(e, 0.4, 0.6)
    assert got[0] <= 0.4 and got[1] >= 2.0
    bad = bounded(e, 0.0, 1.0, _inside)
    assert bad is not None and bad[3] is None and bad[2][1] >= 2.0


def test_comparisons_are_three_valued_and_and_propagates_unknown() -> None:
    """`(p >= 0) & (p <= 1)` is always true over a piece inside 0..1 and unknown over one
    straddling 1; `not` of unknown stays unknown."""
    inside = (P >= 0) & (P <= 1)
    assert enclose(inside, 0.2, 0.8) == (1.0, 1.0)
    assert enclose(inside, 0.9, 1.1) == (0.0, 1.0)
    assert enclose(X.logical_not(inside), 0.9, 1.1) == (0.0, 1.0)
    assert enclose(X.logical_not(inside), 0.2, 0.8) == (0.0, 0.0)
    assert enclose(inside | (P > 5), 0.9, 1.1) == (0.0, 1.0)


def test_an_infinity_met_by_another_is_refused_by_name() -> None:
    """`p·1e308·10 - p·1e308·10` is inf - inf (NaN) where the renderer computes it: the
    infinity is refused where it arises, before the subtraction."""
    big = P * 1e308 * 10.0
    e = big - big
    assert np.isnan(_value(e, 0.5))
    with pytest.raises(Unbounded, match="past what a number holds"):
        enclose(e, 0.4, 0.6)


def test_an_operation_off_the_list_is_refused_by_name_without_splitting() -> None:
    """A time, a runtime input or a remainder is refused at once, naming it: no narrower
    piece settles it, so the split stops there."""
    from palladion.morph import enclose as E

    for e, words in ((P + X.time(), "reads the scene's time"), (X.mod(P, 1.0), r"takes a remainder \(mod\)"),
                     (P * X.runtime_input(0), "reads a runtime input")):
        budget = [E.BUDGET]
        bad = bounded(e, 0.0, 1.0, _inside, budget=budget)
        assert bad is not None and bad[3] is not None and budget[0] == E.BUDGET - 1
        with pytest.raises(Unbounded, match=words):
            enclose(e, 0.0, 1.0)


def test_a_value_the_renderer_reaches_exactly_bounds_a_domain_exactly() -> None:
    """`sqrt(1 - (1 - p)·(1 - p))` (`slow_into`) and `sqrt(1 - (p - 1) ** 2)`
    (`ease_out_circ`) reach 0 under the root exactly at 0, as the renderer computes them:
    proved, not refused for a rounding the renderer does not make."""
    for e in (X.sqrt(1 - (1 - P) * (1 - P)), X.sqrt(1 - (P - 1) ** 2)):
        assert bounded(e, 0.0, 1 / 30, lambda a, b: 0.0 <= a and b <= 1.0 + 1e-6) is None
