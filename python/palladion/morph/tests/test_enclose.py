"""`enclose`'s bound is sound: every value a rate function takes over an interval, as the
build's evaluator computes it, lies inside the enclosure of its expression there."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion import rate as R
from palladion.morph.enclose import bounded, enclose

RATES = {
    "smooth": R.smooth, "smoothstep": R.smoothstep, "there_and_back": R.there_and_back, "wiggle": R.wiggle,
    "running_start": R.running_start, "ease_out_back": R.ease_out_back, "ease_in_out_elastic": R.ease_in_out_elastic,
    "ease_in_out_circ": R.ease_in_out_circ, "ease_in_out_expo": R.ease_in_out_expo,
    "squish_rate_func(ease_out_back, 0.34, 0.345)": R.squish_rate_func(R.ease_out_back, 0.34, 0.345),
    "p + 6p(1 - p)": lambda p: p + 6 * p * (1 - p),
}


@pytest.mark.parametrize("name", list(RATES))
def test_every_value_over_an_interval_lies_inside_its_enclosure(name) -> None:
    fn = RATES[name]
    e = X.lift(fn(X.param(0)))
    rng = np.random.default_rng(7)
    for _ in range(200):
        lo, hi = sorted(rng.uniform(-0.05, 1.05, 2))
        got = enclose(e, float(lo), float(hi))
        if got is None:
            continue  # unbounded: no claim made
        for p in np.linspace(lo, hi, 41):
            v = float(X._evaluate(X.substitute([e], {0: float(p)})[0]))
            assert got[0] <= v <= got[1], (name, lo, hi, p, v, got)


@pytest.mark.parametrize("name", ["smoothstep", "smoothererstep"])
def test_splitting_proves_a_rate_flat_at_its_end_within_1_that_plain_intervals_do_not(name) -> None:
    """A polynomial rate over its last frame of 30 encloses past 1 in plain interval
    arithmetic (t read several times); with its derivative and split, every piece proves
    it within 1, up to the slack the caller allows, inside the budget."""
    from palladion.morph.enclose import _walk

    e = X.lift(getattr(R, name)(X.param(0)))
    assert _walk(e, 29 / 30, 1.0, False)[0][1] > 1.0
    assert bounded(e, 29 / 30, 1.0, lambda a, b: a >= 0 and b <= 1 + 1e-6) is None
    assert bounded(e, 29 / 30, 1.0, lambda a, b: a >= 0 and b <= 1.0) is not None  # 1 is reached: only bounded
