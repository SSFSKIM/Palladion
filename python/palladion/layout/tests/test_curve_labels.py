"""Labels beside their curves in built films: where the engine draws them, against the curves' own formulas."""

from __future__ import annotations

import math
import warnings

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.fitting import AreaFitWarning
from palladion.layout.tests.test_beside import far
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]

G = 9.8


def axes(x=(0, 8), y=(0, 5), **more):
    return P.Axes(x_range=x, y_range=y, within=P.Area(-6., -3.4, 6., 3.4, "plot"), numbers=True, names=("time", "height"),
                  **more)


def tag(k, **more):
    return P.MathTex(f"k={k}", font_size=30, key=f"l{k}", **more)


def corners(label):
    """Dots the engine puts at a label's corners as it draws it."""
    key = label.key
    return P.Dot(label.live.get_corner(P.DL), key=f"{key}.low"), P.Dot(label.live.get_corner(P.UR), key=f"{key}.high")


def boxes(ev, keys, f):
    at = {k: np.array([ev.points(f"{k}.{e}", f)[:, :2].mean(axis=0) for e in ("low", "high")]) for k in keys}
    return {k: (v.mean(axis=0), v[1] - v[0]) for k, v in at.items()}


def check(places, shapes):
    """Each label, `{key: (middle, size)}`, beside its own of `shapes`, and off the others and each other."""
    for k, (at, size) in places.items():
        gaps = {name: far(at, size, points) for name, points in shapes.items()}
        assert .04 < gaps[k] < .4 and all(g > gaps[k] for name, g in gaps.items() if name != k), (k, gaps)
        for other, (b, extent) in places.items():
            assert other == k or np.any(np.abs(at - b) >= (size + extent) / 2), (k, other)


def points(ax, f, low=0., high=8.):
    return np.array([ax.c2p(x, f(x))[:2] for x in np.linspace(low, high, 400)])


FALLS = {k: (lambda x, k=k: 4.6 * np.exp(-k * x / 8)) for k in (1, 2, 5)}


def falling(ax):
    return {k: ax.plot(lambda x, k=k: 4.6 * X.exp(-k * x / 8), key=f"c{k}") for k in FALLS}


@pytest.mark.parametrize("make", ["axes", "area"])
def test_labels_stand_beside_their_curves_in_the_film(make, tmp_path, pld_ir):  # noqa: F811
    ax = axes()
    curves = falling(ax)
    names = P.CurveLabels({curves[k]: tag(k) for k in FALLS},
                          within=ax if make == "axes" else P.Area(-5., -2.6, 6., 3.4), key="names")
    s = P.Scene(fps=10)
    s.add(ax, *(d for k in FALLS for d in corners(names[curves[k]])))
    s.play(P.FadeIn(names))  # in place before the curves are drawn
    s.play(*(P.Create(c) for c in curves.values()))
    s.play(names[curves[1]].animate.set_color(P.RED), P.FadeOut(curves[2], names[curves[2]]))
    ev = _run(s, tmp_path, pld_ir)
    first = boxes(ev, [f"l{k}" for k in FALLS], 0)
    check(first, {f"l{k}": points(ax, f) for k, f in FALLS.items()})
    for f in range(1, len(ev.frames)):
        for k, (at, _) in boxes(ev, first, f).items():
            np.testing.assert_allclose(at, first[k][0], atol=1e-9)


def throws(angles, speed, height, tracked=True):
    """The projectile lesson's paths, each drawn by its own tracker."""
    def seconds(d):
        up = speed * math.sin(math.radians(d))
        return (up + math.sqrt(up * up + 2 * G * height)) / G

    def flight(d, t):
        a = math.radians(d)
        return speed * math.cos(a) * t, height + speed * math.sin(a) * t - G * t * t / 2

    top = max(flight(d, speed * math.sin(math.radians(d)) / G)[1] for d in angles)
    ax = P.Axes(x_range=P.data_range([flight(d, seconds(d))[0] for d in angles], zero=True), y_range=(0, 5 * math.ceil(top / 5), 5),
                within=P.Area(-6.6, -3.6, 6.6, 3.2) if not height else P.Area(-6.6, -3.6, 2.4, 3.8), equal_units=True,
                names=("distance (m)", "height (m)"), numbers=True)
    drawn = {d: P.ValueTracker(0, key=f"t{d}") for d in angles}
    paths = {d: P.ParametricFunction(lambda s, d=d: ax.c2p(*flight(d, s * seconds(d) * drawn[d].value)), t_range=(0, 1),
                                     stroke_width=5, key=f"path{d}") for d in angles}
    shapes = {f"l{d}": np.array([ax.c2p(*flight(d, t))[:2] for t in np.linspace(0, seconds(d), 400)]) for d in angles}
    return ax, drawn, paths, shapes


@pytest.mark.parametrize("angles, speed, height", [((15, 30, 45, 60, 75), 20, 0), ((0, 15, 30, 45, 60, 75), 14, 25),
                                                   ((20, 35, 45, 55, 70), 25, 0)])
def test_the_paths_of_the_throws_are_named_whatever_the_angles(angles, speed, height, tmp_path, pld_ir):  # noqa: F811
    ax, drawn, paths, shapes = throws(angles, speed, height)
    names = P.CurveLabels({paths[d]: P.MathTex(rf"{d}^\circ", font_size=32, key=f"l{d}") for d in angles}, within=ax)
    s = P.Scene(fps=5)
    s.add(ax, *drawn.values(), *paths.values(), *(c for d in angles for c in corners(names[paths[d]])))
    for d in angles[::-1]:
        s.play(P.FadeIn(names[paths[d]]), drawn[d].animate.set_value(1.))
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", AreaFitWarning)
        ev = _run(s, tmp_path, pld_ir)
    first = boxes(ev, shapes, 0)
    check(first, shapes)
    for k, (at, _) in boxes(ev, shapes, len(ev.frames) - 1).items():
        np.testing.assert_allclose(at, first[k][0], atol=1e-9)


