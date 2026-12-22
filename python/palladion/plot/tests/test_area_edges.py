"""The edge of an area is the curve that is drawn (`plot._area_edge`): one that ripples between the
points Manim takes, has a corner or a jump, over what a tracker takes it to; and one Manim's points are
close to keeps them."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.layout.areas import Area
from palladion.plot import _area_edge
from palladion.plot.regions import MovingRegion

AT = Area(-6.0, -3.0, 6.0, 3.0, "plot")


def built(s, tmp_path, pld_ir):
    from palladion.animation.tests.test_transform_owned_build import _run

    return _run(s, tmp_path, pld_ir)


def off(polygon, ax, f, a, b) -> float:
    """How far the curve `f` is from the edge of a region at most, over [a, b], and what the region
    holds is from what is under the curve, in units and square units."""
    polygon = np.asarray(polygon, dtype=float)[:, :2]
    x = np.linspace(a, b, 40_001)
    curve = np.array([ax.c2p(0, 0)[:2]]) + np.stack([x, f(x)], 1) * (ax.c2p(1, 1) - ax.c2p(0, 0))[:2]
    side = _area_edge.Side(None, (), (-math.inf, -math.inf, math.inf, math.inf))
    ground = ax.c2p(0, 0)[1]
    held = .5 * abs(np.sum(polygon[:, 0] * np.roll(polygon[:, 1], -1) - np.roll(polygon[:, 0], -1) * polygon[:, 1]))
    under = np.trapezoid(np.abs(curve[:, 1] - ground), curve[:, 0])
    return max(_area_edge._apart(side, curve, polygon), abs(held - under))


def number(v) -> float:
    return X._evaluate(v) if isinstance(v, X.Expr) else float(v)


def ripple(x):
    return 1 + np.sin(40 * x)


def test_a_curve_that_ripples_between_manims_points_is_the_edge() -> None:
    ax = P.Axes((0, 4), (0, 2.2), within=AT)
    area = ax.get_area(ax.plot(ripple), x_range=(0, 3))
    assert off(area.get_anchors(), ax, ripple, 0, 3) < .006


def test_a_curve_manims_points_are_close_to_keeps_them(monkeypatch) -> None:
    ax = P.Axes((0, 4), (0, 3), within=AT)
    v = P.ValueTracker(1.)
    still, moving = ax.plot(lambda x: x * x / 6), ax.plot(lambda x: v.value * x * x / 6)
    s = P.Scene(fps=10)
    region = ax.get_area(moving, x_range=(0, 3))
    s.add(v, ax, region, ax.get_area(still, x_range=(0, 3)))
    s.play(v.animate.set_value(.2))
    with_, vertices = s.to_wire(), ax.get_area(still, x_range=(0, 3)).points
    monkeypatch.setattr(MovingRegion, "_settle_form", lambda self, compiler: None)
    monkeypatch.setattr(_area_edge, "refined", lambda *a: None)
    assert s.to_wire() == with_
    np.testing.assert_array_equal(ax.get_area(still, x_range=(0, 3)).points, vertices)


@pytest.mark.parametrize("case", ["waves", "corner", "step", "end", "both ways", "between"])
def test_an_edge_that_follows_a_value_is_the_curve_at_every_frame(case, pld_ir, tmp_path) -> None:
    v = P.ValueTracker(2.)
    ax = P.Axes((-3, 3), (0, 2.2), within=AT)
    f, ends, to = {
        "waves": (lambda x, v: 1 + X.sin(v * x), (-2, 2), 30.),
        "corner": (lambda x, v: 2 - 6 * v * abs(X.mod(x, 1) - .5) * abs(X.mod(x, 1) - .5), (-2, 2), .1),
        "step": (lambda x, v: .5 + .1 * v * X.floor(x + .3), (-2, 2), 4.),
        "end": (lambda x, v: 1 + X.sin(25 * x), (-2, v.value / 2), 5.),
        "both ways": (lambda x, v: 1 + X.sin(25 * x), (0, v.value - 1), -1.),
        "between": (lambda x, v: 1 + X.sin(v * x), (-2, 2), 30.)}[case]
    graph = ax.plot(lambda x: f(x, v.value))
    region = ax.get_area(graph, x_range=ends, key="area",
                         bounded_graph=ax.plot(lambda x: 0 * x) if case == "between" else None)
    s = P.Scene(fps=10)
    s.add(v, ax, graph, region)
    s.play(v.animate(run_time=1).set_value(to))
    ev = built(s, tmp_path, pld_ir)

    for frame in (0, 3, 5, 8, 10):
        now = 2. + (to - 2.) * number(P.smooth(frame / 10))
        a, b = ends[0], {"end": now / 2, "both ways": now - 1}.get(case, 2)
        x = np.linspace(min(a, b), max(a, b), 4001)
        curve = ax.c2p(0, 0)[:2] + np.stack([x, [number(f(float(p), now)) for p in x]], 1) * (ax.c2p(1, 1) - ax.c2p(0, 0))[:2]
        side = _area_edge.Side(None, (), (-math.inf, -math.inf, math.inf, math.inf))
        polygon = np.asarray(ev.points("area", frame))[:, :2]
        assert _area_edge._apart(side, curve, polygon) < (.03 if case == "step" else .006), frame
        if case != "both ways" or frame in (0, 10):
            held = .5 * abs(np.sum(polygon[:, 0] * np.roll(polygon[:, 1], -1) - np.roll(polygon[:, 0], -1) * polygon[:, 1]))
            under = np.trapezoid(curve[:, 1] - ax.c2p(0, 0)[1], curve[:, 0])
            assert held == pytest.approx(under, abs=.02), frame


def test_an_area_in_a_window_that_zooms_is_the_curve(pld_ir, tmp_path) -> None:
    ax = P.Axes(P.LiveRange((0, 4), (0, .5)), (0, 2.2), within=AT, tips=False)
    graph = ax.plot(lambda x: 1 + X.sin(40 * x))
    s = P.Scene(fps=10)
    s.add(ax, graph, ax.get_area(graph, key="area"))
    s.wait(.2)
    x = np.linspace(0, 4, 4001)
    left, bottom, right, top = *ax.y_axis.get_start()[:2], *(ax.x_axis.get_end()[0], ax.y_axis.get_end()[1])
    polygon = np.asarray(built(s, tmp_path, pld_ir).points("area", 0))[:, :2]
    curve = np.stack([left + x / 4 * (right - left), bottom + (1 + np.sin(40 * x)) / 2.2 * (top - bottom)], 1)
    side = _area_edge.Side(None, (), (-math.inf, -math.inf, math.inf, math.inf))
    assert _area_edge._apart(side, curve, polygon) < .006


def test_a_filled_curve_the_engine_fills_in_pieces_is_refused(pld_ir, tmp_path) -> None:
    def scene(f, **kw):
        s = P.Scene(fps=10)
        s.add(P.ParametricFunction(f, t_range=(-3, 3), key="c", **({"fill_opacity": .5} | kw)))
        s.wait(.1)
        return s

    def tent(t):
        return t, X.where(t < 0, 1 + t / 3, 1 - t / 3)

    def peaks(t):
        return t, (X.mod(t, 2) - 1)**2 * X.maximum(0, 1 - abs(t) / 3)

    for f, at in ((tent, "0"), (peaks, "-2")):
        with pytest.raises(ValueError, match=rf"formula jumps at t = {at} .*get_area.*expr.minimum"):
            scene(f).to_wire()
        scene(f, fill_opacity=0).to_wire()
    scene(lambda t: (t, 1 - abs(t) / 3)).to_wire()             # no jump
    scene(lambda t: (t, X.floor(t))).to_wire()                 # and one the curve makes too
    scene(lambda t: (X.sin(t * P.PI / 3), X.where(t < 0, -1., 1.) * X.sin(t * P.PI / 3)**2)).to_wire()  # each half a loop
