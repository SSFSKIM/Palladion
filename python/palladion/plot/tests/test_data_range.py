"""`data_range`: round limits and a step from data (the adaptive layout design, section 1)."""

from __future__ import annotations

import math
import random

import pytest

import palladion as P


def test_ordinary_data_get_round_limits_that_contain_them() -> None:
    assert P.data_range([.316, .352, .364, 1.]) == (.2, 1., .2)
    assert P.data_range([3, 47, 12]) == (0., 50., 10.)
    r = P.data_range([1, 9])
    assert (r.low, r.high, r.step) == r == (0., 10., 2.)


def test_zero_is_taken_in_when_asked_for() -> None:
    assert P.data_range([.316, .9], zero=True) == (0., 1., .2)
    assert P.data_range([-7, -3], zero=True) == (-8., 0., 2.)
    assert P.data_range([2010, 2020]).low == 2010


def test_negative_data() -> None:
    assert P.data_range([-7, -3]) == (-7., -3., 1.)
    assert P.data_range([-1.2, 2.3]) == (-2., 3., 1.)


def test_constant_data_get_room_on_both_sides() -> None:
    assert P.data_range([3, 3]) == (2., 4., .5)
    assert P.data_range([0]) == (-1., 1., .5)
    assert P.data_range([0, 0], zero=True) == (0., 1., .2)
    assert P.data_range([4], zero=True) == (0., 4., 1.)
    low, high, step = P.data_range([2e-9])
    assert low <= 2e-9 <= high < 1e-8 and step < high


def test_tiny_and_huge_data_print_as_round_numbers() -> None:
    assert [repr(v) for v in P.data_range([0, 9.3e-7])] == ["0.0", "1e-06", "2e-07"]
    assert P.data_range([0, 9.3e20]) == (0., 1e21, 2e20)
    assert [repr(v) for v in P.data_range([0, .29])] == ["0.0", "0.3", "0.1"]


def test_any_data_are_contained_in_whole_steps() -> None:
    rng = random.Random(7)
    for _ in range(3000):
        scale = 10. ** rng.uniform(-200, 200)
        offset = rng.choice((0., scale, 100 * scale))
        values = [offset + rng.uniform(-1, 1) * scale for _ in range(rng.randint(1, 5))]
        low, high, step = P.data_range(values)
        assert low <= min(values) and max(values) <= high and step > 0, values
        n = (high - low) / step
        assert abs(n - round(n)) < 1e-6 and 1 <= round(n) <= 12, values
        spread = max(values) - min(values)
        assert spread == 0 or high - low <= 3.5 * spread, values


def test_what_an_author_holds_as_data() -> None:
    """Series, a dict of values by name, a generator, and curves over a domain."""
    assert P.data_range([[1, 2], (3, 9)]) == P.data_range([1, 9])
    assert P.data_range({"a": 1, "b": 9}) == P.data_range([1, 9])
    assert P.data_range(v for v in (1, 9)) == P.data_range([1, 9])
    assert P.data_range(lambda t: math.exp(-t), over=(0, 2), zero=True) == (0., 1., .2)
    assert P.data_range([lambda t: t, lambda t: -t, 5], over=(0, 2)) == P.data_range([-2, 5])
    assert P.data_range(lambda t: P.expr.exp(t), over=(0, 1)) == P.data_range([1, math.e])


def test_a_peak_between_samples_is_contained() -> None:
    # the peak is .8 at an awkward place, and its neighbours stay under .8
    top = 1 / math.pi
    low, high, step = P.data_range(lambda t: .8000001 - 50 * (t - top)**2, over=(0, 1), zero=True)
    assert high > .8000001


@pytest.mark.parametrize("values, kwargs, words", [
    ([], {}, "no values"),
    ([1, float("nan")], {}, "nan"),
    ([1, math.inf], {}, "inf"),
    ([1, "2"], {}, "'2'"),
    (lambda t: t, {}, r"over=\(low, high\)"),
    ([1, 2], {"over": (0, 1)}, "over="),
    (lambda t: 1 / t, {"over": (0, 1)}, "at 0"),
    (lambda t: t, {"over": (1, 1)}, "over="),
])
def test_what_is_refused_is_named(values, kwargs, words) -> None:
    with pytest.raises((TypeError, ValueError), match=words) as e:
        P.data_range(values, **kwargs)
    assert "data_range" in str(e.value)