@pytest.mark.parametrize("how", ["range", "inside", "back and forth", "together", "lagged", "through another"])
def test_a_curve_a_value_draws_is_labelled_where_it_will_be(how):
    """The same places as for the curve drawn whole."""
    def f(x):
        return .3 * x * (8 - x)

    ax = axes()
    whole = P.CurveLabels({ax.plot(f): tag(1)}, within=ax)[0].get_center()
    u, half = P.ValueTracker(0.), P.ValueTracker(0.)
    end = 2 * half.value if how == "through another" else u.value
    if how == "inside":
        curve = P.ParametricFunction(lambda s: ax.c2p(8 * s * u.value, f(8 * s * u.value)), t_range=(0, 1))
    else:
        curve = ax.plot(f, x_range=(0, 8 * end))
    names = P.CurveLabels({curve: tag(1)}, within=ax)
    s = P.Scene(fps=30)
    s.add(ax, u, half, curve, names)
    grow = u.animate.set_value(1.)
    if how == "back and forth":
        s.play(u.animate(rate_func=P.there_and_back).set_value(1.))
    elif how == "together":
        s.play(u.animate.increment_value(.5))
        s.play(u.animate.increment_value(.5))
    elif how == "lagged":
        s.play(P.LaggedStart(grow, P.FadeIn(P.Dot())))
    else:
        s.play(half.animate.set_value(.5) if how == "through another" else grow)
    s.to_wire()
    np.testing.assert_allclose(names._plan._asked[1][0][0], whole[:2], atol=.06)


def test_a_compile_leaves_the_labels_as_they_were():
    ax, drawn, paths, _ = throws((0, 15, 30, 45, 60, 75), 14, 25)
    names = P.CurveLabels({p: P.MathTex(rf"{d}^\circ", font_size=32) for d, p in paths.items()}, within=ax)
    s = P.Scene(fps=30)
    s.add(ax, *drawn.values(), *paths.values(), names)
    s.play(*(t.animate.set_value(1.) for t in drawn.values()))
    with pytest.warns(AreaFitWarning, match=r"no clear place for the label '15\^\\\\circ'.*drawn at 0.\d+ of their size"):
        first = s.to_wire()
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        assert s.to_wire() == first


# -- what is said ------------------------------------------------------------------------------
def test_a_label_with_no_clear_place_stops_the_build_and_is_named():
    ax = axes()
    curves = {d: ax.plot(lambda x, d=d: 2 + d + .1 * x, key=f"c{i}") for i, d in enumerate((0, .2, .4))}
    with pytest.raises(ValueError, match=r"no clear place for the label 'k=0.2' beside the curve 'c1'.*'c0'.*smaller type"):
        P.CurveLabels({c: tag(d) for d, c in curves.items()}, within=ax)


def test_a_place_that_is_asked_for_and_not_clear_says_so():
    ax = axes()
    c = ax.plot(lambda x: .5 * x, key="c")
    wall = P.Rectangle(width=3, height=3, fill_opacity=1).move_to(ax.c2p(4, 2))
    with pytest.raises(ValueError, match=r"at=0.5 and side=P.UP: in its way .*the Rectangle.*Leave out what is asked"):
        P.CurveLabels({c: tag(1)}, within=ax, at=.5, side=P.UP, clear_of=wall)
    outside = P.CurveLabels({c: tag(1)}, within=ax, clear_of=[wall])[c]
    assert abs(outside.get_center()[0] - ax.c2p(4, 2)[0]) > 1.5
    with pytest.raises(ValueError, match=r"the curve 'c' has no crest.*at=\"end\""):
        P.CurveLabels({c: tag(1)}, within=ax, at="crest")


@pytest.mark.parametrize("f, crest", [
    (lambda x: 3 + X.cos(x * P.PI / 4), 8), (lambda x: 3 + X.cos(x * P.PI / 2), 4),
    (lambda x: 1 + .3 * x + .8 * X.cos(x * P.PI / 2), 4), (lambda x: 3 - .3 * X.cos(x * P.PI / 4), 4)],
    ids=["none inside", "as high as its ends", "lower than its end", "above its ends"])
def test_a_crest_is_where_the_curve_comes_down_both_ways_however_high_its_ends(f, crest):
    ax = axes()
    c = ax.plot(f, key="c")
    if crest == 8:  # one valley, no crest
        with pytest.raises(ValueError, match="no crest"):
            P.CurveLabels({c: tag(1)}, within=ax, at="crest")
        return
    x, y = ax.p2c(P.CurveLabels({c: tag(1)}, within=ax, at="crest")[c].get_center())
    assert abs(x - crest) < .8 and y > f(x)


def test_where_and_which_side_are_said_for_one_or_for_all():
    ax = axes()
    a, b = (ax.plot(lambda x, k=k: k * x + 1, key=f"c{k}") for k in (.1, .4))
    names = P.CurveLabels({a: tag(1), b: tag(2)}, within=ax, at={a: "start"}, side=P.DOWN)
    x, y = ax.p2c(names[a].get_center())
    assert x < 1.5 and y < .1 * x + 1 and ax.p2c(names[b].get_center())[1] < .4 * ax.p2c(names[b].get_center())[0] + 1


