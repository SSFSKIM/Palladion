"""An antiderivative integrates the graph as it was captured (its traced formula, or the
chords of its samples), never the author's Python read again later."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.core import Tracker
from palladion.plot import Axes
from palladion.plot._strip_sample import OutsideSamples

from .test_curves import _traced

TRAPEZOID_17 = 2.671875  # 17 trapezoid points of x^2 over [0, 2]


def _end(ax, graph) -> float:
    return ax.p2c(graph.get_end())[1]


def _counted(read_k):
    calls = []

    def f(x):
        calls.append(x)
        return read_k() * x * x

    return f, calls


@pytest.mark.parametrize("vectorized", [False, True])
def test_a_traced_formula_is_integrated_not_a_later_binding(vectorized) -> None:
    ax = Axes()
    k = 1.0
    g = ax.plot(lambda x: k * x * x, x_range=(0, 2))
    k = 4.0
    a = ax.plot_antiderivative_graph(g, x_range=(0, 2), samples=17, use_vectorized=vectorized)
    assert _end(ax, a) == pytest.approx(TRAPEZOID_17, rel=1e-12)
    assert k == 4.0


@pytest.mark.parametrize("vectorized", [False, True])
def test_sampled_chords_are_integrated_with_the_requested_trapezoid(vectorized) -> None:
    ax = Axes()
    k = [1.0]
    f, calls = _counted(lambda: k[0])
    g = ax.plot(f, x_range=(0, 2), samples=3)
    calls.clear()
    k[0] = 4.0
    a = ax.plot_antiderivative_graph(g, x_range=(0, 2), samples=17, use_vectorized=vectorized)
    # chords (0,0)-(1,1)-(2,4): 1/2 + 5/2, exact since x = 1 is a trapezoid point
    assert _end(ax, a) == pytest.approx(3.0, rel=1e-12)
    assert calls == []


def test_a_sampled_graph_defaults_to_its_data_and_is_not_extrapolated() -> None:
    ax = Axes()
    a = ax.plot_antiderivative_graph(ax.plot(lambda x: x * x, x_range=(0, 2), samples=3), samples=17)
    assert ax.p2c(a.get_start())[0] == pytest.approx(0.0, abs=1e-12)
    assert ax.p2c(a.get_end())[0] == pytest.approx(2.0, rel=1e-12)
    with pytest.raises(OutsideSamples):  # [0, x] leaves the data
        ax.plot_antiderivative_graph(ax.plot(lambda x: x * x, x_range=(1, 3), samples=3))
    # Between a discontinuity's pieces the samples hold nothing: a sum that reads there is
    # refused, not read across the jump; one inside a piece is the chords'.
    step = ax.plot(lambda x: math.floor(x) + 1, x_range=(0, 2), discontinuities=[1], samples=8)
    assert _end(ax, ax.plot_antiderivative_graph(step, x_range=(0, 0.9), samples=17)) == pytest.approx(0.9)
    with pytest.raises(OutsideSamples, match="plot_antiderivative_graph"):
        ax.plot_antiderivative_graph(step, x_range=(0, 2), samples=17)


def test_a_live_formula_is_traced_once_without_the_authors_function() -> None:
    ax = Axes()
    k = Tracker().read("value")
    f, calls = _counted(lambda: k)
    g = ax.plot(f, x_range=(0, 2))
    calls.clear()
    lift = Tracker().read("value")
    for graph, y0 in ((g, 1.0), (ax.plot(lambda x: x * x, x_range=(0, 2)), lift)):
        a = ax.plot_antiderivative_graph(graph, y_intercept=y0, x_range=(0, 2), samples=17)
        for v in (0.5, 2.0):
            want = (v if graph is g else 1.0) * TRAPEZOID_17 + (1.0 if graph is g else v)
            np.testing.assert_allclose(_traced(a, 2.0, v), ax.c2p(2.0, want)[:2], rtol=1e-12)
    assert calls == []


def test_a_moving_range_reads_the_chords_and_has_no_value_past_them() -> None:
    ax = Axes()
    k = [1.0]
    f, calls = _counted(lambda: k[0])
    g = ax.plot(f, x_range=(0, 2), samples=3)
    calls.clear()
    k[0] = 4.0
    end = Tracker().read("value")
    a = ax.plot_antiderivative_graph(g, x_range=(0, end), samples=17)
    assert calls == []
    for v in (2.0, 1.5):  # the parameter's end, x = v
        xs = np.linspace(0, v, 17)
        want = np.trapezoid(np.interp(xs, [0, 1, 2], [0, 1, 4]), xs)
        np.testing.assert_allclose(_traced(a, 1.0, v), ax.c2p(v, want)[:2], rtol=1e-12)
    assert np.isnan(_traced(a, 1.0, 3.0)).any()  # past the samples: a gap, not a bridge


def test_no_trapezoid_may_jump_over_a_gap_even_if_neither_end_falls_in_it():
    ax = Axes()
    step = ax.plot(lambda x: float(x >= 1), x_range=(0, 2), discontinuities=[1], samples=8)
    with pytest.raises(OutsideSamples, match="plot_antiderivative_graph"):
        ax.plot_antiderivative_graph(step, x_range=(1.5, 2.), samples=2)
    end = Tracker().read("value")
    a = ax.plot_antiderivative_graph(step, x_range=(0, end), samples=2)
    assert np.isnan(_traced(a, 1., 2.)).any()


@pytest.mark.parametrize("fn, samples", [
    (lambda x: (x + 2.)*x/3., None),
    (lambda x: np.sin(x), None),
    (lambda x: 2.5, None),
    (lambda x: x*x, 11),
])
def test_closed_batches_keep_the_scalar_trapezoid_samples(fn, samples):
    ax = Axes(x_range=(0, 2), y_range=(0, 5), tips=False)
    graph = ax.plot(fn, x_range=(0., 2.), samples=samples)
    a = ax.plot_antiderivative_graph(graph, samples=29, x_range=(0., 2.))
    grid = np.linspace(0., 2., 11)
    values = [fn(v) for v in grid]
    for row in a.node.values[::67]:
        x, y = ax.p2c((*row, 0.))
        xs = np.linspace(0., x, 29)
        ys = np.interp(xs, grid, values) if samples else [fn(v) for v in xs]
        assert y == pytest.approx(np.trapezoid(ys, xs), abs=1e-12)
