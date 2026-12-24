"""The label of a point that moves (`CurveLabels`): beside it all the way, clear wherever it comes to rest."""

from __future__ import annotations

import math
from collections import Counter
from types import SimpleNamespace

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout import ink, moving_points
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


def two(f="hill", a=-1., b=1.5, shown=lambda names: [names, *corners(names[0]), *corners(names[1])]):
    """A curve with a dot at each of two values, their names, and the scene of it all."""
    ax, values = plane(), (P.ValueTracker(a), P.ValueTracker(b))
    curve = ax.plot(CURVES.get(f, f))
    dots = [P.Dot(ax.i2gp(v.value, curve), key=k) for v, k in zip(values, ("one", "two"))]
    names = P.CurveLabels({dots[0]: word("A"), dots[1]: word("B")}, within=ax)
    s = scene_of(*values, ax, curve, *dots, *shown(names))
    return ax, curve, values, dots, names, s


def test_a_label_that_has_left_need_not_be_clear_later(tmp_path, pld_ir):  # noqa: F811
    """A secant closes into a tangent: the name of the point that goes has left by then."""
    def film(left):
        ax, curve, (a, b), dots, names, s = two()
        s.add(ax.get_secant_line(a.value, b.value, curve, length=4, key="line"))
        if left:
            s.play(P.FadeOut(names[dots[1]]))
        s.play(b.animate.set_value(-1.))
        return ax, s

    ax, s = film(True)
    ev = _run(s, tmp_path, pld_ir)
    last, own = len(ev.frames) - 1, points(ax, lambda v: number(CURVES["hill"], v), -3, 3)
    for frame, dot, name in ((0, "one", "A"), (0, "two", "B"), (last, "one", "A")):
        at, size, spot = follow(ev, dot, name, len(ev.frames))[frame]
        ends = ev.points("line", frame)[[0, -1], :2]
        assert .05 < far(at, size, spot[None]) < .55
        assert min(far(at, size, own), far(at, size, ends[0] + np.linspace(0, 1, 200)[:, None] * (ends[1] - ends[0]))) > .03
    with pytest.raises(ValueError, match="no clear place for the label 'B' beside the point 'two' where the value it follows is -1: in its way are .*the point 'one'"):
        film(False)[1].to_wire()  # both names at one place


@pytest.mark.parametrize("faded", [True, False])
def test_a_label_goes_with_its_dot_out_of_a_live_plot(faded, tmp_path, pld_ir):  # noqa: F811
    f, view = CURVES["cubic"], P.LiveRange((-3, 3), (.5, 1.5))
    ax = P.Axes(x_range=view, y_range=(-4, 4), within=P.Area(-6., -3.4, 6., 3.4), numbers=True)
    curve = ax.plot(f)
    dots = {name: P.Dot(ax.i2gp(x, curve), key=f"dot {name}") for name, x in (("max", -1), ("min", 1))}
    names = P.CurveLabels({dot: word(name) for name, dot in dots.items()}, within=ax)
    s = scene_of(ax, curve, *dots.values(), names, *(c for dot in dots.values() for c in corners(names[dot])))
    if faded:
        s.play(P.FadeOut(names[dots["max"]]))
    s.play(view.to(1))
    s.play(view.to(0))
    ev = _run(s, tmp_path, pld_ir)
    n, out = len(ev.frames), 60 if faded else 30
    for frame in range(n):
        there = float.fromhex(ev.node("dot max", frame)["opacity"]) * ev.visible("dot max", frame)
        shown = float.fromhex(ev.node("max", frame)["opacity"]) * ev.visible("max", frame)
        assert shown <= there + 1e-9 if faded else abs(shown - there) < 1e-9, frame
        assert there == (0. if frame == out else 1. if frame in (0, n - 1) else there)
    for name in ("max", "min"):
        track = follow(ev, f"dot {name}", name, n)
        for frame in (0, *([out] if name == "min" else []), n - 1):
            at, size, spot = track[frame]
            low, high = (-3, 3) if frame != out else (.5, 1.5)
            own = np.array([(np.interp(x, (low, high), (ev_x0, ev_x1)), ax.y_axis.n2p(number(f, x))[1])
                            for x in np.linspace(low, high, 400)
                            for ev_x0, ev_x1 in [(ax.x_axis.get_start()[0], ax.x_axis.get_end()[0])] if abs(number(f, x)) <= 4])
            assert far(own[np.argmin(np.hypot(*(own - spot).T))], (0., 0.), spot[None]) < .05
            assert .05 < far(at, size, spot[None]) < .8 and far(at, size, own) > .03, (name, frame)