@pytest.mark.parametrize("call, message", [
    (lambda ax, c: P.CurveLabels({}, ax), "at least one label"),
    (lambda ax, c: P.CurveLabels({c: "fast"}, ax), r"write P.Text\('fast'\)"),
    (lambda ax, c: P.CurveLabels({P.Text("x"): P.Text("y")}, ax), "drawn as a line"),
    (lambda ax, c: P.CurveLabels([(c, tag(1)), (c, tag(2))], ax), "two labels for one curve"),
    (lambda ax, c: P.CurveLabels({c: tag(1)}, c), "within= is the axes"),
    (lambda ax, c: P.CurveLabels({c: tag(1)}, ax, at="top"), '"start", "end", "crest"'),
    (lambda ax, c: P.CurveLabels({c: tag(1)}, ax, side=P.UR), "P.UP, P.DOWN, P.LEFT or P.RIGHT"),
    (lambda ax, c: P.CurveLabels({c: tag(1)}, ax, at={P.Dot(): 1}), "none of the curves"),
    (lambda ax, c: P.CurveLabels({c: P.DecimalNumber(P.ValueTracker(0).value)}, ax), "say how far it goes"),
])
def test_what_is_not_a_curve_a_label_or_a_place_is_named(call, message):
    ax = axes()
    with pytest.raises((TypeError, ValueError, KeyError), match=message):
        call(ax, ax.plot(lambda x: .5 * x))


# -- what moves ----------------------------------------------------------------------------------
def scene_of(*mobs):
    s = P.Scene(fps=30)
    s.add(*mobs)
    return s


def one():
    ax = axes()
    c = ax.plot(lambda x: .5 * x, key="c")
    return ax, c, P.CurveLabels({c: tag(1)}, within=ax)


def test_the_plot_and_its_labels_move_as_one(tmp_path, pld_ir):  # noqa: F811
    ax, c, names = one()
    low, high = corners(names[c])
    s = scene_of(ax, c, names, low, high)
    before = names[c].get_center()
    s.play(P.VGroup(ax, c, names).animate.shift(P.UP))
    s.play(ax.animate.shift(P.LEFT), c.animate.shift(P.LEFT), names.animate.shift(P.LEFT))
    ev = _run(s, tmp_path, pld_ir)
    at, _ = boxes(ev, ["l1"], len(ev.frames) - 1)["l1"]
    np.testing.assert_allclose(at, before[:2] + (-1, 1), atol=1e-6)


@pytest.mark.parametrize("play, message", [
    (lambda ax, c, n: [c.animate.shift(P.UP)], "moves the curve 'c'"),
    (lambda ax, c, n: [ax.animate.shift(P.UP)], "moves the Axes"),
    (lambda ax, c, n: [P.VGroup(ax, c).animate.scale(.5)], "moves the"),
    (lambda ax, c, n: [n.animate.shift(P.UP)], "moves the label 'k=1' away from the curve 'c'"),
    (lambda ax, c, n: [P.Transform(c, ax.plot(lambda x: 4 - .2 * x))], "(moves|changes the shape of) the curve 'c'"),
])
def test_a_curve_that_leaves_its_label_is_refused_by_the_animation(play, message):
    ax, c, names = one()
    s = scene_of(ax, c, names)
    s.play(*play(ax, c, names))
    with pytest.raises(ValueError, match=rf"at .*test_curve_labels.py:\d+ {message}.*Move them as one"):
        s.to_wire()


def test_a_label_that_is_gone_by_then_holds_nothing_back():
    ax, c, names = one()
    s = scene_of(ax, c, names)
    s.play(P.ReplacementTransform(c, ax.plot(lambda x: 4 - .2 * x)), P.FadeOut(names))
    s.to_wire()
    for back in (False, True):
        ax, c, names = one()
        s = scene_of(ax, c, names)
        s.play(P.FadeOut(names[c]))
        s.play(ax.animate.shift(P.UP), c.animate.shift(P.DOWN))
        if not back:
            s.to_wire()
            continue
        s.play(P.FadeIn(names[c]))
        with pytest.raises(ValueError, match="would stay where it is"):
            s.to_wire()


def test_labels_made_after_the_plot_has_moved_stand_where_it_is():
    ax = axes()
    c = ax.plot(lambda x: .5 * x, key="c")
    s = scene_of(ax, c)
    s.play(P.VGroup(ax, c).animate.shift((-4, .5, 0)))
    names = P.CurveLabels({c: tag(1)}, within=ax)
    s.play(P.FadeIn(names))
    s.play(P.VGroup(ax, c, names).animate.shift((4, -.5, 0)))
    want = names[c].get_center()
    s.to_wire()
    still = one()[2][0].get_center()
    np.testing.assert_allclose(want, still, atol=.05)


def test_labels_found_at_the_build_are_made_before_the_plot_moves():
    ax, u = axes(), P.ValueTracker(0.)
    c = ax.plot(lambda x: .5 * x, x_range=(0, u.value), key="c")
    s = scene_of(ax, u, c)
    s.play(P.VGroup(ax, c).animate.shift(.5 * P.UP))
    names = P.CurveLabels({c: tag(1)}, within=ax)
    s.play(u.animate.set_value(8.), P.FadeIn(names))
    with pytest.raises(ValueError, match=r"AnimationBuilder at .* moves .* first.*make the labels before the first play"):
        s.to_wire()


def test_a_label_moved_by_hand_where_its_place_is_not_known_yet_is_refused():
    ax, u = axes(), P.ValueTracker(0.)
    c = ax.plot(lambda x: .5 * x, x_range=(0, u.value), key="c")
    names = P.CurveLabels({c: tag(1)}, within=ax)
    names[c].shift(.1 * P.UP)
    s = scene_of(ax, u, c, names)
    s.play(u.animate.set_value(8.))
    with pytest.raises(ValueError, match="a label was moved after the labels were made.*at= and side="):
        s.to_wire()


def test_a_plane_and_its_grid():
    plane = P.NumberPlane(x_range=(-6, 6), y_range=(-3, 3))
    c = plane.plot(lambda x: .1 * x * x - 1, key="c")
    names = P.CurveLabels({c: tag(1)}, within=plane)
    scene_of(plane, c, names).to_wire()


def test_fades_calls_for_attention_and_colours_move_nothing():
    ax, c, names = one()
    s = scene_of(ax, c, names)
    s.play(P.Indicate(names[c]), P.Indicate(c))
    s.play(P.FadeOut(c, shift=P.UP), names.animate.set_opacity(.3))
    s.to_wire()


