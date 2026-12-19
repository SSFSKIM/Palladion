"""Analytic plot attachments: differentiate the trace, then bind the follower's parameter."""

from __future__ import annotations

import math

import pytest

from palladion import expr as X
from palladion.plot._derivative import derivative


def at(slopes, x):
    return tuple(map(float, X.substitute(slopes, {0: x})))


def test_curve_components_through_zero_and_negative_bases():
    slopes = derivative(X.trace(lambda x: (x, x**2, X.sin(20 * x), 1 / (1 + x * x))))
    for x in (-1.5, 0, 0.375):
        assert at(slopes, x) == pytest.approx((1, 2 * x, 20 * math.cos(20 * x), -2 * x / (1 + x * x)**2))


def test_only_the_curve_parameter_is_seeded_and_coefficients_stay_live():
    t, r, u, y = X.time(), X.read(object()), X.runtime_input(0), X.param(1)
    x = X.param()
    slopes = derivative((r * X.sin(x + t) + u * x**2 + y * x, t, r, u, y))
    # Binding x to another time expression is not a request for a time derivative.
    bound = X.substitute(slopes, {0: 2 * t})
    for time, read, slider, other in ((0, 4, 2, -1), (0.5, -2, 3, 7)):
        values = {t: time, r: read, u: slider, y: other}
        got = X.replace_leaves(bound, values.get)
        want = read * math.cos(3 * time) + 4 * slider * time + other
        assert tuple(map(float, got)) == pytest.approx((want, 0, 0, 0, 0))


def test_a_read_that_only_offsets_the_curve_does_not_bind_its_tangent():
    x, r = X.param(), X.read(object())
    curve = X.where(x < r, x + r, x - r)
    assert at(derivative((curve, X.minimum(x + r, x), X.maximum(x, x - r))), 0) == (1, 1, 1)


def test_power_has_two_partials_but_zero_tangents_do_not_multiply_singular_factors():
    x = X.param()
    slopes = derivative(((x + 2)**x, x**0, 0**(x + 1), X.sqrt(x**4), x**(x * x + 2)))
    assert at(slopes, 0) == pytest.approx((math.log(2), 0, 0, 0, 0))
    assert at(slopes, 1) == pytest.approx((1 + 3 * math.log(3), 0, 0, 2, 3))
    # A negative base with a locally constant exponent: the log term is inactive.
    assert at(derivative((x**((x + 1)**2 + 3),)), -1) == (3,)


def test_chain_factors_and_atan2_argument_order():
    x = X.param()
    u = -2 * x
    slopes = derivative((X.cos(u), X.tan(u), X.arcsin(u), X.arccos(u), X.arctan(u),
                         X.sinh(u), X.cosh(u), X.tanh(u), X.exp(u), X.log(u), X.sqrt(u),
                         X.arctan2(3 * x, x - 1)))
    a = 0.5
    assert at(slopes, -0.25) == pytest.approx((
        2 * math.sin(a), -2 / math.cos(a)**2, -2 / math.sqrt(1 - a * a), 2 / math.sqrt(1 - a * a),
        -2 / (1 + a * a), -2 * math.cosh(a), -2 * math.sinh(a), -2 / math.cosh(a)**2,
        -2 * math.exp(a), -2 / a, -1 / math.sqrt(a), -3 / (0.75**2 + 1.25**2)))


def test_piecewise_slopes_use_the_evaluators_natural_side_even_at_signed_zero():
    x = X.param()
    slopes = derivative((X.where(x < 0, x**2, 3 * x), abs(x), X.minimum(x, 0), X.maximum(x, 0),
                         X.floor(x), X.ceil(x)))
    assert at(slopes, -2) == (-4, -1, 1, 0, 0, 0)
    assert at(slopes, -0.0) == (3, -1, 1, 0, 0, 0)
    assert at(slopes, 0.0) == (3, 1, 0, 1, 0, 0)
    assert at(slopes, 2) == (3, 1, 0, 1, 0, 0)


def test_no_derivative_needed_for_a_predicate_or_an_independent_coefficient():
    x = X.param()
    table = X.SampledTable(0, 1, [0, 2])
    coeff = X.summation(3, lambda k: k + X.param(1))
    slopes = derivative((X.where(X.sampled(table, x) < 1, x * coeff, -x),))
    bound = X.substitute(slopes, {1: 2})
    assert at(bound, 0.25) == (9,)
    assert at(bound, 0.5) == (-1,)


@pytest.mark.parametrize("name, term", [
    ("Sampled", X.sampled(X.SampledTable(0, 1, [0, 1]), X.param())),
    ("Loop", X.summation(5, lambda k: X.param() * k)),
    ("Mod", X.param() % 2),
])
def test_unsupported_derivative_names_the_operation_and_a_way_out(name, term):
    with pytest.raises(NotImplementedError, match=rf"{name}.*rewrite"):
        derivative((X.sin(term),))


def test_deep_diamond_shared_across_components_stays_linear():
    x = X.param()
    y = x
    for _ in range(2000):
        y = y * y + x
    a, b = derivative((y, y + 1))
    graph = X.Graph()
    graph.index(a)
    graph.index(b)
    assert any(leaf is x for leaf in X.leaves(a))
    assert len(graph.nodes) < 20 * 2000


def test_ordinary_zero_slopes_keep_their_derivatives_but_zero_over_zero_is_guarded():
    x = X.param()
    slopes = derivative((2 * X.cos(x), X.exp(x*x), x*x / (1 + x), X.arctan2(x*x, 1)))
    assert at(slopes, 0) == (0, 0, 0, 0)
    assert at(derivative(slopes), 0) == pytest.approx((-2, 2, 2, 2))
    assert at(derivative((x*x / X.floor(x), X.arctan2(x, x))), 0) == (0, 0)
