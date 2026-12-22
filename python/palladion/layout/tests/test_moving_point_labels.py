"""The label of a point that moves (`CurveLabels`): beside it all the way, clear wherever it comes to rest."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_beside import far
from palladion.layout.tests.test_curve_labels import boxes, corners, points, scene_of
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.layout.tests.test_point_labels import plane, word
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]

CURVES = {"cubic": lambda x: x**3 / 3 - x, "wave": lambda x: 2 * P.expr.sin(2 * x), "hill": lambda x: 2 - .4 * x * x,
          "straight": lambda x: x}


def number(f, x) -> float:
    from palladion.mobject.values import fold

    return float(fold(f(x)))


def follow(ev, dot_key, key, frames):
    """The place and size of a label, and where its point is, at each frame."""
    out = []
    for f in range(frames):
        (at, size), = boxes(ev, [key], f).values()
        out.append((at, size, ev.points(dot_key, f)[:, :2].mean(axis=0)))
    return out


@pytest.mark.parametrize("name", CURVES)
@pytest.mark.parametrize("stops", [(-2.4, 2.2), (-1, .3, -2)], ids=["across", "and back"])
def test_a_sliding_point_is_named_beside_itself(name, stops, tmp_path, pld_ir):  # noqa: F811
    f = CURVES[name]
    ax, x = plane(), P.ValueTracker(stops[0])
    curve, line = ax.plot(f), ax.plot(lambda v: .5 * v + 1)
    dot = P.Dot(ax.i2gp(x.value, curve), key="dot", radius=.08)
    tangent = ax.get_tangent_line(x.value, curve, length=2)
    names = P.CurveLabels({dot: word("P"), curve: word("f")}, within=ax)
    s = scene_of(x, ax, curve, line, tangent, dot, names, *corners(names[dot]))
    for v in stops[1:]:
        s.play(x.animate.set_value(v))
    ev = _run(s, tmp_path, pld_ir)
    n = len(ev.frames)
    track = follow(ev, "dot", "P", n)
    own = points(ax, lambda v: number(f, v), -3, 3)
    others = [points(ax, lambda v: .5 * v + 1, -3, 3), points(ax, lambda v: 0 * v, -3, 3)]
    rests = [(0, stops[0])] + [(min(30 * (k + 1), n - 1), v) for k, v in enumerate(stops[1:])]
    for frame, v in rests:
        at, size, spot = track[frame]
        np.testing.assert_allclose(spot, ax.c2p(v, number(f, v))[:2], atol=1e-3)
        assert .05 < far(at, size, spot[None]) < .55, (frame, at, spot)
        assert min(far(at, size, line) for line in (own, *others)) > .03, (frame, at)
        slope = (number(f, v + 1e-4) - number(f, v - 1e-4)) / 2e-4
        way_ = np.subtract(ax.c2p(1, slope), ax.c2p(0, 0))[:2]
        along = spot + np.linspace(-1, 1, 200)[:, None] * way_ / np.hypot(*way_)
        assert far(at, size, along) > .03
    offsets = np.array([at - spot for at, _, spot in track])
    assert all(far(at, size, spot[None]) < .6 for at, size, spot in track)
    assert np.hypot(*np.diff(offsets, axis=0).T).max() < .45  # it goes round its point, and does not jump
    struck = np.mean([far(at, size, own) < .01 for at, size, _ in track])
    assert struck <= .25, struck


def test_both_points_of_a_secant_are_named(tmp_path, pld_ir):  # noqa: F811
    ax, a, h = plane(), P.ValueTracker(-1.5), P.ValueTracker(2.)
    f = CURVES["hill"]
    curve = ax.plot(f)
    dots = P.Dot(ax.i2gp(a.value, curve), key="one"), P.Dot(ax.i2gp(a.value + h.value, curve), key="two")
    secant = ax.get_secant_line(a.value, a.value + h.value, curve, length=4)
    names = P.CurveLabels({dots[0]: word("A"), dots[1]: word("B")}, within=ax)
    s = scene_of(a, h, ax, curve, secant, *dots, names, *corners(names[dots[0]]), *corners(names[dots[1]]))
    s.play(h.animate.set_value(1.))
    s.play(a.animate.set_value(-.5))
    ev = _run(s, tmp_path, pld_ir)
    own = points(ax, lambda v: number(f, v), -3, 3)
    for frame in (0, 30, len(ev.frames) - 1):
        got = {k: follow(ev, d, k, len(ev.frames))[frame] for d, k in (("one", "A"), ("two", "B"))}
        for at, size, spot in got.values():
            assert far(at, size, spot[None]) < .6 and far(at, size, own) > .03
        (p, m, _), (q, n, _) = got.values()
        assert np.any(np.abs(p - q) >= (m + n) / 2)


@pytest.mark.parametrize("low, high, last", [(-1.6, 3, -.9), (-1.6, 2.6, -.9), (-3, 3, 1)])
def test_at_the_edges_of_the_plot_a_label_stands_a_little_farther_off(low, high, last, tmp_path, pld_ir):  # noqa: F811
    """Its curve and its tangent leave little room beside a point at the edge."""
    f = lambda v: 1.5 * P.expr.sin(1.7 * v) + .3 * v
    ax = P.Axes(x_range=(low, high), y_range=P.data_range(f, over=(low, high), margin=.12), within=P.Area(-6.5, -3.5, 6.5, 2.5),
                numbers=True)
    curve, x = ax.plot(f), P.ValueTracker(low)
    dot = P.Dot(ax.i2gp(x.value, curve), key="dot")
    tangent = ax.get_tangent_line(x.value, curve, length=3)
    names = P.CurveLabels({dot: P.MathTex("P(x)", key="P(x)")}, within=ax)
    s = scene_of(x, ax, curve, tangent, dot, names, *corners(names[dot]))
    s.play(x.animate.set_value(high))
    s.play(x.animate.set_value(last))
    ev = _run(s, tmp_path, pld_ir)
    track, own = follow(ev, "dot", "P(x)", len(ev.frames)), points(ax, lambda v: number(f, v), low, high)
    for frame in (0, 30, len(ev.frames) - 1):
        at, size, spot = track[frame]
        assert .05 < far(at, size, spot[None]) < .8 and far(at, size, own) > .03


def test_only_where_it_rests_while_its_label_shows_counts(tmp_path, pld_ir):  # noqa: F811
    """It starts in a corner where no label has room; the label comes on when it has left."""
    def film(early):
        ax, x = plane(), P.ValueTracker(-3.)
        curve = ax.plot(lambda v: v)
        lid = [ax.plot(lambda v, k=k: v + k, x_range=(-3, -1)) for k in (-1.05, -.7, -.35, .35, .7, 1.05)]
        dot = P.Dot(ax.i2gp(x.value, curve))
        names = P.CurveLabels({dot: word("a name")}, within=ax)
        s = scene_of(x, ax, curve, *lid, dot, *([names] if early else []))
        s.play(x.animate.set_value(1.))
        if not early:
            s.play(P.FadeIn(names))
        s.play(x.animate.set_value(1.5))
        return s

    film(False).to_wire()
    with pytest.raises(ValueError, match="no clear place for the label 'a name' beside the point .* where the value it follows is -3: in its"):
        film(True).to_wire()


def test_a_point_given_by_a_value_that_does_not_move():
    ax, x = plane(), P.ValueTracker(1.)
    curve = ax.plot(CURVES["cubic"])
    dot = P.Dot(ax.i2gp(x.value, curve))
    names = P.CurveLabels({dot: word("here")}, within=ax)
    s = scene_of(x, ax, curve, dot, names)
    s.play(P.Indicate(names[dot]))
    s.to_wire()


def test_labels_of_a_moving_point_are_made_before_the_plays():
    ax, x = plane(), P.ValueTracker(1.)
    curve = ax.plot(CURVES["cubic"])
    dot = P.Dot(ax.i2gp(x.value, curve))
    s = scene_of(x, ax, curve, dot)
    s.play(x.animate.set_value(2.))
    names = P.CurveLabels({dot: word("here")}, within=ax)
    s.play(P.FadeIn(names))
    s.play(x.animate.set_value(0.))
    with pytest.raises(ValueError, match="changes a value .* make the labels before the first play, and they go with their points"):
        s.to_wire()


def test_the_wire_is_the_same_twice():
    ax, x = plane(), P.ValueTracker(-2.)
    curve = ax.plot(CURVES["cubic"])
    dot = P.Dot(ax.i2gp(x.value, curve))
    s = scene_of(x, ax, curve, dot, P.CurveLabels({dot: word("P"), curve: word("f")}, within=ax))
    s.play(x.animate.set_value(2.))
    assert s.to_wire() == s.to_wire()
