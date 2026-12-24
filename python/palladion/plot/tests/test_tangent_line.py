"""`ax.get_tangent_line` and `ax.get_secant_line`: at every frame through their points of the drawn curve, along
it, as long as they are said to be, on axes of any units and scales."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.ir.diagnostics import DiagnosticError
from palladion.plot.regions import at_base


def cbrt(x):
    return X.where(x < 0, -1., 1.) * abs(x)**(1 / 3)


def number(x):
    """A function that takes numbers alone, which a plot samples."""
    return math.sin(float(x))


def axes(**more):
    return P.Axes(**({"x_range": (0, 4), "y_range": (-2, 10), "x_length": 8, "y_length": 5, "tips": False} | more))


CASES = {  # the axes, the curve, the walk of x, the kwargs of its plot
    "unequal units": (axes, lambda x: x * x / 2, (0, 4), {}),
    "a log y": (lambda: axes(y_range=(-1, 2), y_axis_config={"scaling": P.LogBase()}), lambda x: .1 + x * x, (.5, 3.9), {}),
    "a log x": (lambda: axes(x_range=(0, 2), x_axis_config={"scaling": P.LogBase()}), lambda x: .05 * x, (1, 100), {}),
    "upright at its start": (axes, lambda x: 4 * X.sqrt(x), (0, 4), {}),
    "upright on the way": (lambda: axes(x_range=(-2, 2), y_range=(-2, 2)), cbrt, (-2, 2), {}),
    "a cut": (axes, lambda x: 1 / (x - 5) + x, (.2, 3), {"discontinuities": [3.5], "dt": .1}),
    "sampled": (axes, number, (0, 4), {"samples": 401}),
}


def screen(ax, f, x):
    return np.array([float(v) for v in ax.c2p(x, float(f(x)))[:2]])


def along(ax, f, x, low, high, h=1e-6):
    """The drawn curve's direction at `x`, by a difference of its points on screen."""
    a, b = max(low, x - h), min(high, x + h)
    d = screen(ax, f, b) - screen(ax, f, a)
    return d / np.hypot(*d)


def ends(ev, key, frame):
    at = ev.points(key, frame)[:, :2]
    return at[0], at[-1]


def value(ax, f, x):
    y = f(x)
    return at_base(y, "a test") if isinstance(y, X.Expr) else y


@pytest.mark.parametrize("case", CASES)
def test_a_tangent_slides_along_its_curve(case, tmp_path, pld_ir):  # noqa: F811
    make, f, (low, high), more = CASES[case]
    ax, x = make(), P.ValueTracker(low, key="x")
    curve = ax.plot(f, **({} if case != "sampled" else {"x_range": (0, 4)}), **more)
    line = ax.get_tangent_line(x.value, curve, length=3, color=P.YELLOW, key="line")
    s = P.Scene(fps=20)
    s.add(ax, x, curve, line, P.Dot((0, line.slope, 0), key="slope"))
    s.play(x.animate(rate_func=P.linear).set_value(high))
    ev = Evaluated(pld_ir, s, tmp_path)
    g = lambda v: value(ax, f, v)  # noqa: E731
    for frame in range(len(ev.frames)):
        at = ev.prop("x", "value", frame)[0]
        a, b = ends(ev, "line", frame)
        np.testing.assert_allclose((a + b) / 2, screen(ax, g, at), atol=1e-4 if case == "sampled" else 1e-9)
        assert np.hypot(*(b - a)) == pytest.approx(3)
        d = (b - a) / 3
        if case.startswith("upright") and abs(at) < 1e-6:
            np.testing.assert_allclose(abs(d), (0, 1), atol=1e-9)
            continue
        np.testing.assert_allclose(d, along(ax, g, at, low, high), atol=1e-2 if case == "sampled" else 2e-4)
        if case == "sampled" or low + 1e-5 < at < high - 1e-5:
            h = 1e-5
            want = math.cos(at) if case == "sampled" else (g(at + h) - g(at - h)) / 2 / h
            assert ev.points("slope", frame)[:, 1].mean() == pytest.approx(want, rel=1e-2 if case == "sampled" else 1e-3, abs=1e-2)


def test_ends_said_in_x(tmp_path, pld_ir):  # noqa: F811
    ax, x = axes(), P.ValueTracker(1, key="x")
    curve = ax.plot(lambda t: t * t / 2)
    s = P.Scene(fps=10)
    s.add(ax, x, curve, ax.get_tangent_line(x.value, curve, x_range=(x.value - .8, x.value + .8), key="near"),
          ax.get_tangent_line(x.value, curve, x_range=(0, 4), key="whole"))
    s.play(x.animate.set_value(3))
    ev = Evaluated(pld_ir, s, tmp_path)
    for frame in range(len(ev.frames)):
        at = ev.prop("x", "value", frame)[0]
        for key, reach in (("near", (at - .8, at + .8)), ("whole", (0, 4))):
            np.testing.assert_allclose(ends(ev, key, frame), [ax.c2p(v, at * at / 2 + at * (v - at))[:2] for v in reach], atol=1e-9)