PLAYS = {
    "at once": lambda s, a, b: s.play(a.animate(run_time=2).set_value(1.), b.animate.set_value(-1.)),
    "a group": lambda s, a, b: s.play(P.AnimationGroup(a.animate(run_time=2).set_value(1.), b.animate.set_value(-1.))),
    "a lag": lambda s, a, b: s.play(P.LaggedStart(a.animate.set_value(1.), b.animate.set_value(-1.), lag_ratio=.4)),
    "a succession": lambda s, a, b: s.play(P.Succession(a.animate.set_value(1.), b.animate.set_value(-1.)), rate_func=P.linear),
    "back": lambda s, a, b: [s.play(a.animate(rate_func=P.there_and_back_with_pause).set_value(1.)), s.play(a.animate.set_value(2.))],
    "to the other": lambda s, a, b: [s.play(a.animate.set_value(1.)), s.play(b.animate.set_value(a.value - 2.5)),
                                     s.play(a.animate.set_value(2.))],
    "with the other": lambda s, a, b: [s.play(a.animate.set_value(1.), b.animate.set_value(a.value - 2.5)), s.wait(.2),
                                       s.play(a.animate.set_value(0.))],
}


@pytest.mark.parametrize("play", PLAYS)
def test_a_value_is_where_the_film_has_it(play, tmp_path, pld_ir, monkeypatch):  # noqa: F811
    routes = []  # of the values that move
    monkeypatch.setattr(moving_points, "_route", lambda *a, own=moving_points._route: routes.append(own(*a)) or routes[-1])
    ax, curve, (a, b), dots, names, s = two()
    s.wait(.1)
    PLAYS[play](s, a, b)
    ev = _run(s, tmp_path, pld_ir)
    for dot in ("one", "two"):
        drawn = [float(ax.p2c([*ev.points(dot, f)[:, :2].mean(axis=0), 0.])[0]) for f in range(len(ev.frames))]
        off = [np.abs(np.array([r.at(f) for f in range(len(drawn))]) - drawn).max() for r in routes]
        assert np.ptp(drawn) < 1e-6 or min(off) < 2e-3, (dot, off)


def test_a_label_that_never_shows_asks_for_no_room():
    """And one that only a copy of it shows does."""
    def film(also):
        ax, curve, (a, b), dots, names, s = two(shown=lambda names: [names[0], *([names[1].copy()] if also else [])])
        s.play(b.animate.set_value(-1.))
        return s

    film(False).to_wire()
    with pytest.raises(ValueError, match="no clear place for the label 'B'"):
        film(True).to_wire()


@pytest.mark.parametrize("how", ["with the zoom", "after it", "added"])
def test_a_label_fades_in_and_out_as_its_dot_leaves(how, tmp_path, pld_ir):  # noqa: F811
    """The plot fades it as it fades its dot, whatever fades of its own are played before and after."""
    view = P.LiveRange((-3, 3), (.5, 1.5))
    ax = P.Axes(x_range=view, y_range=(-4, 4), within=P.Area(-6., -3.4, 6., 3.4), numbers=True)
    curve = ax.plot(CURVES["cubic"])
    dot = P.Dot(ax.i2gp(-1, curve), key="dot")
    names = P.CurveLabels({dot: word("max")}, within=ax)
    s = scene_of(ax, curve, dot)
    s.play(P.Add(names) if how == "added" else P.FadeIn(names))
    if how == "with the zoom":
        s.play(view.to(1), P.FadeOut(names, dot))  # (a fade played meanwhile takes the place of the plot's)
    else:
        s.play(view.to(1))
        s.play(view.to(0), *([P.FadeOut(names)] if how == "after it" else []))
    ev = _run(s, tmp_path, pld_ir)
    much = [[float.fromhex(ev.node(k, f)["opacity"]) * ev.visible(k, f) for k in ("max", "dot")] for f in range(len(ev.frames))]
    assert all(name <= point + 1e-9 for name, point in much) and max(name for name, _ in much) > .9
    assert how == "after it" or all(abs(name - point) < 1e-9 for name, point in much[30 if how == "with the zoom" else 0:])


HOW = {"in one play": lambda a, b: [a, b], "in a group": lambda a, b: [P.AnimationGroup(a, b)],
       "one after another": lambda a, b: [P.LaggedStart(a, b, lag_ratio=.4)]}


