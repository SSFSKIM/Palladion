"""`set_opacity` is the opacity of what an object draws: it gives no fill to one made without, whatever
way it is written, and what it hides comes back as it was made."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


def ring(**more):
    return P.Circle(radius=.5, key="ring", **more)


def disc(**more):
    return P.Circle(radius=.5, fill_opacity=.8, key="disc", **more)


def paint(m):
    return round(float(m.get_fill_opacity()), 6), round(float(m.get_stroke_opacity()), 6)


def test_an_unfilled_shape_stays_unfilled_and_a_filled_one_comes_back():
    r, d = ring().set_opacity(.4), disc().set_opacity(.4)
    assert (paint(r), paint(d)) == ((0, .4), (.4, .4))
    r.set_opacity(0), d.set_opacity(0)
    assert paint(r) == paint(d) == (0, 0)
    assert paint(r.copy().set_opacity(1)) == (0, 1) and paint(d.copy().set_opacity(1)) == (1, 1)
    group = P.VGroup(r, d).set_opacity(.5)
    assert (paint(r), paint(d), paint(group)) == ((0, .5), (.5, .5), (.5, .5))
    r.set_opacity(0).set_fill(opacity=.3).set_opacity(.6)
    d.set_fill(opacity=0).set_opacity(.6)
    assert (paint(r), paint(d)) == ((.6, .6), (0, .6))  # as `set_fill` last said
    assert paint(ring().set_style(fill_opacity=.2).set_opacity(.7)) == (.7, .7)
    assert paint(disc().set_style(fill_opacity=0).set_opacity(.7)) == (0, .7)


def test_what_else_has_a_fill():
    assert paint(P.Dot().set_opacity(0).set_opacity(1)) == (1, 1)
    assert paint(disc().fade(1).set_opacity(1)) == (1, 1) and paint(ring().fade(1).set_opacity(1)) == (0, 1)
    hidden = disc().set_opacity(0)
    assert paint(ring().match_style(hidden).set_opacity(1)) == (1, 1)
    ax = P.Axes(x_range=(0, 2), y_range=(0, 2), tips=False)
    curve = ax.plot(lambda x: x)
    assert paint(curve.set_opacity(.4)) == (0, .4)
    for area in (ax.get_area(curve, opacity=0), ax.get_area(curve, x_range=(0, P.ValueTracker(1).value), opacity=0)):
        assert paint(area) == (0, 0) and paint(area.set_opacity(.5)) == (.5, .5)


def test_an_opacity_that_follows_a_value():
    v = P.ValueTracker(0)
    r, d = ring().set_opacity(v.value), disc().set_opacity(v.value)
    assert r.get_fill_opacity() == 0 and not isinstance(d.get_fill_opacity(), float)
    assert paint(r.set_opacity(1)) == (0, 1) and paint(d.set_opacity(1)) == (1, 1)


# -- on the timeline ---------------------------------------------------------------------------
def film(play, tmp_path, pld_ir):  # noqa: F811
    s = P.Scene(fps=10)
    r, d = ring(), disc()
    s.add(r, d)
    play(s, r, d)
    ev = _run(s, tmp_path, pld_ir)

    def at(frame, *keys):
        return [tuple(round(float(ev.prop(k, p, frame)[0]), 4) for p in ("fill_opacity", "stroke_opacity"))
                for k in keys or ("ring", "disc")]

    return ev, at, len(ev.frames) - 1


def hide(s, r, d):
    s.play(P.VGroup(r, d).animate.set_opacity(0))
    s.play(P.VGroup(r, d).animate.set_opacity(1))


def one_play(s, r, d):
    s.play(P.Sequential(*(P.Parallel(r.animate.set_opacity(v), d.animate.set_opacity(v)) for v in (0, 1))))


def declared(s, r, d):
    s.timeline = P.Sequential(*(P.Parallel(r.animate.set_opacity(v), d.animate.set_opacity(v)) for v in (0, 1)))


@pytest.mark.parametrize("play", [hide, one_play, declared])
def test_what_an_animation_hides_it_shows_again(play, tmp_path, pld_ir):  # noqa: F811
    _, at, last = film(play, tmp_path, pld_ir)
    assert at(5) == [(0, .5), (pytest.approx(.4, abs=.02), pytest.approx(.5, abs=.02))]
    assert at(10) == [(0, 0), (0, 0)] and at(last) == [(0, 1), (1, 1)]


def test_a_fill_given_or_taken_on_the_way(tmp_path, pld_ir):  # noqa: F811
    def play(s, r, d):
        s.play(r.animate.set_fill(P.RED, opacity=.5), d.animate.set_fill(opacity=0))
        for v in (0, 1):
            s.play(r.animate.set_opacity(v), d.animate.set_opacity(v))
            assert (paint(r), paint(d)) == ((v, v), (0, v))
        s.play(r.animate.set_fill(opacity=0).set_opacity(.6), d.animate.set_fill(opacity=.2).set_opacity(.6))
        assert (paint(r), paint(d)) == ((0, .6), (.6, .6))

    _, at, last = film(play, tmp_path, pld_ir)
    assert at(last) == [(0, .6), (.6, .6)]


def test_a_copy_of_what_a_play_has_hidden(tmp_path, pld_ir):  # noqa: F811
    copies = []

    def play(s, r, d):
        s.play(r.animate.set_opacity(0), d.animate.set_opacity(0))
        copies.extend(m.copy() for m in (r, d))
        for k, c in zip("ab", copies):
            c.node.key = k
            c.set_opacity(.5)
        s.play(*map(P.FadeIn, copies))
        s.play(*(c.animate.set_opacity(1) for c in copies))

    _, at, last = film(play, tmp_path, pld_ir)
    assert at(last, "a", "b") == [(0, 1), (1, 1)]


def test_a_shape_morphed_into_one_with_a_fill_or_without(tmp_path, pld_ir):  # noqa: F811
    def play(s, r, d):
        s.play(P.Transform(r, P.Square(fill_opacity=1).shift(2 * P.UP)), P.Transform(d, P.Square().shift(2 * P.DOWN)))
        s.play(r.animate.set_opacity(0), d.animate.set_opacity(0))
        s.play(r.animate.set_opacity(.5), d.animate.set_opacity(.5))

    ev, _, last = film(play, tmp_path, pld_ir)
    drawn = [n["properties"] for n in ev.frames[last].values() if n["visible"] and n["geometry"]["kind"] != "None"]
    assert sorted(tuple(float.fromhex(n[p][0]) for p in ("fill_opacity", "stroke_opacity")) for n in drawn) == [
        (0, .5), (.5, .5)]


def test_an_updater(tmp_path, pld_ir):  # noqa: F811
    v = P.ValueTracker(1)

    def play(s, r, d):
        s.add(v)
        for m in (r, d):
            m.add_updater(lambda m: m.set_opacity(v.get_value()))
        s.play(v.animate(rate_func=P.linear).set_value(0))
        s.play(v.animate(rate_func=P.linear).set_value(.5))

    _, at, last = film(play, tmp_path, pld_ir)
    assert at(10) == [(0, 0), (0, 0)] and at(last) == [(0, .5), (.5, .5)]


def test_an_updater_that_steps():
    from palladion.animation import bake

    def written(m):
        got = bake.Builder(bake._Working(None)).call(m, [(lambda m, dt: m.set_opacity(0).set_opacity(.5), .1)], 0)
        return {name: tuple(v) for (_, name), (_, v, *_) in got.items() if name.endswith("opacity")}

    assert written(ring()) == {"stroke_opacity": (.5,)}
    assert written(disc()) == {"fill_opacity": (.5,), "stroke_opacity": (.5,)}


def test_a_line_written_before_the_one_that_fills_it_is_refused():
    s = P.Scene(fps=10)
    r = ring()
    dim, fill = r.animate.set_opacity(.4), r.animate.set_fill(opacity=1)
    s.add(r)
    s.timeline = P.Sequential(fill, dim)
    with pytest.raises(NotImplementedError, match="written while it had no fill, and it has one, of opacity 1, when this plays"):
        s.to_wire()


def test_the_opacity_of_a_group_is_that_of_what_it_draws():
    label = P.VGroup(ring(), P.Line(), P.Dot())
    label.set_opacity(.3)
    np.testing.assert_allclose([paint(m) for m in label], [(0, .3), (0, .3), (.3, .3)])