def test_a_secant_closes_in_on_the_tangent_and_passes_it(tmp_path, pld_ir):  # noqa: F811
    ax, h = axes(), P.ValueTracker(2, key="h")
    f = lambda t: t * t / 2  # noqa: E731
    curve = ax.plot(f)
    line = ax.get_secant_line(1.5, 1.5 + h.value, curve, length=3, key="line")
    s = P.Scene(fps=20)
    s.add(ax, h, curve, line, P.Dot((0, line.slope, 0), key="slope"))
    s.play(h.animate(rate_func=P.linear).set_value(0))
    s.wait(.2)
    s.play(h.animate(rate_func=P.linear).set_value(-1))
    ev, met = Evaluated(pld_ir, s, tmp_path), 0
    for frame in range(len(ev.frames)):
        w = ev.prop("h", "value", frame)[0]
        p, q = screen(ax, f, 1.5), screen(ax, f, 1.5 + w)
        a, b = ends(ev, "line", frame)
        d = b - a
        reach = max(3, np.hypot(*(q - p)))
        assert np.hypot(*d) == pytest.approx(reach) and d[0] > 0
        for point in (p, q):
            assert abs(d[0] * (point - a)[1] - d[1] * (point - a)[0]) / reach < 1e-7
        np.testing.assert_allclose((a + b) / 2, (p + q) / 2, atol=1e-9)
        assert ev.points("slope", frame)[:, 1].mean() == pytest.approx(1.5 + w / 2, abs=1e-6)
        met += w == 0
    assert met >= 4


def test_a_circle_and_a_spiral_have_tangents(tmp_path, pld_ir):  # noqa: F811
    ax, t = axes(x_range=(-2, 2), y_range=(-2, 2), x_length=6), P.ValueTracker(0, key="t")
    curves = {"circle": (ax.plot_parametric_curve(lambda u: (X.cos(u), X.sin(u)), t_range=(0, P.TAU)),
                         lambda u: (math.cos(u), math.sin(u))),
              "spiral": (ax.plot_polar_graph(lambda u: u / 4, theta_range=(0, P.TAU)),
                         lambda u: (u / 4 * math.cos(u), u / 4 * math.sin(u)))}
    s = P.Scene(fps=20)
    s.add(ax, t, *(c for c, _ in curves.values()),
          *(ax.get_tangent_line(t.value, c, length=2, key=k) for k, (c, _) in curves.items()))
    s.play(t.animate(rate_func=P.linear).set_value(P.TAU))
    ev = Evaluated(pld_ir, s, tmp_path)
    for frame in range(len(ev.frames)):
        u = ev.prop("t", "value", frame)[0]
        for key, (_, f) in curves.items():
            a, b = ends(ev, key, frame)
            np.testing.assert_allclose((a + b) / 2, ax.c2p(*f(u))[:2], atol=1e-9)
            step = np.subtract(ax.c2p(*f(u + 1e-6))[:2], ax.c2p(*f(u - 1e-6))[:2])
            np.testing.assert_allclose((b - a) / 2, step / np.hypot(*step), atol=1e-6)


def test_the_axes_close_in_and_the_tangent_keeps_its_length(tmp_path, pld_ir):  # noqa: F811
    view, up = P.LiveRange((0, 4), (1.6, 2.4)), P.LiveRange((-2, 10), (1, 3))
    ax = P.Axes(x_range=view, y_range=up, within=P.Area(-5, -3, 5, 3))
    curve = ax.plot(lambda x: x * x / 2)
    lines = [ax.get_tangent_line(x, curve, length=3, key=k) for x, k in ((2, "stays"), (3.5, "leaves"))]
    s = P.Scene(fps=20)
    s.add(ax, curve, *lines, P.Dot(ax.c2p(2, 2), key="at"), P.Dot(ax.c2p(2.01, 2.02), key="on"))
    s.play(view.to(1), up.to(1))
    ev = Evaluated(pld_ir, s, tmp_path)
    for frame in range(len(ev.frames)):
        a, b = ends(ev, "stays", frame)
        at, on = (ev.points(k, frame)[:, :2].mean(axis=0) for k in ("at", "on"))
        np.testing.assert_allclose((a + b) / 2, at, atol=1e-3)
        np.testing.assert_allclose((b - a) / 3, (on - at) / np.hypot(*(on - at)), atol=2e-3)
    shown = [float.fromhex(ev.node(k, len(ev.frames) - 1)["opacity"]) for k in ("stays", "leaves")]
    assert shown == [1, 0]


