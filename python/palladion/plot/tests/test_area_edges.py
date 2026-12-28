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


def test_the_shares_an_edge_needs_come_once_each_in_order(monkeypatch) -> None:
    class Near:
        def off(self, p):  # so far off, up to a share of a half
            return np.where(p[..., 0, 0] < .5, .1, 0.)

    monkeypatch.setattr(_area_edge, "MOST", 64)
    us = np.array([0., .25, .5, .5, -0., 1.])
    got = _area_edge.needed([(Near(), lambda u: np.stack([u, u], axis=-1)[None])], us, _area_edge.Loose(), moving=True)
    assert len(got) > 20 and got.tolist() == sorted(set(got.tolist())) and set(us.tolist()) <= set(got.tolist())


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


PIXEL = 8 / 1080  # units, at 1080p


def worst(ev, ax, f, a, b, frame) -> float:
    """How far the drawn area's edge is from the curve `f` over [a, b] at a frame."""
    x = np.linspace(a, b, 8001)
    curve = ax.c2p(0, 0)[:2] + np.stack([x, f(x) * np.ones_like(x)], 1) * (ax.c2p(1, 1) - ax.c2p(0, 0))[:2]
    return _area_edge._apart(_area_edge.Side(None, (), (-math.inf, -math.inf, math.inf, math.inf)), curve,
                             np.asarray(ev.points("area", frame))[:, :2])


def rate(s, v, w):
    v.add_updater(lambda m, dt: m.increment_value(40 * dt))
    s.wait(1)


def eased(s, v, w):
    v.add_updater(lambda m, dt: m.increment_value((42 - m.get_value()) * 5 * dt))
    s.wait(1)


def copied(s, v, w):
    v.add_updater(lambda m: m.set_value(42 * w.get_value()))
    s.play(w.animate(rate_func=P.linear).set_value(1.))


def driven(s, v, w):
    v.add_updater(lambda m, dt: m.increment_value(w.get_value() * 80 * dt))
    s.play(P.Parallel(w.animate(rate_func=P.linear).set_value(1.), P.Sequential(P.Wait(.3), P.Wait(.7))))


@pytest.mark.parametrize("move, last", [
    (rate, 42.), (eased, 42 - 40 * (1 - 1 / 6)**30), (copied, 42.), (driven, 2 + 80 * 31 / 60)])
def test_an_edge_that_follows_a_value_an_updater_moves_is_the_curve(move, last, pld_ir, tmp_path) -> None:
    ax, v, w = P.Axes((0, 4), (0, 2.2), within=AT), P.ValueTracker(2.), P.ValueTracker(0.)
    graph = ax.plot(lambda x: 1 + .8 * X.sin(v.value * x))
    s = P.Scene(fps=30)
    s.add(v, w, ax, graph, ax.get_area(graph, x_range=(0, 4), key="area"))
    move(s, v, w)
    s.wait(1 / 30)
    ev = built(s, tmp_path, pld_ir)
    assert worst(ev, ax, lambda x: 1 + .8 * np.sin(last * x), 0, 4, 30) < PIXEL


def test_an_edge_that_follows_the_scenes_clock_is_the_curve_to_its_end(pld_ir, tmp_path) -> None:
    ax = P.Axes((0, 4), (0, 2.2), within=AT)
    graph = ax.plot(lambda x: 1 + .8 * X.sin(1.5 * X.time() * x))
    s = P.Scene(fps=2)
    s.add(ax, graph, ax.get_area(graph, x_range=(0, 4), key="area"))
    s.wait(30)
    ev = built(s, tmp_path, pld_ir)
    for frame in (8, 30, 59):
        assert worst(ev, ax, lambda x: 1 + .8 * np.sin(.75 * frame * x), 0, 4, frame) < PIXEL


@pytest.mark.parametrize("form", ["curve", "bound"])
def test_an_edge_is_the_curve_where_one_value_has_moved_and_another_has_not(form, pld_ir, tmp_path) -> None:
    ax = P.Axes((0, 4), (0, 2.2), within=AT)
    if form == "curve":  # the ripples are finest between the two plays alone
        first, then, to = P.ValueTracker(2.), P.ValueTracker(1.), (30., 10.)
        graph, ends = ax.plot(lambda x: 1 + .8 * X.sin(first.value * x / then.value)), (0, 4)
    else:                # and there the area is widest
        first, then, to = P.ValueTracker(.5), P.ValueTracker(0.), (3.5, 3.)
        graph, ends = ax.plot(lambda x: 1 + .8 * X.sin(20 * x)), (then.value, first.value)
    s = P.Scene(fps=10)
    s.add(first, then, ax, graph, ax.get_area(graph, x_range=ends, key="area"))
    s.play(first.animate.set_value(to[0]))
    s.play(then.animate.set_value(to[1]))
    ev = built(s, tmp_path, pld_ir)
    k, right = (30, 4) if form == "curve" else (20, 3.5)
    assert worst(ev, ax, lambda x: 1 + .8 * np.sin(k * x), 0, right, 10) < PIXEL