def test_a_curve_a_value_bends_is_refused_with_what_to_write():
    ax = axes()
    k = P.ValueTracker(.2)
    c = ax.plot(lambda x: k.value * x, key="c")
    names = P.CurveLabels({c: tag(1)}, within=ax)
    s = scene_of(ax, k, c, names)
    s.play(k.animate.set_value(.5))
    with pytest.raises(ValueError, match=r"CurveLabels \(made at .*:\d+\): the curve 'c' .*bends.*P.LabelColumn.*need not be"):
        s.to_wire()
    # What it says to write: the shape the label is for, which the scene never holds.
    ax = axes()
    k = P.ValueTracker(.2)
    c = ax.plot(lambda x: k.value * x, key="c")
    names = P.CurveLabels({ax.plot(lambda x: .5 * x): tag(1)}, within=ax)
    s = scene_of(ax, k, c)
    s.play(k.animate.set_value(.5))
    s.play(P.FadeIn(names))
    s.to_wire()


def test_a_value_with_no_end_that_can_be_known_is_said():
    ax = axes()
    c = ax.plot(lambda x: .5 * x + .1 * X.sin(X.time()), key="c")
    s = scene_of(ax, c, P.CurveLabels({c: tag(1)}, within=ax))
    s.wait(1)
    with pytest.raises(ValueError, match="cannot be read before the scene plays: it follows the time"):
        s.to_wire()


def test_a_thing_to_keep_clear_of_counts_where_it_goes():
    ax = axes()
    c = ax.plot(lambda x: 0 * x + 2, key="c")
    free = P.CurveLabels({c: tag(1)}, within=ax)[c].get_center()
    u = P.ValueTracker(0.)
    ball = P.Dot(radius=.3, key="ball").move_to(ax.c2p(8 * u.value, 2.4))
    names = P.CurveLabels({c: tag(1)}, within=ax, clear_of=[ball])
    s = scene_of(ax, c, u, ball, names)
    s.play(u.animate.set_value(1.))
    s.to_wire()
    assert free[1] > ax.c2p(0, 2)[1] > names._plan._asked[1][0][0][1]
    s = scene_of(*(got := one()), dot := P.Dot(key="d"))
    s.play(dot.animate.shift(P.UP))
    s.to_wire()  # not named: not looked at
    ax, c, _ = got


@pytest.mark.parametrize("move", ["shift", "scale", "small"])
def test_a_label_found_at_the_build_stays_with_its_plot_once_it_has_moved(move, tmp_path, pld_ir):  # noqa: F811
    u = P.ValueTracker(0.)
    c = P.ParametricFunction(lambda t: (4 * t * u.value, 0, 0), t_range=(0, 1))
    name = tag(1)
    room = P.Area(-1, -1, 4.5, 2) if move != "small" else P.Area(-1, -.05, 4.5, .13 + .9 * name.height)
    names = P.CurveLabels({c: name}, room, side=P.UP)
    s = scene_of(c, names, u, *corners(names[c]))
    s.play(u.animate.set_value(1.))
    plot = P.VGroup(c, names).animate
    s.play(plot.scale(.5, about_point=P.ORIGIN) if move == "scale" else plot.shift(P.UP))
    s.wait(.5)
    with warnings.catch_warnings():
        warnings.simplefilter("ignore", AreaFitWarning)
        ev = _run(s, tmp_path, pld_ir)
    (first, size), (last, after) = (boxes(ev, ["l1"], f)["l1"] for f in (0, len(ev.frames) - 1))
    np.testing.assert_allclose(last, first * .5 if move == "scale" else first + (0, 1), atol=1e-6)
    np.testing.assert_allclose(after, size * (.5 if move == "scale" else 1), atol=1e-6)


def test_a_value_that_goes_and_comes_back_by_steps_draws_no_more_than_it_drew():
    ax, u = axes(), P.ValueTracker(0.)
    c = P.ParametricFunction(lambda t: ax.c2p(6 * t * u.value, 2), t_range=(0, 1))
    s = scene_of(ax, u, c, P.CurveLabels({c: tag(1)}, within=ax))
    s.play(u.animate.set_value(.6))
    s.play(u.animate.increment_value(-.6))
    s.to_wire()


@pytest.mark.parametrize("turn", [lambda c: c.animate.rotate(P.PI / 2, about_point=P.ORIGIN), lambda c: P.Rotate(c, P.PI / 2),
                                  lambda c: c.animate.flip(P.UP)])
def test_labels_made_after_their_curve_was_turned_stand_beside_it(turn):
    c = P.Line((-2, -2, 0), (2, 2, 0), key="c")  # as wide and as high as before
    s = scene_of(c)
    s.play(turn(c))
    names = P.CurveLabels({c: tag(1)}, P.Area(-5, -3, 5, 3), at="end")
    s.play(P.FadeIn(names))
    s.to_wire()
    x, y = names[c].get_center()[:2]
    assert abs(x + y) / 2**.5 < .7 < abs(x - y) / 2**.5  # beside the line from the upper left to the lower right


def plot_that(opens):
    """A plot whose view a play has changed, its two curves, and how to change it again."""
    if opens == "closes in":
        view = P.LiveRange((0, 8), (2, 4))
        ax, again = axes(x=view), view.to(0)
        curves = {k: ax.plot(lambda x, k=k: 1 + .8 * x / k, x_range=(0, 8), key=f"c{k}") for k in (1, 2)}
        return ax, curves, [view.to(1)], again
    slope = P.ValueTracker(.5)
    ax = axes()
    curves = {k: ax.plot(lambda x, k=k: 1 + slope.value * x / k, key=f"c{k}") for k in (1, 2)}
    plot = P.VGroup(ax, *curves.values())
    return ax, curves, [plot.animate.scale(.6, about_point=P.ORIGIN).shift(P.RIGHT)], slope.animate.set_value(.2)