@pytest.mark.parametrize("how", HOW)
def test_points_that_change_places_never_meet_at_rest(how, tmp_path, pld_ir):  # noqa: F811
    ax, curve, (a, b), dots, names, s = two(a=-2., b=2.)
    s.play(*HOW[how](a.animate.set_value(2.), b.animate.set_value(-2.)))
    ev = _run(s, tmp_path, pld_ir)
    own = points(ax, lambda v: number(CURVES["hill"], v), -3, 3)
    for dot, name in (("one", "A"), ("two", "B")):
        track = follow(ev, dot, name, len(ev.frames))
        for at, size, spot in (track[0], track[-1]):
            assert .05 < far(at, size, spot[None]) < .55 and far(at, size, own) > .03


def test_where_the_order_is_not_known_any_value_may_meet_any(monkeypatch):
    ax, curve, (a, b), dots, names, s = two(a=-2., b=2.)
    s.play(a.animate.set_value(2.), b.animate.set_value(-2.))
    s.to_wire()
    monkeypatch.setattr(moving_points, "frame_of", lambda *_: math.nan)
    with pytest.raises(ValueError, match="no clear place .* where the values are (-2, -2|2, 2)"):
        s.to_wire()


def test_the_moments_a_label_shows_at_rest():
    def route(first, *moves):
        clips = [(a, b, [np.linspace(v, w, len(moving_points.PARTS))]) for a, b, v, w in moves]
        legs = [[[moving_points._Move(a, b, way)]] for a, b, (way,) in clips]
        track = SimpleNamespace(first=[first], clips=clips, legs=legs, sure=[[True]] * (len(clips) + 1))
        return moving_points._Route(track, 0, len(clips))

    always, inf = [(-math.inf, math.inf)], math.inf
    a, b = route(0., (30, 60, 0., 1.), (60, 90, 1., 2.)), route(0., (75, 120, 0., 3.))
    rests, passed = moving_points._rests([a, b], [0], always)
    assert rests == {(0., 0.): [(-inf, 30)], (1., 0.): [(60, 60)], (2., 1.): [(90, 120)], (2., 3.): [(120, inf)]}
    assert passed == {(2., 1.): (2., 3.)}  # the other is on its way then
    assert moving_points._rests([a, b], [1], always) == (
        {(0., 0.): [(-inf, 60)], (1., 0.): [(60, 75)], (2., 3.): [(120, inf)]}, {})
    assert moving_points._rests([a, b], [0], [(-inf, 60)]) == ({(0., 0.): [(-inf, 30)]}, {})
    assert moving_points._rests([a, b], [0], [(40, 100)])[0] == {(1., 0.): [(60, 60)], (2., 1.): [(90, 100)]}
    assert moving_points._rests([a, b], [], [(65, 100)]) == (
        {(1. + 5 / 30, 0.): [(65, 90)], (2., 1.): [(90, 100)]}, {(1. + 5 / 30, 0.): (2., 0.), (2., 1.): (2., 3.)})
    late = route(0., (3.5, 11.25, 0., 1.), (11.25, 20.5, 1., 2.))  # between frames: at rest from the first frame after
    assert moving_points._rests([late], [0], always) == ({(0.,): [(-inf, 3.5)], (2.,): [(21, inf)]}, {})
    a.known = False
    assert set(moving_points._rests([a, b], [0], [(-inf, 60)])[0]) == {(0., 0.), (1., 0.), (2., 0.)}


@pytest.mark.parametrize("seed", [0, 1, 2, 36])
def test_a_move_that_ends_between_two_frames_is_at_rest_after_it(seed, tmp_path, pld_ir):  # noqa: F811
    """At a steady speed it is still far from its end a frame before."""
    r = np.random.default_rng(seed)
    name, start, end, time = r.choice([*CURVES]), *r.uniform([-2.4, .8], [-.8, 2.4])[::r.choice([-1, 1])], r.choice([.25, .75])
    f = CURVES[name]
    ax, x, other = plane(), P.ValueTracker(start), P.Dot(P.UR * 3)
    curve = ax.plot(f)
    dot, tangent = P.Dot(ax.i2gp(x.value, curve), key="dot"), ax.get_tangent_line(x.value, curve, length=3)
    names = P.CurveLabels({dot: word("(x, f(x))")}, within=ax)
    s = scene_of(x, ax, curve, tangent, dot, names, *corners(names[dot]))
    s.play(P.LaggedStart(x.animate(run_time=time, rate_func=P.linear).set_value(end), P.FadeIn(other), lag_ratio=.5))
    s.wait(.2)
    ev = _run(s, tmp_path, pld_ir)
    at, size, spot = follow(ev, "dot", "(x, f(x))", len(ev.frames))[-1]
    np.testing.assert_allclose(spot, ax.c2p(end, number(f, end))[:2], atol=1e-3)
    slope = (number(f, end + 1e-4) - number(f, end - 1e-4)) / 2e-4
    way = np.subtract(ax.c2p(1, slope), ax.c2p(0, 0))[:2]
    along = spot + np.linspace(-1.5, 1.5, 300)[:, None] * way / np.hypot(*way)
    assert min(far(at, size, line) for line in (points(ax, lambda v: number(f, v), -3, 3), along)) > .03


