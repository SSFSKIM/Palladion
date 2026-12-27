"""Labels of marked points (`CurveLabels`) in built films: beside their dots and off every curve, whatever the data."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.fitting import AreaFitWarning
from palladion.layout.beside import CLOSER, FAR
from palladion.layout.tests.test_beside import BUFF, far
from palladion.layout.tests.test_curve_labels import axes, boxes, corners, points, scene_of, tag
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def middle(ax, f, low=-3, high=3):
    """Points of a plot of `f` on `plane()`."""
    return points(ax, f, low, high)


def plane(**more):
    return axes(x=(-3, 3), y=(-4, 4), **more)


def word(text):
    return P.Text(text, font_size=28, key=text)


CASES = {  # a curve, and where it is flat
    "a cubic": (lambda x: x**3 / 3 - x, (-1, 1)),
    "another": (lambda x: x**4 / 4 - 1.5 * x**2 + .3 * x, (-1.779, .1007, 1.6785)),
    "one": (lambda x: 1.5 - .5 * (x - 1)**2, (1,)),
}


@pytest.mark.parametrize("case", CASES)
@pytest.mark.parametrize("named", [True, False], ids=["curve named", "curve not named"])
def test_marked_points_are_named_beside_themselves_off_every_curve(case, named, tmp_path, pld_ir):  # noqa: F811
    f, flat = CASES[case]
    ax = plane()
    curve, line = ax.plot(f), ax.plot(lambda x: x / 2)
    dots = {f"flat{k}": P.Dot(ax.c2p(c, f(c))) for k, c in enumerate(flat)}
    names = P.CurveLabels({dot: word(k) for k, dot in dots.items()} | ({curve: word("f")} if named else {}), within=ax)
    s = scene_of(ax, curve, line, *dots.values(), names, *(d for dot in dots.values() for d in corners(names[dot])))
    s.play(P.VGroup(ax, curve, line, *dots.values(), names).animate.shift(.1 * P.RIGHT))
    ev = _run(s, tmp_path, pld_ir)
    placed = boxes(ev, dots, 0)
    drawn = [middle(ax, f), middle(ax, lambda x: x / 2), middle(ax, lambda x: 0 * x),
             np.array([ax.c2p(0, y)[:2] for y in np.linspace(-4, 4, 400)])]
    for (k, (at, size)), c in zip(placed.items(), flat):
        gaps = {j: far(at, size, np.array([ax.c2p(d, f(d))[:2]])) for j, d in enumerate(flat)}
        own = gaps.pop(int(k[-1]))
        assert .1 < own < .4 and all(gap > own for gap in gaps.values()), (k, own, gaps)
        assert min(far(at, size, line) for line in drawn) > .05, k
    last = boxes(ev, dots, len(ev.frames) - 1)
    for k in dots:
        np.testing.assert_allclose(last[k][0], placed[k][0] + (.1, 0), atol=1e-5)


def test_a_point_is_a_dot_or_a_place():
    ax = plane()
    at = ax.c2p(1, 2)
    first, second, third = names = P.CurveLabels([(at, word("a")), ((-2., 1.), word("b")), (P.Dot((2, 0, 0)), word("c"))], ax)
    assert names[(-2., 1.)] is second and names[at] is first
    assert np.hypot(*(first.get_center() - at)[:2]) < .5 and np.hypot(*(second.get_center() - (-2, 1, 0))[:2]) < .52


def test_the_side_of_a_point_is_said_as_that_of_a_curve():
    ax = plane()
    dots = [P.Dot(ax.c2p(x, 2)) for x in (-2, 1.5)]
    names = P.CurveLabels({dots[0]: word("low"), dots[1]: word("up")}, within=ax, side={dots[0]: P.DOWN})
    assert names[dots[0]].get_top()[1] < dots[0].get_bottom()[1] and names[dots[1]].get_bottom()[1] > dots[1].get_top()[1]
    c = ax.plot(lambda x: x / 3)
    P.CurveLabels({c: word("c"), dots[0]: word("low")}, within=ax, at="start")  # said of the curve
    for at in ("start", {dots[0]: .5}):
        with pytest.raises(ValueError, match="is a place along a curve, and the point of the label 'low' is one: side="):
            P.CurveLabels({dots[0]: word("low")}, within=ax, at=at)


def test_a_point_in_a_crowd_is_refused_with_what_is_in_the_way():
    ax = plane()
    curves = [ax.plot(lambda x, k=k: k * x, key=f"c{k}") for k in (-2, -1, -.4, .4, 1, 2)]
    dot = P.Dot(ax.c2p(0, 0), key="O")
    with pytest.raises(ValueError, match=r"no clear place for the label 'where they all meet' beside the point 'O': in its way "
                                         r"are .*the plot 'c.*a line to its point, P.LabelColumn"):
        P.CurveLabels({dot: word("where they all meet")}, within=ax)
    # In an area the plots are not known: the author says what to keep off.
    P.CurveLabels({dot: word("where they all meet")}, within=P.Area(-5, -3, 5, 3), clear_of=curves[:1])


def test_a_point_on_a_curve_that_a_value_draws():
    ax, u = plane(), P.ValueTracker(-3.)
    curve = ax.plot(CASES["one"][0], x_range=(-3, u.value))
    top = P.Dot(ax.c2p(1, 1.5))
    names = P.CurveLabels({top: word("top")}, within=ax)
    s = scene_of(ax, u, curve, top, names)
    s.play(u.animate.set_value(3.))
    s.to_wire()
    (at,), scale = names._plan._asked[1]
    assert scale == 1 and at[1] > ax.c2p(1, 1.5)[1] and abs(at[0] - ax.c2p(1, 0)[0]) < .3


@pytest.mark.parametrize("shown", [True, False])
def test_a_plot_made_after_the_labels_may_not_run_through_them(shown):
    ax = plane()
    dot = P.Dot(ax.c2p(1, 1))
    names = P.CurveLabels({dot: word("here")}, within=ax)
    x, y = ax.p2c(names[dot].get_center())[:2]
    helper = ax.plot(lambda t: y + t - x, key="late")
    s = scene_of(ax, dot, names, *([helper] if shown else []))
    if not shown:
        s.to_wire()
        return
    with pytest.raises(ValueError, match="the plot 'late' was drawn after the labels were made.*'here'.*labels last"):
        s.to_wire()


PLAYS = {  # what is played between the label's place being taken and the new plot
    "faded out": (lambda s, names, plot: [s.play(P.FadeOut(names)), s.play(P.Create(plot))], True),
    "in one play": (lambda s, names, plot: s.play(P.FadeOut(names), P.Create(plot)), False),
    "the plot goes first": (lambda s, names, plot: [s.play(P.FadeOut(plot)), s.play(P.FadeIn(names))], True),
    "and comes back": (lambda s, names, plot: [s.play(P.FadeOut(names)), s.play(P.Create(plot)), s.play(P.FadeIn(names))], False),
    "in a succession": (lambda s, names, plot: s.play(P.Succession(P.FadeOut(names), P.Create(plot), P.FadeIn(names))), False),
    "a part stays": (lambda s, names, plot: [s.play(P.FadeOut(names[0][0])), s.play(P.Create(plot))], False),
}


@pytest.mark.parametrize("play", PLAYS)
def test_a_plot_made_after_the_labels_where_one_was(play):
    how, fine = PLAYS[play]
    ax = plane()
    dot = P.Dot(ax.c2p(1, 1))
    label = P.VGroup(P.Dot(), word("here")).arrange() if play == "a part stays" else word("here")
    names = P.CurveLabels({dot: label}, within=ax)
    x, y = ax.p2c(names[dot].get_center())[:2]
    late = ax.plot(lambda t: y + t - x, key="late")
    s = scene_of(ax, dot, *([late] if play == "the plot goes first" else [names]))
    how(s, names, late)
    if fine:
        s.to_wire()
        return
    with pytest.raises(ValueError, match="the plot 'late' was drawn after the labels were made.*labels last"):
        s.to_wire()


FILMS = {
    "twice": lambda s, a, b: [s.play(P.FadeIn(a)), s.play(P.FadeOut(a)), s.wait(.2), s.play(P.FadeIn(a)), s.play(P.FadeOut(a))],
    "becomes": lambda s, a, b: [s.play(P.Write(a)), s.play(P.ReplacementTransform(a, b)), s.play(P.FadeOut(b))],
    "like": lambda s, a, b: [s.play(P.Write(a)), s.play(P.Transform(a, b)), s.play(P.FadeOut(a)), s.wait(.2)],
    "matching": lambda s, a, b: [s.play(P.FadeIn(b)), s.play(P.TransformMatchingShapes(b, a)), s.play(P.FadeOut(a)), s.wait(.2)],
    "lagged": lambda s, a, b: [s.play(P.LaggedStart(P.FadeIn(b), P.FadeIn(a), lag_ratio=.5)),
                               s.play(P.LaggedStart(P.FadeOut(a), P.FadeOut(b), lag_ratio=.5)), s.wait(.2)],
    "succession": lambda s, a, b: [s.play(P.Succession(P.FadeIn(a), P.FadeOut(a), P.FadeIn(b), P.FadeIn(a))), s.play(P.FadeOut(a, b))],
    "group": lambda s, a, b: [s.play(P.Create(P.VGroup(a, b))), s.play(P.Uncreate(b)), s.play(P.Indicate(a)), s.play(P.FadeOut(a))],
    "letters": lambda s, a, b: [s.play(P.FadeIn(a)), s.play(P.FadeOut(a)), s.wait(.2), s.play(P.FadeIn(a[0])), s.play(P.FadeOut(a[0]))],
    "at once": lambda s, a, b: [s.wait(.2), s.play(P.Add(a)), s.wait(.3), s.play(P.FadeOut(a, run_time=0)), s.play(P.FadeIn(b)),
                                s.play(P.Add(a)), s.wait(.2)],
    "nested": lambda s, a, b: [s.play(P.AnimationGroup(P.Succession(P.FadeIn(a), P.FadeOut(a)), P.FadeIn(b, run_time=3))), s.wait(.2)],
    "never off": lambda s, a, b: [s.play(P.FadeIn(a)), s.play(a.animate.set_opacity(.5)), s.play(P.FadeIn(b))],
}


@pytest.mark.parametrize("film", FILMS)
def test_the_frames_a_thing_shows_in(film, tmp_path, pld_ir, monkeypatch):  # noqa: F811
    """At no frame is a thing drawn that `_on_screen` says is not: what a label need not be clear of. And it says
    so of a good part of what is not drawn."""
    from palladion.layout import curve_labels
    from palladion.timeline.compile import Compiler

    a, b = P.Text("abc", key="a") if film == "letters" else P.Square(key="a"), P.Circle(key="b")
    s, said = P.Scene(fps=10), {}
    FILMS[film](s, a, b)
    settle = Compiler._settle_forms
    monkeypatch.setattr(Compiler, "_settle_forms", lambda c: (
        said.update((m.key, curve_labels._on_screen(c, m)) for m in (a, b)), settle(c)))
    ev = _run(s, tmp_path, pld_ir)
    for key, spans in said.items():
        shown = [key in ev.ids and ev.visible(key, f) for f in range(len(ev.frames))]
        maybe = [any(a <= f < b for a, b in spans) for f in range(len(ev.frames))]
        assert not any(drawn and not may for drawn, may in zip(shown, maybe)), (key, spans)
        assert not any(shown) or sum(maybe) <= sum(shown) + 21, (key, spans)


def test_a_plot_that_becomes_another_and_one_that_leaves():
    def drawn():
        ax = plane()
        g, h = ax.plot(lambda x: x / 2, key="g"), ax.plot(lambda x: x, key="h")
        dot = P.Dot(ax.c2p(0, 0))
        return g, h, scene_of(ax, g, dot, P.CurveLabels({dot: tag(1)}, within=ax))

    g, h, s = drawn()
    s.play(P.ReplacementTransform(g, h))
    s.to_wire()
    g, h, s = drawn()
    s.play(g.animate.shift(P.UP))
    with pytest.raises(ValueError, match="moves the plot 'g', and the label 'k=1' would stay"):
        s.to_wire()


def test_a_point_that_moves_away_from_its_name_is_refused():
    ax, x = plane(), P.ValueTracker(-2.)
    f = CASES["a cubic"][0]
    curve = ax.plot(f)
    dot = P.Dot(ax.c2p(1, f(1)))
    names = P.CurveLabels({dot: word("low")}, within=ax)
    s = scene_of(ax, curve, dot, names)
    s.play(dot.animate.shift(P.UP))
    with pytest.raises(ValueError, match="moves the point of the label 'low'.*would stay"):
        s.to_wire()


@pytest.mark.parametrize("seed", [*range(6), 13])
def test_points_of_random_curves(seed):
    """Crossings and heights of random curves: named clear of everything or refused."""
    rng, found = np.random.default_rng(seed), 0
    farthest = P.Dot().width / 2 + (CLOSER[-1][0] + FAR[-1]) * BUFF + .01
    for _ in range(12):
        ax = plane()
        a, b = (np.poly1d(rng.uniform(-1, 1, 4) * (.12, .3, 1, 1.5)) for _ in range(2))
        curves = [ax.plot(p) for p in (a, b)]
        meet = [float(r.real) for r in (a - b).roots if abs(r.imag) < 1e-9 and -2.8 < r.real < 2.8 and abs(a(r.real)) < 3.8]
        if not meet:
            continue
        dots = {P.Dot(ax.c2p(x, a(x))): x for x in meet}
        try:
            with warnings.catch_warnings():
                warnings.simplefilter("ignore", AreaFitWarning)
                names = P.CurveLabels({dot: word(f"at {k}") for k, dot in enumerate(dots)}, within=ax)
        except ValueError as e:
            assert "no clear place" in str(e)
            continue
        found += 1
        lines = [middle(ax, a), middle(ax, b)]
        for dot, x in dots.items():
            label = names[dot]
            at, size = np.array(label.get_center()[:2]), np.array([label.width, label.height])
            assert far(at, size, np.array([dot.get_center()[:2]])) < farthest
            assert min(far(at, size, line) for line in lines) > .03
        del curves
    assert found >= 4