@pytest.mark.parametrize("opens", ["closes in", "large"])
def test_labels_made_after_a_play_stand_by_the_plot_as_it_left_it(opens, tmp_path, pld_ir):  # noqa: F811
    ax, curves, plays, again = plot_that(opens)
    s = scene_of(ax, *curves.values())
    s.play(*plays)
    names = P.CurveLabels({c: tag(k) for k, c in curves.items()}, within=ax)
    s.play(P.FadeIn(names))
    low, high, rise = (2, 4, .8) if opens == "closes in" else (0, 8, .5)
    shapes = {f"l{k}": points(ax, lambda x, k=k: 1 + rise * x / k, low, high) for k in curves}
    s.play(P.FadeIn(P.VGroup(*(d for n in names for d in corners(n)))))
    ev = _run(s, tmp_path, pld_ir)
    check(boxes(ev, shapes, -1), shapes)


@pytest.mark.parametrize("opens", ["closes in", "large"])
def test_labels_made_after_a_play_are_for_that_view(opens):
    for gone in (False, True):
        ax, curves, plays, again = plot_that(opens)
        s = scene_of(ax, *curves.values())
        s.play(*plays)
        names = P.CurveLabels({c: tag(k) for k, c in curves.items()}, within=ax)
        s.play(P.FadeIn(names))
        if gone:
            s.play(P.FadeOut(names))
        s.play(again)
        if gone:
            s.to_wire()
            continue
        with pytest.raises(ValueError, match=r"changes a value the plot is drawn from.*Fade the label out by then"):
            s.to_wire()


def test_a_label_is_gone_when_its_last_part_is():
    for parts in (1, 2):
        c = P.Line((-2, 0, 0), (2, 0, 0), key="c")
        label = P.VGroup(tag(1), tag(2)).arrange(P.RIGHT)
        s = scene_of(c, P.CurveLabels({c: label}, P.Area(-5, -3, 5, 3)))
        for m in label[:parts]:
            s.play(P.FadeOut(m))
        s.play(c.animate.shift(P.DOWN))
        if parts == 2:
            s.to_wire()
            continue
        with pytest.raises(ValueError, match="would stay where it is"):
            s.to_wire()


def test_a_stroke_that_grows_over_its_label_is_refused_or_kept_clear_of():
    def drawn(u):
        c = P.ParametricFunction(lambda t: (4 * t * u, 0, 0), t_range=(0, 1), key="c")
        return c, P.CurveLabels({c: tag(1)}, P.Area(-1, -1, 4.5, 2), side=P.UP)

    for width in (8, 50):
        c, names = drawn(1.)
        s = scene_of(c, names)
        s.play(c.animate.set_stroke(width=width))
        if width == 8:
            s.to_wire()
            continue
        with pytest.raises(ValueError, match="now touches its curve: a line is drawn wider.*buff="):
            s.to_wire()
    u = P.ValueTracker(0.)
    c, names = drawn(u.value)
    s = scene_of(c, names, u)
    s.timeline = u.animate.set_value(1.)
    s.to_wire()
    before = names._plan._asked[1][0][0][1]
    c.set_stroke(width=50)
    s.to_wire()
    assert names._plan._asked[1][0][0][1] - before == pytest.approx(.25 - .02, abs=.01)


def test_a_thing_that_goes_to_and_fro_quickly_is_kept_clear_of():
    u = P.ValueTracker(0.)
    ball = P.Dot(radius=.15).move_to((4, 2 - 1.75 * X.sin(32 * P.PI * u.value), 0))
    c = P.Line((-4, 0, 0), (4, 0, 0))
    names = P.CurveLabels({c: tag(1)}, P.Area(-5, -3, 5, 3), clear_of=[ball], side=P.UP)
    s = scene_of(c, u, ball, names)
    s.play(u.animate(run_time=6.4, rate_func=P.linear).set_value(1.))
    s.to_wire()
    at = names._plan._asked[1][0][0]
    assert abs(at[0] - 4) > .15 + names[0].width / 2


def test_clear_of_may_be_made_as_it_is_read():
    c = P.Line((-4, 0, 0), (4, 0, 0))
    wall = P.Rectangle(width=3, height=2, fill_opacity=1).move_to((4, 0, 0))
    names = P.CurveLabels({c: tag(1)}, P.Area(-5, -3, 5, 3), clear_of=iter([wall]))
    assert names[0].get_right()[0] < 2.5


def test_a_label_may_stand_past_the_start():
    c = P.Line((-2, 0, 0), (2, 0, 0))
    names = P.CurveLabels({c: tag(1)}, P.Area(-5, -3, 5, 3), at="start", side=P.LEFT)
    np.testing.assert_allclose(names[0].get_right()[:2], (-2 - .12 - .02, 0), atol=1e-3)


def test_a_plot_of_a_table_is_a_curve():
    ax = axes()
    table = X.SampledTable(0, 8, [1, 2, 3])
    c = ax.plot(lambda x: X.sampled(table, x))
    at = P.CurveLabels({c: tag(1)}, within=ax, at="end")[0].get_center()
    assert abs(at[1] - ax.c2p(8, 3)[1]) < .8


def test_what_was_moved_after_the_labels_were_made_is_refused():
    ax, c, names = one()
    P.VGroup(ax, c, names).shift(.5 * P.UP)
    scene_of(ax, c, names).to_wire()
    ax, c, names = one()
    c.shift(P.UP)
    with pytest.raises(ValueError, match=r"the label 'k=1' .*was moved after the labels were made"):
        scene_of(ax, c, names).to_wire()