def test_a_point_that_only_goes_by_does_not_take_the_place_of_a_name(tmp_path, pld_ir):  # noqa: F811
    f = lambda v: .7 * v  # noqa: E731
    ax, curve, (a, b), dots, names, s = two(f, a=.5, b=-2.5)
    s.play(a.animate.set_value(-.5), b.animate(run_time=2).set_value(1.5))  # it goes by as the first arrives
    ev = _run(s, tmp_path, pld_ir)
    own = points(ax, f, -3, 3)
    for dot, name in (("one", "A"), ("two", "B")):
        track = follow(ev, dot, name, len(ev.frames))
        for at, size, spot in (track[0], track[-1]):
            assert .05 < far(at, size, spot[None]) < .55 and far(at, size, own) > .03


def test_a_name_keeps_off_the_lines_down_to_the_axes(tmp_path, pld_ir):  # noqa: F811
    f = lambda v: .7 * v  # noqa: E731
    ax, x = plane(), P.ValueTracker(.7)
    curve = ax.plot(f)
    dot = P.Dot(ax.i2gp(x.value, curve), key="dot")
    lines = ax.get_lines_to_point(ax.i2gp(x.value, curve))
    names = P.CurveLabels({dot: word("max")}, within=ax)
    s = scene_of(x, ax, curve, lines, dot, names, *corners(names[dot]))
    s.play(x.animate.set_value(-1.6))
    ev = _run(s, tmp_path, pld_ir)
    track = follow(ev, "dot", "max", len(ev.frames))
    for at, size, spot in (track[0], track[-1]):
        for foot in ((spot[0], ax.c2p(0, 0)[1]), (ax.c2p(0, 0)[0], spot[1])):
            assert far(at, size, spot + np.linspace(0, 1, 200)[:, None] * np.subtract(foot, spot)) > .03


def test_a_name_with_no_one_side_is_told_what_to_do():
    """A top, then a bottom, by each of two values: above it at one, below at the other."""
    ax, x, a = plane(), P.ValueTracker(-1.), P.ValueTracker(3.)
    curve = ax.plot(lambda v: a.value * (v**3 / 3 - v))
    dot = P.Dot(ax.i2gp(x.value, curve))
    names = P.CurveLabels({dot: word("maximum")}, within=ax)
    s = scene_of(a, x, ax, curve, dot, names)
    s.play(x.animate.set_value(1.))
    s.play(a.animate.set_value(-3.))
    with pytest.raises(ValueError, match="follows more than one value.* no side is clear wherever it comes to rest.*fades out before the next"):
        s.to_wire()


@pytest.mark.parametrize("seed", range(10))
def test_two_names_on_a_curve_at_any_two_paces(seed, tmp_path, pld_ir):  # noqa: F811
    """Wherever a point rests its name is off the curve, and off the other's while both rest."""
    r = np.random.default_rng(seed)
    name = r.choice([*CURVES])
    ax, curve, values, dots, names, s = two(name, *r.uniform([-2.6, .3], [-.3, 2.6]))
    for _ in range(int(r.integers(1, 4))):
        to = r.permutation(r.uniform([-2.6, .3], [-.3, 2.6]))  # they may pass each other, and rest apart
        moves = [v.animate(run_time=float(r.choice([.25, .5, .7, 1., 1.3])), rate_func=(P.linear, P.smooth)[r.integers(2)]).set_value(
            float(x)) for v, x in zip(values, to)]
        s.play(P.LaggedStart(*moves, lag_ratio=float(r.uniform(0, 1)))) if r.random() < .5 else s.play(*moves)
    s.wait(.2)
    ev = _run(s, tmp_path, pld_ir)
    n, own = len(ev.frames), points(ax, lambda v: number(CURVES[name], v), -3, 3)
    tracks = [follow(ev, dot, key, n) for dot, key in (("one", "A"), ("two", "B"))]
    spots = np.array([[spot for _, _, spot in t] for t in tracks])
    still = np.array([[k in (0, n - 1) or np.abs(p[[k - 1, k + 1]] - p[k]).max() < 1e-6 for k in range(n)] for p in spots])
    for k in range(n):
        for t, rests in zip(tracks, still[:, k]):
            at, size, spot = t[k]
            assert not rests or .05 < far(at, size, spot[None]) < .6 and far(at, size, own) > .03, (k, at, spot)
        if still[:, k].all():
            (p, m, _), (q, w, _) = (t[k] for t in tracks)
            assert np.any(np.abs(p - q) >= (m + w) / 2 - 1e-6), k


