"""`_strip_sample.sampler`: a sampled plot's ordinate read from the samples it
captured when it was plotted, joined as the renderer joins them (straight in the scene),
never from the author's Python function, which may since have changed."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.mobject.values import fold
from palladion.plot import LogBase
from palladion.plot import _strip_sample
from palladion.plot._strip_sample import sampler
from palladion.plot.regions import at_base


def axes(**kw):
    return P.Axes(**{"x_range": (0, 2), "y_range": (0, 4), "x_length": 2, "y_length": 4, "tips": False, **kw})


def at(e, value: float) -> float:
    """A moving height with the domain parameter at `value`."""
    out, = X.substitute((e,), {0: value})
    return float(fold(out))


def refuse_closure(graph):
    def closure(_x):
        raise AssertionError("the author's function was called again")
    graph.underlying_function = closure
    graph.function = closure


def drawn(axes_, graph, x: float) -> float:
    """The oracle: the ordinate the axes read (p2c) at the point of the drawn polyline
    (the node's points joined straight) whose abscissa is `x`, found by bisection on the
    segment that spans it. Valid while the axes are where they were at the plot."""
    rows = np.asarray(graph.node.values)
    for p, q in zip(rows[:-1], rows[1:], strict=True):
        if not (np.isfinite(p).all() and np.isfinite(q).all()):
            continue
        xp, xq = (axes_.p2c([*r, 0.0])[0] for r in (p, q))
        if math.isclose(x, xp, rel_tol=1e-12, abs_tol=1e-12):  # a sample, up to p2c's rounding
            return float(axes_.p2c([*p, 0.0])[1])
        if math.isclose(x, xq, rel_tol=1e-12, abs_tol=1e-12):
            return float(axes_.p2c([*q, 0.0])[1])
        if min(xp, xq) <= x <= max(xp, xq):
            lo, hi = 0.0, 1.0
            for _ in range(200):
                mid = .5 * (lo + hi)
                if (axes_.p2c([*(p + mid * (q - p)), 0.0])[0] < x) == (xp < xq):
                    lo = mid
                else:
                    hi = mid
            return float(axes_.p2c([*(p + lo * (q - p)), 0.0])[1])
    raise AssertionError(f"{x} is on no drawn segment")


# -- the review's repro ------------------------------------------------------------------
def test_a_constant_sample_reads_the_plotted_data_not_the_edited_closure():
    ax = axes()
    gain = 1.
    g = ax.plot(lambda x: gain*x, x_range=(0., 2.), samples=3)
    gain = 2.  # noqa: F841 -- the edit the plot must not see
    refuse_closure(g)
    for x in (0., .25, .5, 1., 1.5, 1.75, 2.):
        y = sampler(g)(x)
        assert type(y) is float
        assert y == pytest.approx(x, abs=1e-12)


def test_a_moving_sample_reads_the_plotted_data_not_the_edited_closure():
    ax = axes()
    gain = 1.
    g = ax.plot(lambda x: gain*x, x_range=(0., 2.), samples=3)
    gain = 2.  # noqa: F841
    refuse_closure(g)
    y = sampler(g)(X.param(0))
    assert isinstance(y, X.Expr)
    for x in (0., .3, 1., 1.6, 2.):
        assert at(y, x) == pytest.approx(x, abs=1e-12)


@pytest.mark.parametrize("x", [0., .4, 1., 1.9, 2.])
def test_a_tracker_driven_sample_follows_the_tracker_over_the_plotted_data(x):
    ax = axes()
    gain = 1.
    g = ax.plot(lambda x: gain*x, x_range=(0., 2.), samples=3)
    gain = 2.  # noqa: F841
    refuse_closure(g)
    y = sampler(g)(P.ValueTracker(x).value)
    assert isinstance(y, X.Expr)
    assert float(at_base([y], "test")[0]) == pytest.approx(x, abs=1e-12)


# -- joined as the renderer joins them -----------------------------------------------------
def test_between_samples_the_height_is_the_straight_segment_not_the_function():
    ax = axes()
    g = ax.plot(lambda x: x*x, x_range=(0., 2.), samples=3)  # samples at 0, 1, 2
    assert sampler(g)(.5) == pytest.approx(.5)  # the chord, not .25
    assert sampler(g)(1.5) == pytest.approx(2.5)
    assert at(sampler(g)(X.param(0)), 1.5) == pytest.approx(2.5)


def _transformed():
    return axes(x_range=(-1, 3), y_range=(-2, 5)).rotate(.4).scale(.7).shift(1.3*P.RIGHT + .6*P.UP)


def _log_y():
    return P.Axes(x_range=(0, 2), y_range=(-1, 3), x_length=4, y_length=3, tips=False,
                  y_axis_config={"scaling": LogBase()})


def _log_x():
    return P.Axes(x_range=(-1, 1), y_range=(0, 4), x_length=4, y_length=3, tips=False,
                  x_axis_config={"scaling": LogBase()})


@pytest.mark.parametrize("make, fn, x_range, xs", [
    (_transformed, lambda x: math.sin(x) + x, (-1., 3.), [-1., -.37, .2, 1.11, 2.9, 3.]),
    (_log_y, lambda x: 10**(x*x/2) + .2, (0., 2.), [0., .3, .71, 1.4, 2.]),
    (_log_x, lambda x: math.log10(x) + 2, (-1., 1.), [.1, .17, .5, 2., 7.3, 10.]),
], ids=["rotated-scaled-shifted", "log-y", "log-x"])
def test_heights_lie_on_the_drawn_polyline(make, fn, x_range, xs):
    ax = make()
    g = ax.plot(fn, x_range=x_range, samples=7)
    refuse_closure(g)
    moving = sampler(g)(X.param(0))
    for x in xs:
        want = drawn(ax, g, x)
        assert sampler(g)(x) == pytest.approx(want, rel=1e-9, abs=1e-9)
        assert at(moving, x) == pytest.approx(want, rel=1e-9, abs=1e-9)


def test_moving_the_axes_and_graph_together_after_the_plot_changes_nothing():
    ax = _transformed()
    g = ax.plot(lambda x: math.cos(x), x_range=(-1., 3.), samples=9)
    before = [sampler(g)(x) for x in (-.5, 1., 2.2)]
    P.VGroup(ax, g).shift(2*P.LEFT).rotate(1.)
    assert [sampler(g)(x) for x in (-.5, 1., 2.2)] == pytest.approx(before, abs=1e-12)


def test_a_descending_range_reads_the_same_data():
    ax = axes()
    g = ax.plot(lambda x: x, x_range=(2., 0.), samples=3)
    for x in (0., .7, 2.):
        assert sampler(g)(x) == pytest.approx(x, abs=1e-12)
        assert at(sampler(g)(X.param(0)), x) == pytest.approx(x, abs=1e-12)


# -- what the samples do not answer -------------------------------------------------------
@pytest.mark.parametrize("x", [-.1, 2.5])
def test_outside_the_plotted_range_a_constant_is_refused_and_a_moving_one_is_nan(x):
    ax = axes(x_range=(-1, 3))
    g = ax.plot(lambda x: x, x_range=(0., 2.), samples=3)
    with pytest.raises(ValueError, match="outside the samples"):
        sampler(g)(x)
    assert math.isnan(at(sampler(g)(X.param(0)), x))


def test_pieces_split_at_a_discontinuity_are_read_apart_and_the_break_has_no_height():
    ax = axes(x_range=(0, 2), y_range=(0, 4))
    g = ax.plot(lambda x: x if x < 1 else x + 1, x_range=(0., 2.), discontinuities=[1.], samples=3)
    moving = sampler(g)(X.param(0))
    for x, want in ((.5, .5), (1. - 2e-8, 1. - 2e-8), (1.5, 2.5), (2., 3.)):
        assert sampler(g)(x) == pytest.approx(want, abs=1e-9)
        assert at(moving, x) == pytest.approx(want, abs=1e-9)
    with pytest.raises(ValueError, match="outside the samples"):
        sampler(g)(1.)
    assert math.isnan(at(moving, 1.))


def test_a_traced_plot_is_not_a_sampled_one():
    ax = axes()
    with pytest.raises(NotImplementedError, match="formula"):
        sampler(ax.plot(lambda x: x*x))


def test_a_sampled_curve_not_made_by_an_axes_plot_is_refused():
    curve = P.ParametricFunction(lambda t: (t, t, 0), t_range=(0, 1), samples=4)
    with pytest.raises(NotImplementedError, match="axes.plot"):
        sampler(curve)


def test_a_sampler_reads_the_samples_back_once_for_every_cell(monkeypatch):
    ax = _transformed()
    g = ax.plot(lambda x: math.sin(x) + x, x_range=(-1., 3.), samples=9)
    calls = 0
    original = _strip_sample._pieces

    def counted(graph):
        nonlocal calls
        calls += 1
        return original(graph)

    monkeypatch.setattr(_strip_sample, "_pieces", counted)
    at_x = sampler(g)
    xs = np.linspace(-1., 3., 40)
    fixed = [at_x(x) for x in xs]
    moving = at_x(X.param(0))
    assert calls == 1
    assert fixed == [sampler(g)(x) for x in xs]
    assert [at(moving, x) for x in xs] == pytest.approx(fixed, abs=1e-12)


# -- the plotted endpoints, whatever the x scaling's round trip gives --------------------------
def _log_x_thousands():
    return P.Axes(x_range=(3, 4), y_range=(0, 4), x_length=4, y_length=3, tips=False,
                  x_axis_config={"scaling": LogBase()})


def test_a_log_axis_reads_its_plotted_endpoints_though_the_logarithm_rounds_below_them():
    assert math.log(1000., 10) < 3.  # the round trip that put the left end outside the samples
    ax = _log_x_thousands()
    g = ax.plot(lambda x: math.log10(x) - 2, x_range=(3., 4.), samples=5)
    refuse_closure(g)
    moving = sampler(g)(X.param(0))
    for x in (1000., 10000.):
        want = drawn(ax, g, x)
        assert sampler(g)(x) == pytest.approx(want, rel=1e-12)
        assert at(moving, x) == pytest.approx(want, rel=1e-12)
    with pytest.raises(ValueError, match="outside the samples"):
        sampler(g)(999.99)
    assert math.isnan(at(moving, 999.99))


def test_a_log_axis_keeps_a_discontinuitys_gap_while_reading_the_pieces_ends():
    ax = _log_x_thousands()
    g = ax.plot(lambda x: math.log10(x) - 2, x_range=(3., 4.), discontinuities=[3.5], dt=1e-3, samples=5)
    moving = sampler(g)(X.param(0))
    for x in (1000., 10**(3.5 - 1e-3), 10**(3.5 + 1e-3), 10000.):
        assert math.isfinite(sampler(g)(x))
        assert math.isfinite(at(moving, x))
    with pytest.raises(ValueError, match="outside the samples"):
        sampler(g)(10**3.5)
    assert math.isnan(at(moving, 10**3.5))


def test_strips_on_a_log_axis_reach_the_plotted_ends():
    ax = _log_x_thousands()
    g = ax.plot(lambda x: math.log10(x) - 2, x_range=(3., 4.), samples=5)
    rects = ax.get_riemann_rectangles(g, x_range=(1000., 10000.), count=3, input_sample_type="left")
    assert len(rects) == 3


# -- a FunctionGraph made on its own: its samples are its data --------------------------------
def _centered():
    return P.Axes(x_range=(0, 2), y_range=(0, 4), x_length=2, y_length=4, tips=False)  # data y 2 at the origin


def test_a_standalone_sampled_function_graph_reads_its_own_samples_not_the_axes_map():
    from palladion.plot.graphing import _strip_reader

    ax = _centered()
    lower = P.FunctionGraph(lambda x: 1. + 0*x, x_range=(0., 2.), samples=3)
    refuse_closure(lower)
    for read in (sampler(lower), _strip_reader(ax, lower)):
        for x in (0., .5, 2.):
            assert read(x) == pytest.approx(1., abs=1e-12)  # not 3, the axes' reading of scene y 1
        assert at(read(X.param(0)), 1.3) == pytest.approx(1., abs=1e-12)
    lower.shift(P.UP)  # its data stay what it was made from, as Manim's underlying_function
    assert sampler(lower)(.5) == pytest.approx(1., abs=1e-12)


def test_a_standalone_sampled_function_graph_is_joined_straight_and_split_at_its_breaks():
    g = P.FunctionGraph(lambda x: x*x, x_range=(0., 2.), discontinuities=[1.], dt=.1, samples=3)
    refuse_closure(g)
    assert sampler(g)(.225) == pytest.approx(.5 * .45**2)  # the chord from the sample at 0 to the one at .45
    assert sampler(g)(1.1) == pytest.approx(1.21)  # the second piece starts at its own sample
    with pytest.raises(ValueError, match="outside the samples"):
        sampler(g)(1.)


def test_a_strip_under_a_plot_stands_on_a_standalone_graphs_data():
    ax = _centered()
    top = ax.plot(lambda x: 2. + 0*x, x_range=(0., 2.))
    lower = P.FunctionGraph(lambda x: 1. + 0*x, x_range=(0., 2.), samples=3)
    rect, = ax.get_riemann_rectangles(top, x_range=(0., 2.), count=1, bounded_graph=lower)
    assert float(rect.get_bottom()[1]) == pytest.approx(ax.c2p(0, 1)[1], abs=1e-9)  # not data 3
    assert float(rect.get_top()[1]) == pytest.approx(ax.c2p(0, 2)[1], abs=1e-9)


def test_a_bare_parametric_curve_still_reads_through_the_receiving_axes():
    from palladion.plot.graphing import _strip_reader

    ax = _centered()
    curve = P.ParametricFunction(lambda t: (t - 1, t - 1, 0), t_range=(0, 2), samples=4)
    assert _strip_reader(ax, curve)(.5) == pytest.approx(ax.p2c(ax.i2gp(.5, curve))[1])


# -- the pieces are the ones sampled ------------------------------------------------------------
@pytest.mark.parametrize("make", [
    lambda breaks: axes().plot(lambda x: x, x_range=(0., 2.), discontinuities=breaks, dt=.1, samples=10),
    lambda breaks: P.FunctionGraph(lambda x: x, x_range=(0., 2.), discontinuities=breaks, dt=.1, samples=10),
], ids=["plot", "standalone"])
def test_editing_the_discontinuities_after_sampling_does_not_move_the_samples(make):
    breaks = [1.]
    g = make(breaks)
    before = g._boundary_times()
    breaks[0] = 1.5
    assert g._boundary_times() == before
    for x in (.7, 1.5, 1.95):
        assert sampler(g)(x) == pytest.approx(x, abs=1e-12)
    with pytest.raises(ValueError, match="outside the samples"):
        sampler(g)(1.)


def test_nonuniform_standalone_chords_agree_for_fixed_and_moving_inputs():
    graph = P.FunctionGraph(lambda x: x*x, x_range=(0., 2.), scaling=LogBase(), samples=3)
    read = sampler(graph)
    live = read(X.param(0))
    # Samples at x=1, 10, 100. Segment midpoints are in x, not log(x).
    for x, y in [(1., 1.), (5.5, 50.5), (10., 100.), (55., 5050.), (100., 10000.)]:
        assert read(x) == pytest.approx(y)
        assert at(live, x) == pytest.approx(y)