# -- other curves and labels -------------------------------------------------------------------
def test_lines_arcs_groups_and_sampled_plots_are_curves():
    ax = axes()
    curves = [P.Line(ax.c2p(1, 1), ax.c2p(7, 1), key="line"), P.Arc(radius=1, angle=P.PI, key="arc").move_to(ax.c2p(4, 2.5)),
              ax.plot(lambda x: 4.5 + .02 * math.floor(x), samples=40, key="steps"),
              P.VGroup(P.DashedLine(ax.c2p(1, 3.8), ax.c2p(3, 3.8)), P.Line(ax.c2p(5, 3.8), ax.c2p(7, 3.8)))]
    names = P.CurveLabels([(c, tag(k)) for k, c in enumerate(curves)], within=ax)
    for k, c in enumerate(curves):
        at, half = names[c].get_center(), np.array([names[k].width, names[k].height])
        box = c.get_corner(P.DL)[:2] - .4 - half, c.get_corner(P.UR)[:2] + .4 + half
        assert np.all(at[:2] > box[0]) and np.all(at[:2] < box[1])
    scene_of(ax, *curves, names).to_wire()


def test_a_live_number_in_a_label_keeps_its_room(tmp_path, pld_ir):  # noqa: F811
    ax = axes()
    v = P.ValueTracker(0.)
    c = ax.plot(lambda x: 0 * x + 2, key="c")
    label = P.VGroup(P.MathTex("k=", font_size=30), P.DecimalNumber(v.value, value_range=(0, 1000), font_size=30))
    label.arrange(P.RIGHT, buff=.08)
    names = P.CurveLabels({c: label}, within=ax, at="end")
    low, high = P.Dot(label.live.get_corner(P.DL), key="v.low"), P.Dot(label.live.get_corner(P.UR), key="v.high")
    s = scene_of(ax, c, v, names, low, high)
    s.play(v.animate(run_time=.5).set_value(1000.))
    ev = _run(s, tmp_path, pld_ir)
    places = [boxes(ev, ["v"], f)["v"] for f in range(len(ev.frames))]
    lefts = [at[0] - size[0] / 2 for at, size in places]
    np.testing.assert_allclose(lefts, lefts[0], atol=1e-6)
    assert places[-1][1][0] > 1.4 * places[0][1][0]
    assert all(at[0] + size[0] / 2 <= 6. + 1e-6 for at, size in places)


def test_a_readout_is_a_label_and_a_thing_to_keep_clear_of_by_its_room(tmp_path, pld_ir):  # noqa: F811
    """Both as wide as the value can make them, though the value is small as the labels are placed."""
    ax, v = axes(), P.ValueTracker(0.)
    c, d = ax.plot(lambda x: 0 * x + 1, key="c"), ax.plot(lambda x: 0 * x + 3, key="d")

    def line(k):
        n = P.DecimalNumber(v.value, num_decimal_places=0, value_range=(0, 100000), font_size=30, key=k)
        return P.Readout("k = ", n, " m")

    label, note = line("v"), line("w")
    bare = P.CurveLabels({c: tag(0), d: P.Text("d")}, within=ax)[c].get_center()
    note.move_to(bare).shift(((note.width - .2) / 2, 0, 0))  # the tag's place is in the note's room, past its digits now
    names = P.CurveLabels({c: tag(1), d: label}, within=ax, clear_of=[note])
    s = scene_of(ax, c, d, v, note, names, *corners(names[c]))
    for mob, k in ((label, "v"), (note, "w")):
        s.add(P.Dot(mob.live.get_corner(P.DL), key=f"{k}.low"), P.Dot(mob.live.get_corner(P.UR), key=f"{k}.high"))
    s.play(v.animate(run_time=.5).set_value(100000.))
    ev = _run(s, tmp_path, pld_ir)
    first = boxes(ev, ["v", "w", "l1"], 0)
    for f in range(len(ev.frames)):
        now = boxes(ev, ["v", "w", "l1"], f)
        np.testing.assert_allclose([np.concatenate(now[k]) for k in now], [np.concatenate(first[k]) for k in now], atol=1e-4)
    (at, size), (b, room) = first["l1"], first["w"]
    assert np.any(np.abs(at - b) >= (size + room) / 2)
    assert np.all(np.abs(bare[:2] - b) < (size + room) / 2)  # where it stands when the note is not named


@pytest.mark.parametrize("later", [False, True])
@pytest.mark.parametrize("edge", [P.LEFT, P.ORIGIN, P.RIGHT])
def test_a_live_number_keeps_the_room_on_the_side_it_grows_to(edge, later, tmp_path, pld_ir):  # noqa: F811
    v, u = P.ValueTracker(1.), P.ValueTracker(0. if later else 1.)
    c = P.Line((-4, 0, 0), (4, 0, 0)) if not later else P.ParametricFunction(lambda t: (8 * t * u.value - 4, 0, 0), t_range=(0, 1))
    n = P.DecimalNumber(v.value, value_range=(0, 10000), edge_to_fix=edge, key="n")
    area = P.Area(-5, -3, 5, 3)
    names = P.CurveLabels({c: n}, area, at="start", side=P.UP)
    s = scene_of(c, v, u, names, *corners(n))
    s.play(v.animate(run_time=.5).set_value(10000.), u.animate(run_time=.5).set_value(1.))
    ev = _run(s, tmp_path, pld_ir)
    for f in range(len(ev.frames)):
        at, size = boxes(ev, ["n"], f)["n"]
        assert at[0] - size[0] / 2 > area.x0 - 1e-6 and at[1] - size[1] / 2 > .02 + .12 - .02


def test_a_live_number_that_would_grow_over_the_rest_of_its_label_is_refused():
    v = P.ValueTracker(1.)
    label = P.VGroup(P.DecimalNumber(v.value, value_range=(0, 10000)), P.MathTex("m")).arrange(P.RIGHT, buff=.1)
    with pytest.raises(ValueError, match="CurveLabels.*grows to .*Put the number last in the row"):
        P.CurveLabels({P.Line((-4, 0, 0), (4, 0, 0)): label}, P.Area(-5, -3, 5, 3))