@pytest.mark.parametrize("name, start", [("cubic", -2.4), ("wave", -1.), ("cubic", 0.)])
@pytest.mark.parametrize("rate", [P.there_and_back, P.there_and_back_with_pause, P.wiggle], ids=["back", "pause", "wiggle"])
def test_a_point_that_goes_and_comes_back_is_off_its_curve_on_the_way(name, start, rate, tmp_path, pld_ir):  # noqa: F811
    f = CURVES[name]
    ax, x = plane(), P.ValueTracker(start)
    curve = ax.plot(f)
    dot = P.Dot(ax.i2gp(x.value, curve), key="dot")
    names = P.CurveLabels({dot: word("P")}, within=ax)
    s = scene_of(x, ax, curve, dot, names, *corners(names[dot]))
    s.play(x.animate(rate_func=rate).set_value(2.2))
    ev = _run(s, tmp_path, pld_ir)
    n, own = len(ev.frames), points(ax, lambda v: number(f, v), -3, 3)
    gaps = [far(at, size, own) for at, size, _ in follow(ev, "dot", "P", n)]
    assert np.mean(np.array(gaps) < .01) <= .25
    assert min(gaps[0], gaps[-1]) > .03
    if rate is P.there_and_back_with_pause:  # it rests there
        assert gaps[n // 2] > .03


@pytest.mark.parametrize("dots", [1, 4])
def test_a_part_is_measured_once_however_many_labels_and_instants_there_are(dots, monkeypatch):
    seen, placed = Counter(), ink._placed
    monkeypatch.setattr(ink, "_placed", lambda part: (seen.update([id(part)]), placed(part))[1])
    view = P.LiveRange((-3, 3), (-1.5, 2.5))
    ax = P.Axes(x_range=view, y_range=(-4, 4), within=P.Area(-6., -3.4, 6., 3.4), numbers=True)
    curve = ax.plot(CURVES["cubic"])
    points_ = [P.Dot(ax.i2gp(x, curve)) for x in (1., -1., 0., 2.)[:dots]]
    s = scene_of(ax, curve, *points_, P.CurveLabels({d: word(f"p{k}") for k, d in enumerate(points_)}, within=ax))
    s.play(view.to(1))
    s.to_wire()
    assert len(seen) > 20 and max(seen.values()) <= 2


def test_what_comes_into_a_live_plot_later_is_kept_clear_of(tmp_path, pld_ir):  # noqa: F811
    """A bar stands outside at first, where the plot is not measured, and beside the point in the end."""
    view = P.LiveRange((-3, 3), (4, 6))
    ax = P.Axes(x_range=view, y_range=(-4, 4), within=P.Area(-6., -3.4, 6., 3.4), numbers=True)
    dot = P.Dot(ax.c2p(5, 0), key="dot")
    lid = P.Square(1., key="lid").move_to(ax.c2p(5, 1))
    free, names = (P.CurveLabels({dot: word(k)}, within=ax, clear_of=c) for k, c in (("free", []), ("P", [lid])))
    s = scene_of(ax, dot, lid, names, free, *corners(names[dot]), *corners(free[dot]))
    s.play(view.to(1))
    ev = _run(s, tmp_path, pld_ir)
    last = len(ev.frames) - 1
    for key, clear in (("P", True), ("free", False)):
        (at, size), = boxes(ev, [key], last).values()
        box = ev.points("lid", last)[:, :2]
        middle, extent = (box.min(axis=0) + box.max(axis=0)) / 2, np.ptp(box, axis=0)
        assert np.any(np.abs(at - middle) >= (size + extent) / 2) == clear, key


def test_a_plot_that_comes_when_the_names_have_gone():
    def film(fade):
        ax, curve, (a, b), dots, names, s = two(a=-2., b=2.)
        s.play(a.animate.set_value(-1.))
        if fade:
            s.play(P.FadeOut(names))
        late = [ax.plot(lambda x, k=k: 1.6 + k + 0 * x) for k in np.linspace(-1.5, 1.5, 13)]  # all about where A rests
        s.play(*(P.Create(c) for c in late))
        return s

    film(True).to_wire()
    with pytest.raises(ValueError, match="no clear place for the label 'A'.*another plot on the axes"):
        film(False).to_wire()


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