@pytest.mark.parametrize("wave, more", [(1., False), (14., True)])
def test_an_edge_that_ends_where_an_object_stands_is_the_curve_wherever_that_is(wave, more, pld_ir, tmp_path) -> None:
    ax = P.Axes((0, 4), (0, 2.2), within=AT)
    dot = P.Dot(ax.c2p(1, 0))
    graph = ax.plot(lambda x: 1 + .8 * X.sin(wave * x))
    region = ax.get_area(graph, x_range=(0, ax.p2c(dot.live.get_center())[0]), key="area")
    made = len(region.node.points)
    s = P.Scene(fps=10)
    s.add(ax, graph, dot, region)
    s.play(dot.animate(rate_func=P.linear).move_to(ax.c2p(3.9, 0)))
    s.wait(.1)
    ev = built(s, tmp_path, pld_ir)
    for frame in (0, 4, 10):
        assert worst(ev, ax, lambda x: 1 + .8 * np.sin(wave * x), 0, 1 + .29 * frame, frame) < PIXEL
    assert (len(np.asarray(ev.points("area", 0))) > 3 * made) is more or not more


def test_an_edge_of_a_curve_nobody_can_read_yet_has_all_the_vertices_it_can(pld_ir, tmp_path) -> None:
    ax = P.Axes((0, 4), (0, 2.2), within=AT)
    dot = P.Dot(P.RIGHT)
    graph = ax.plot(lambda x: 1 + .8 * X.sin(6 * dot.live.get_center()[0] * x))
    s = P.Scene(fps=10)
    s.add(ax, graph, dot, ax.get_area(graph, x_range=(0, 4), key="area"))
    s.play(dot.animate(rate_func=P.linear).shift(4 * P.RIGHT))
    s.wait(.1)
    ev = built(s, tmp_path, pld_ir)
    for frame in (0, 10):
        assert worst(ev, ax, lambda x: 1 + .8 * np.sin(6 * (1 + .4 * frame) * x), 0, 4, frame) < PIXEL


def test_an_edge_followed_wherever_its_axes_go_is_the_curve(pld_ir, tmp_path) -> None:
    ax = P.Axes((0, 4), (0, 2.2), within=AT)
    graph = ax.plot(lambda x: 1 + .8 * X.sin(20 * x))
    region = ax.live.get_area(graph.live, x_range=(0, 4))
    region.node.key = "area"
    s = P.Scene(fps=10)
    s.add(both := P.VGroup(ax, graph), region)
    s.play(both.animate(rate_func=P.linear).shift(P.UP))
    s.wait(.1)
    ev = built(s, tmp_path, pld_ir)
    points = np.asarray(ev.points("area", 10))[:, :2] - [0, 1]
    ev.points = lambda key, frame: points
    here = P.Axes((0, 4), (0, 2.2), within=AT)
    assert worst(ev, here, lambda x: 1 + .8 * np.sin(20 * x), 0, 4, 10) < PIXEL


@pytest.mark.parametrize("kept", [False, True])
def test_an_edge_that_follows_a_value_a_moment_ago_is_the_curve(kept, pld_ir, tmp_path) -> None:
    ax, v = P.Axes((0, 4), (0, 2.2), within=AT), P.ValueTracker(0.)
    since = 60 * (v.value - X.ago(v.value, .5))
    held = P.ValueTracker(since if kept else 0.)
    graph = ax.plot(lambda x: 1 + .8 * X.sin((held.value if kept else since) * x))
    s = P.Scene(fps=10)
    s.add(v, held, ax, graph, ax.get_area(graph, x_range=(0, 4), key="area"))
    s.play(v.animate(rate_func=P.linear).set_value(1.))
    s.wait(1)
    ev = built(s, tmp_path, pld_ir)
    assert worst(ev, ax, lambda x: 1 + .8 * np.sin(30 * x), 0, 4, 8) < PIXEL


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
    scene(lambda t: (t, X.where(t < 0, 1 - (t + 2)**2, 2 - t))).to_wire()  # and one the curve makes too: each piece a shape of its own
    scene(lambda t: (X.sin(t * P.PI / 3), X.where(t < 0, -1., 1.) * X.sin(t * P.PI / 3)**2)).to_wire()  # each half a loop


def test_a_filled_staircase_is_refused_and_the_area_under_it_has_its_sides_at_the_steps():
    v = [1, 3, 2, 2, 0, 1.5]
    table, field = X.SampledTable(-3, 3, v, smooth=False), P.Field(v, x=(-3, 3), smooth=False)

    def scene(f, **kw):
        ax = P.Axes(x_range=(-3, 3), y_range=(0, 4), x_length=6, y_length=4)
        s = P.Scene(fps=10)
        s.add(ax.plot(f, **({"fill_opacity": .5} | kw)))
        s.wait(.1)
        return s

    for f in (lambda x: X.sampled(table, x), field, lambda x: X.floor(x), lambda x: X.sampled(table, x) + X.sin(9 * x) / 3):
        with pytest.raises(ValueError, match=r"goes in steps, the first at t = -\d.*ax.get_area.*fill_opacity=0"):
            scene(f).to_wire()
        scene(f, fill_opacity=0).to_wire()
    many = X.SampledTable(-3, 3, np.arange(500) % 7, smooth=False)
    with pytest.raises(ValueError, match="goes in steps"):
        scene(lambda x: X.sampled(many, x)).to_wire()
    scene(lambda x: X.sampled(X.SampledTable(-3, 3, v, corners=True), x)).to_wire()

    ax = P.Axes(x_range=(-3, 3), y_range=(0, 4), x_length=6, y_length=4)
    for f in (lambda x: X.sampled(table, x), field):
        x, y = np.array(ax.get_area(ax.plot(f)).points)[:, :2].T
        under = .5 * abs(np.sum(x * np.roll(y, -1) - np.roll(x, -1) * y))
        assert under == pytest.approx(1.2 * (np.sum(v) - (v[0] + v[-1]) / 2), abs=1e-3)
        sides = np.abs(np.diff(y)) > .5  # and no side of it leans
        assert np.abs(np.diff(x)[sides]).max() < 2e-3