def test_labels_are_found_by_curve_label_and_place():
    ax, c, names = one()
    assert names[c] is names[0] is names[names[c]] and len(names) == 1
    with pytest.raises(KeyError, match="neither a curve nor a label"):
        names[ax]


# -- the promise: what is found clear is clear in every frame ---------------------------------------
LINE = P.Area(-5, -3, 5, 3)


def test_a_bar_that_grows_over_a_place_is_kept_clear_of():
    ax = axes()
    height = P.ValueTracker(.4)
    bar = ax.plot_bars({4: height.value}, width=1.)[4]
    c = ax.plot(lambda x: 0 * x + 2, x_range=(3.4, 4.6), key="c")
    names = P.CurveLabels({c: tag(1)}, within=ax, clear_of=[bar])
    s = scene_of(ax, height, bar, c, names)
    s.play(height.animate.set_value(4.))
    s.to_wire()
    at, half = names._plan._asked[1][0][0], names[c].width / 2
    assert abs(at[0] - ax.c2p(4, 0)[0]) > .5 * (ax.c2p(1, 0) - ax.c2p(0, 0))[0] + half


def test_a_label_does_not_stand_on_the_edge_of_an_area():
    ax = axes()
    k = P.ValueTracker(1.)
    region = ax.get_area(ax.plot(lambda x: 3 + 0 * x), x_range=(2, 2 + k.value))
    c = ax.plot(lambda x: 1.5 + 0 * x, key="c")
    names = P.CurveLabels({c: tag(1)}, within=ax, clear_of=[region])
    s = scene_of(ax, k, region, c, names)
    s.play(k.animate.set_value(2.))
    s.to_wire()
    x = names._plan._asked[1][0][0][0] + np.array([-.5, .5]) * names[c].width
    assert x[0] > ax.c2p(4, 0)[0] or x[1] < ax.c2p(2, 0)[0]


def test_a_curve_moved_by_one_value_and_bent_by_another_is_read_at_both():
    t, u = P.ValueTracker(0.), P.ValueTracker(0.)
    other = P.ParametricFunction(lambda s: (-4 + 8 * s, t.value, 0), t_range=(0, 1)).shift(-u.value * P.UP)
    c = P.Line((-4, .85, 0), (4, .85, 0))
    names = P.CurveLabels({c: tag(1)}, LINE, clear_of=[other], side=P.UP)
    s = scene_of(c, t, u, other, names)
    s.play(t.animate.set_value(1.))
    s.play(u.animate.set_value(1.))
    with pytest.raises(ValueError, match="no clear place.*in its way.*ParametricFunction"):
        s.to_wire()


@pytest.mark.parametrize("values", [1, 2, 3])
def test_what_moves_a_long_way_is_kept_clear_of_between_the_values_it_is_read_at(values):
    u = [P.ValueTracker(0.) for _ in range(values)]
    ball = P.Dot(radius=.02).move_to((-4 + 8 * u[0].value, .3 + .02 * sum(t.value for t in u), 0))
    c = P.Line((-4, 0, 0), (4, 0, 0))
    names = P.CurveLabels({c: tag(1)}, LINE, clear_of=[ball], at=.45, side=P.UP)
    s = scene_of(c, *u, ball, names)
    s.play(*(t.animate.set_value(1.) for t in u))
    with pytest.raises(ValueError, match="no clear place.*in its way are the Dot"):
        s.to_wire()


@pytest.mark.parametrize("how", ["later", "by a value"])
def test_a_shape_filled_later_is_filled_where_a_label_would_be(how):
    u = P.ValueTracker(0.)
    c = P.Line((-1, 0, 0), (1, 0, 0), key="c")
    frame = P.Rectangle(width=4, height=3)
    if how == "by a value":
        frame.set_fill(P.RED, opacity=u.value)
    names = P.CurveLabels({c: tag(1)}, LINE, clear_of=[frame])
    s = scene_of(c, u, frame, names)
    s.play(frame.animate.set_fill(P.RED, opacity=1.) if how == "later" else u.animate.set_value(1.))
    with pytest.raises(ValueError, match="filled after the labels were made" if how == "later" else "no clear place"):
        s.to_wire()


def test_the_room_of_axes_is_scaled_and_moved_with_them():
    ax = P.Axes(x_range=(0, 1), y_range=(0, 1), within=P.Area(-3, -3, 3, 3), numbers=True)
    ax.scale(.5, about_point=P.ORIGIN).shift(P.RIGHT)
    c = ax.plot(lambda x: 0 * x + .97)
    with pytest.raises(ValueError, match="edge of the axes"):
        P.CurveLabels({c: tag(1)}, within=ax, side=P.UP)
    at = P.CurveLabels({c: tag(1)}, within=ax)[c]
    assert at.get_top()[1] < 1.5 and at.get_right()[0] < 2.5
    ax.stretch(-1, 0, about_point=P.ORIGIN)
    at = P.CurveLabels({ax.plot(lambda x: x): tag(1)}, within=ax)[0]
    assert -2.5 < at.get_left()[0] and at.get_right()[0] < .5
    ax.rotate(.3)
    with pytest.raises(ValueError, match="turned.*within=P.Area"):
        P.CurveLabels({ax.plot(lambda x: x): tag(1)}, within=ax)


def test_the_line_at_zero_is_one_of_the_lines_of_the_axes():
    values = {1: -2., 2: 1., 3: 3.}
    ax = P.Axes(P.bar_range(values), P.data_range(list(values.values()), zero=True), within=LINE, numbers=True)
    assert ax.zero_line is not None
    zero = ax.c2p(1, 0)[1]
    c = P.Line((-3, zero - .25, 0), (3, zero - .25, 0), key="c")
    for side in (None, P.UP):
        try:
            at = P.CurveLabels({c: tag(1)}, within=ax, side=side)[c]
        except ValueError as e:
            assert "the lines of the axes" in str(e)
            continue
        assert at.get_top()[1] < zero or at.get_bottom()[1] > zero