@pytest.mark.parametrize("which", ["length", "x_range", "secant", "steep"])
def test_a_view_that_narrows_cuts_it_where_the_axes_end(which, tmp_path, pld_ir):  # noqa: F811
    view, up = P.LiveRange((0, 4), (1.6, 2.4)), P.LiveRange((-2, 10), (1, 3))
    ax = P.Axes(x_range=view, y_range=up, within=P.Area(-5, -3, 5, 3)).rotate(.3, about_point=P.ORIGIN).shift(P.UP)
    x = P.ValueTracker(1.7, key="x")
    curve = ax.plot(lambda t: 40 * (t - 2) + 2 if which == "steep" else t * t / 2)
    line = {"length": lambda: ax.get_tangent_line(x.value, curve, length=9, key="line"),
            "x_range": lambda: ax.get_tangent_line(x.value, curve, x_range=(0, 4), key="line"),
            "secant": lambda: ax.get_secant_line(1, x.value, curve, length=30, key="line"),
            "steep": lambda: ax.get_tangent_line(x.value + .3, curve, length=20, key="line")}[which]()
    s = P.Scene(fps=20)
    s.add(ax, curve, line)
    s.play(view.to(1), up.to(1), *([] if which == "steep" else [x.animate.set_value(2.3)]))
    ev = Evaluated(pld_ir, s, tmp_path)
    corner, right = np.asarray(ax.x_axis.get_start())[:2], np.asarray(ax.x_axis.get_end())[:2]
    foot, top = np.asarray(ax.y_axis.get_start())[:2], np.asarray(ax.y_axis.get_end())[:2]
    size, cut = np.array([np.hypot(*(right - corner)), np.hypot(*(top - foot))]), 0
    for frame in range(len(ev.frames)):
        at = np.array([[(p - corner) @ (right - corner) / size[0], (p - foot) @ (top - foot) / size[1]] for p in ends(ev, "line", frame)])
        assert (at > -1e-3).all() and (at < size + 1e-3).all()
        whole = {"length": 9, "secant": 30, "steep": 20}.get(which, np.inf)
        long = np.hypot(*(at[1] - at[0]))
        reached = [(np.abs(p) < 2e-3).any() or (np.abs(p - size) < 2e-3).any() for p in at]
        assert long > .1 and (abs(long - whole) < 1e-3 or any(reached) or which == "x_range" and frame < 4)
        cut += any(reached)
    assert cut and (which == "length" or all(reached))


def test_it_moves_with_its_plot_and_is_shown_as_any_line(tmp_path, pld_ir):  # noqa: F811
    ax, x = axes(), P.ValueTracker(1, key="x")
    curve = ax.plot(lambda t: t * t / 2)
    line = ax.get_tangent_line(x.value, curve, length=3, key="line")
    s = P.Scene(fps=10)
    s.add(ax, x, curve)
    s.play(P.Create(line))
    s.play(x.animate.set_value(3), P.VGroup(ax, curve, line).animate.shift((1, -.5, 0)))
    s.play(P.VGroup(ax, curve, line).animate.scale(.5), line.animate.set_color(P.RED))
    ev = Evaluated(pld_ir, s, tmp_path)
    a, b = ends(ev, "line", len(ev.frames) - 1)
    assert np.hypot(*(b - a)) == pytest.approx(1.5)
    np.testing.assert_allclose((b - a) / 1.5, np.array([2., 3 * 5 / 12]) / np.hypot(2, 3 * 5 / 12), atol=1e-6)


def test_numbers_give_numbers():
    ax = axes()
    curve = ax.plot(lambda t: t * t / 2)
    line = ax.get_tangent_line(2, curve)
    assert line.slope == line.get_slope() == pytest.approx(2) and line.get_length() == pytest.approx(3.2)
    np.testing.assert_allclose(line.get_center(), ax.c2p(2, 2))
    assert ax.get_tangent_line(0, ax.plot(lambda t: X.sqrt(t))).slope == math.inf
    assert ax.get_secant_line(1, 3, curve).slope == pytest.approx(2)
    assert ax.get_secant_line(3, 3, curve).slope == pytest.approx(3)
    far = ax.get_secant_line(0, 4, curve, length=1)
    np.testing.assert_allclose([far.get_start(), far.get_end()], [ax.c2p(0, 0), ax.c2p(4, 8)], atol=1e-9)


def test_what_is_not_said_right():
    ax = axes()
    curve = ax.plot(lambda t: t * t / 2)
    with pytest.raises(TypeError, match="length=.*or x_range="):
        ax.get_tangent_line(1, curve, 2, x_range=(0, 1))
    with pytest.raises(NotImplementedError, match="get_tangent_line takes a graph the axes plotted.*TangentLine"):
        ax.get_tangent_line(1, P.Circle())
    with pytest.raises(ValueError, match="how long the line is on screen"):
        ax.get_tangent_line(1, curve, length=0)
    with pytest.raises(DiagnosticError, match=r"ax.get_tangent_line\(x.value, graph\)"):
        P.TangentLine(curve, P.ValueTracker(0).value)