def outlines(kind, values):
    """What a moving thing of the test below draws at its values, worked out here, as points."""
    a, b = values
    t = np.linspace(0, 1, 400)
    if kind == "bar":
        return np.concatenate([np.column_stack([np.full(400, x), 3.6 * a * t]) for x in np.linspace(2.6, 3.4, 60)])
    if kind == "ball":
        turn = 2 * math.pi * t
        return np.array([1 + 6 * a, .8 + 3 * b]) + .15 * np.column_stack([np.cos(turn), np.sin(turn)])
    if kind == "wave":
        return np.column_stack([8 * t, 2 + a * np.sin(3 * 8 * t + 4 * b)])
    return np.concatenate([np.column_stack([1 + (1 + 3 * a) * t, y * (1 + b * t)]) for y in np.linspace(0, .8, 60)])  # an area


def thing(kind, ax, a, b):
    if kind == "bar":
        return P.VGroup(ax.plot_bars({3: 3.6 * a}, width=.8)[3])
    if kind == "ball":
        return P.Dot(ax.c2p(1 + 6 * a, .8 + 3 * b), radius=.15)
    if kind == "wave":
        return ax.plot(lambda x: 2 + a * X.sin(3 * x + 4 * b))
    top = ax.plot(lambda x: .8 * (1 + b * (x - 1) / (1 + 3 * a)))
    return ax.get_area(top, x_range=(1, 2 + 3 * a))


@pytest.mark.parametrize("seed", [0, 1, 2, 3, 7, 11, 18, 27, 36, 39])
def test_a_label_found_clear_is_clear_in_every_frame(seed, tmp_path, pld_ir):  # noqa: F811
    """Random curves, a label asked for anywhere on each, and bars, balls, waves and areas that start
    small or aside and move over them: against every frame of the film."""
    rng = np.random.default_rng(seed)
    kinds = [k for k in ("bar", "ball", "wave", "area") if rng.random() < .4] or ["bar"]
    for _ in range(40):  # what is asked for has no clear place in many of them
        ax = axes()
        a, b, u = (P.ValueTracker(v, key=k) for k, v in (("a", .05), ("b", float(rng.uniform(0, 1))), ("u", 0.)))
        shapes = {}
        for k in range(int(rng.integers(1, 3))):
            p = rng.uniform((.8, .1, .4, 0), (4.2, .8, 1.6, 6))
            shapes[k] = (lambda x, M=X, p=p: p[0] + p[1] * M.sin(p[2] * x + p[3]))
        curves = {k: ax.plot(f, x_range=(0, 8 * u.value) if rng.random() < .6 else (0, 8), key=f"c{k}")
                  for k, f in shapes.items()}
        moving = [thing(kind, ax, a.value, b.value) for kind in kinds]
        s = P.Scene(fps=20)
        s.add(ax, a, b, u, *moving, *curves.values())
        try:
            names = P.CurveLabels({curves[k]: tag(k) for k in curves}, within=ax, clear_of=moving,
                                  at={curves[k]: float(rng.uniform(.1, .7)) for k in curves})
            s.add(names, *(d for k in curves for d in corners(names[curves[k]])))
            s.play(u.animate.set_value(1.), a.animate(rate_func=P.there_and_back).set_value(float(rng.uniform(.5, 1))))
            s.play(b.animate.set_value(float(rng.uniform(0, 1))), a.animate.set_value(float(rng.uniform(.2, 1))))
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", AreaFitWarning)
                s.to_wire()
            break
        except ValueError as e:
            assert "no clear place" in str(e)
    else:
        pytest.fail("no place in any")
    ev = _run(s, tmp_path, pld_ir)
    low, high = np.array(ax.c2p(0, 0)[:2]), np.array(ax.c2p(1, 1)[:2])
    unit = high - low
    text = [(m.get_corner(P.DL)[:2], m.get_corner(P.UR)[:2]) for axis in ax.axes for m in axis.numbers]
    t = np.linspace(0, 8, 2000)
    lines = np.concatenate([np.column_stack([t, 0 * t]), np.column_stack([0 * t, t * 5 / 8]),
                            *(np.column_stack([t, f(t, np)]) for f in shapes.values())])
    for frame in range(len(ev.frames)):
        values = [ev.prop(k, "value", frame)[0] for k in "ab"]
        drawn = low + unit * np.concatenate([lines, *(outlines(kind, values) for kind in kinds)])
        at = boxes(ev, [f"l{k}" for k in curves], frame)
        for k, (middle, size) in at.items():
            assert far(middle, size, drawn) > .02, (frame, k, kinds, values)
            for lo, hi in [*text, *((m - e / 2, m + e / 2) for j, (m, e) in at.items() if j != k)]:
                assert np.any(np.abs(middle - (lo + hi) / 2) > (size + hi - lo) / 2), (frame, k)


def test_axes_that_cross_in_the_middle_of_their_area_are_not_turned():
    ax = P.Axes(x_range=(-np.pi, np.pi), y_range=(-1.2, 1.2), within=P.Area(-5, -3, 5, 3))
    sine, cosine = ax.plot(np.sin), ax.plot(np.cos)
    names = P.CurveLabels({sine: P.MathTex(r"\sin x"), cosine: P.MathTex(r"\cos x")}, within=ax, at="crest")
    assert abs(names[cosine].get_center()[0] - ax.c2p(0, 0)[0]) < abs(names[cosine].get_center()[0] - ax.c2p(np.pi / 2, 0)[0])
    with pytest.raises(ValueError, match="turned or sheared"):
        P.VGroup(ax, sine, cosine).rotate(.2)
        P.CurveLabels({sine: P.MathTex(r"\sin x")}, within=ax)
