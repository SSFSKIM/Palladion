"""`set_opacity` as in Manim, but for a plain shape or curve without a fill, which it leaves without one:
whatever way it is written, and whatever came before it. What it hides, it shows again."""

from __future__ import annotations

import re
import warnings
from collections import Counter
from fractions import Fraction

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


def test_set_says_it_too_of_every_object():
    many = P.Copies(P.Dot(), P.Rows(place=[(0, 0, 0), (1, 0, 0)])), P.Flow(P.Dot(), along=P.Line(), count=3)
    for m in (ring(), P.VGroup(ring(), disc()), P.Layer(disc()), P.Text("ab"), P.Sphere(), *many):
        s = P.Scene()
        s.add(m.set(opacity=.5))
        assert m.get_opacity() == .5
        s.play(m.animate.set(opacity=.2))
        assert m.get_opacity() == pytest.approx(.2)
        s.to_wire()

    class Lamp(P.VGroup):
        opacity = 3  # a word of its own

    lamp = Lamp(disc()).set(opacity=2)
    assert lamp.opacity == 2 and paint(lamp[0]) == paint(disc())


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


@pytest.mark.parametrize("show", [P.ShowIncreasingSubsets, P.Blink])
def test_an_animation_written_before_the_line_that_fills_what_it_shows_is_refused(show):
    s = P.Scene(fps=10)
    g = P.VGroup(ring())
    s.add(g)
    shown, fill = show(g), g.animate.set_fill(opacity=1)
    s.timeline = P.Sequential(fill, shown)
    with pytest.raises(NotImplementedError, match=f"{show.__name__} of .*written while it had no fill"):
        s.to_wire()


def test_a_step_goes_by_what_it_has_said_of_the_fill_itself():
    from palladion.animation import bake

    def written(fn):
        got = bake.Builder(bake._Working(None)).call(ring(), [(fn, .1)], 0)
        return {name: tuple(v) for (_, name), (_, v, *_) in got.items() if name == "fill_opacity"}

    assert written(lambda m, dt: m.set_fill(opacity=.5).set_opacity(0).set_opacity(.4)) == {"fill_opacity": (.4,)}
    assert written(lambda m, dt: m.set_fill(opacity=.5).set_fill(opacity=0).set_opacity(.4)) == {"fill_opacity": (0,)}


# -- on an object with an updater ------------------------------------------------------------------
class Followed:
    """A scene of a ring, a disc and trackers `v` and `w` (at 1); `dims` follows `v` by `set_opacity`, `fills`
    follows `w` by `set_fill`."""

    def __init__(self, *play):
        self.s, self.r, self.d = P.Scene(fps=10), ring(), disc()
        self.v, self.w = v, w = P.ValueTracker(1), P.ValueTracker(1)
        self.s.add(self.r, self.d, self.v, self.w)
        self.dims = lambda m: m.set_opacity(v.get_value())
        self.fills = lambda m: m.set_fill(opacity=w.get_value())
        for x in play:
            self.s.play(x(self))

    def last(self, tmp_path, pld_ir, key="ring", at=-1):  # noqa: F811
        ev = _run(self.s, tmp_path, pld_ir)
        return tuple(round(float(ev.prop(key, p, range(len(ev.frames))[at])[0]), 4) for p in ("fill_opacity", "stroke_opacity"))


def to(tracker, x):
    return lambda f: getattr(f, tracker).animate.set_value(x)


def on(what, who="r"):
    return lambda f: P.AddUpdater(getattr(f, who), getattr(f, what))


def off(what, who="r"):
    return lambda f: P.RemoveUpdater(getattr(f, who), getattr(f, what))


FILLS = {"set_fill": lambda f: f.r.animate.set_fill(P.BLUE, 1), "Transform": lambda f: P.Transform(f.r, P.Square(fill_opacity=1)),
         "Transform to a text": lambda f: P.Transform(f.r, P.Text("a")),
         "ReplacementTransform": lambda f: P.ReplacementTransform(f.r, P.Square(fill_opacity=1))}


@pytest.mark.parametrize("fill", FILLS.values(), ids=list(FILLS))
@pytest.mark.parametrize("end", [off("dims"), lambda f: P.ClearUpdaters(f.r), lambda f: P.SuspendUpdating(f.r)],
                         ids=["removed", "cleared", "suspended"])
def test_what_fills_it_once_its_updater_is_gone(end, fill, tmp_path, pld_ir):  # noqa: F811
    ev = _run(Followed(on("dims"), to("v", .3), end, fill).s, tmp_path, pld_ir)
    assert drawn(ev, 10) == Counter({(0, .3): 1, (.8, 1): 1}) and any(fill == 1 for fill, _ in drawn(ev))


@pytest.mark.parametrize("handle", [False, True], ids=["", "first on the handle"])
@pytest.mark.parametrize("end, again", [(off("dims"), on("dims")), (lambda f: P.ClearUpdaters(f.r), on("dims")),
                                        (lambda f: P.SuspendUpdating(f.r), lambda f: P.ResumeUpdating(f.r))],
                         ids=["removed", "cleared", "suspended"])
def test_an_updater_in_force_again_after_the_fill(end, again, handle, tmp_path, pld_ir):  # noqa: F811
    f = Followed()
    if handle:
        f.r.add_updater(f.dims)
    for x in ([] if handle else [on("dims")]) + [to("v", .3), end, FILLS["set_fill"], again, to("v", .6)]:
        f.s.play(x(f))
    assert f.last(tmp_path, pld_ir, at=10) == (0, .3)
    (tmp_path / "end").mkdir()
    assert f.last(tmp_path / "end", pld_ir) == (.6, .6)


@pytest.mark.parametrize("fill", FILLS.values(), ids=list(FILLS))
def test_what_fills_it_while_its_updater_runs_is_refused_and_the_way_out(fill, tmp_path, pld_ir):  # noqa: F811
    if fill is not FILLS["set_fill"]:  # a morph of what an updater writes has refusals of its own
        with pytest.raises((NotImplementedError, P.ir.diagnostics.DiagnosticError)):
            Followed(on("dims"), to("v", .5), fill, to("v", .2)).s.to_wire()
        return
    with pytest.raises(P.ir.diagnostics.DiagnosticError, match="has no fill when the updater starts, and .* fills it") as e:
        Followed(on("dims"), to("v", .5), fill, to("v", .2)).s.to_wire()
    assert e.value.code == "MANIM_FORM_UNSUPPORTED" and e.value.file == __file__
    f = Followed(on("dims"), to("v", .5), off("dims"), fill, on("dims"), to("v", .2))
    assert f.last(tmp_path, pld_ir) == (.2, .2)


def test_a_play_that_takes_the_fill_while_its_updater_runs_is_refused_and_the_way_out(tmp_path, pld_ir):  # noqa: F811
    def take(f):
        return f.d.animate.set_fill(opacity=0)

    with pytest.raises(P.ir.diagnostics.DiagnosticError, match="has a fill when the updater starts, and .* takes its fill"):
        Followed(on("dims", "d"), take, to("v", .2)).s.to_wire()
    f = Followed(on("dims", "d"), off("dims", "d"), take, on("dims", "d"), to("v", .2))
    assert f.last(tmp_path, pld_ir, "disc") == (0, .2)


def test_a_fill_that_a_first_updater_wrote_goes_with_the_second(tmp_path, pld_ir):  # noqa: F811
    f = Followed(on("fills"), to("w", .8), off("fills"), on("dims"), to("v", 0))
    assert f.last(tmp_path, pld_ir) == (0, 0)
    for name, more, want in (("shown", [to("v", .5)], (.5, .5)), ("hidden", [], (0, 0))):
        (tmp_path / name).mkdir()
        f = Followed(on("fills"), to("w", 0), off("fills"), on("dims"), to("v", 0), *more)
        assert f.last(tmp_path / name, pld_ir) == want  # filled and hidden, not made bare


def test_updaters_that_run_together(tmp_path, pld_ir):  # noqa: F811
    """`set_fill` writes the fill at each frame, and `set_opacity` after it writes over it, as in Manim."""
    for name, order, want in (("over", ("fills", "dims"), (.3, .3)), ("under", ("dims", "fills"), (.8, .3))):
        (tmp_path / name).mkdir()
        f = Followed(*map(on, order), to("v", .3), to("w", .8))
        assert f.last(tmp_path / name, pld_ir) == want


def test_a_fill_an_updater_gives_after_the_play(tmp_path, pld_ir):  # noqa: F811
    f = Followed(lambda f: f.r.animate.set_opacity(.5), on("fills"), to("w", .7))
    assert f.last(tmp_path, pld_ir, at=5)[0] == 0
    (tmp_path / "after").mkdir()
    assert f.last(tmp_path / "after", pld_ir) == (.7, .5)
    f = Followed()
    r, w = f.r, f.w
    f.s.timeline = P.Sequential(r.animate.set_opacity(.5), P.AddUpdater(r, f.fills), w.animate.set_value(.7))
    (tmp_path / "declared").mkdir()
    assert f.last(tmp_path / "declared", pld_ir) == (.7, .5)


def test_a_fill_an_updater_has_given_before_the_play(tmp_path, pld_ir):  # noqa: F811
    """`set_opacity` was written for a shape without a fill, so it would leave the one an updater gave."""
    before = on("fills"), to("w", .6), off("fills")
    for chain in (lambda f: f.r.animate.set_opacity(.3), lambda f: P.VGroup(f.r, f.d).animate.set_opacity(.3),
                  lambda f: P.AnimationGroup(f.r.animate.set_opacity(.3))):
        with pytest.raises(NotImplementedError, match="made without a fill, would leave the one that the updater at "
                                                      r"test_set_opacity.py:\d+ has given it") as e:
            Followed(*before, chain).s.to_wire()
        assert "`.animate.set_stroke(opacity=...).set_fill(opacity=...)`" in str(e.value)
    ways = {"both": (lambda f: f.r.animate.set_stroke(opacity=.3).set_fill(opacity=.3), (.3, .3)),
            "left": (lambda f: f.r.animate.set_stroke(opacity=.3), (.6, .3)),
            "bare": (lambda f: f.r.animate.set_fill(opacity=0).set_opacity(.3), (0, .3))}
    for name, (way, want) in ways.items():
        (tmp_path / name).mkdir()
        f = Followed(*before, way)
        assert f.last(tmp_path / name, pld_ir) == want
    (tmp_path / "said since").mkdir()
    f = Followed(*before, lambda f: f.r.animate.set_fill(opacity=1), lambda f: f.r.animate.set_opacity(.3))
    assert f.last(tmp_path / "said since", pld_ir) == (.3, .3)


def test_an_animation_that_shows_by_opacity_after_an_updater_gave_a_fill(tmp_path, pld_ir):  # noqa: F811
    before = on("fills"), to("w", .6), off("fills")

    def show(f):
        return P.ShowIncreasingSubsets(P.VGroup(f.r, f.d))

    with pytest.raises(NotImplementedError, match=r"Say first what its fill is, on a line before this play"):
        Followed(*before, show).s.to_wire()
    f = Followed(*before, lambda f: f.r.animate(run_time=0).set_fill(opacity=.6), show)
    assert f.last(tmp_path, pld_ir) == (1, 1)


def test_a_play_under_an_updater_that_fills_all_through_it(tmp_path, pld_ir):  # noqa: F811
    f = Followed(on("fills"), to("w", .6), lambda f: f.r.animate.set_opacity(.3), to("w", .9))
    assert f.last(tmp_path, pld_ir) == (.9, .3)


# -- a paint that follows a value ---------------------------------------------------------------------
LIVE = {"opacity": (lambda v: P.Dot().set_opacity(v.value), lambda m: m.animate.set_opacity(.2), "the fill opacity and the stroke opacity"),
        "always": (lambda v: (d := P.Dot(), d.always.set_opacity(v.value))[0], lambda m: m.animate.set_opacity(.2),
                   "the fill opacity and the stroke opacity"),
        "fill": (lambda v: P.Square(fill_opacity=v.value), lambda m: m.animate.set_opacity(.2), "the fill opacity"),
        "colour": (lambda v: P.Dot(color=P.interpolate_color(P.RED, P.BLUE, v.value)), lambda m: P.FadeToColor(m, P.GREEN),
                   "the fill color"),
        "width": (lambda v: P.Square().set_stroke(width=5 * v.value), lambda m: m.animate.set_stroke(width=1), "the stroke width")}


def live(make, *plays):
    s, v = P.Scene(fps=10), P.ValueTracker(.8)
    m = make(v)
    s.add(v, P.VGroup(m, disc()))
    for play in plays:
        s.play(play(m))
    s.wait(.2)
    return s


@pytest.mark.parametrize("kind", LIVE)
def test_a_play_of_a_paint_that_follows_a_value_says_it_goes_back(kind):
    from palladion.timeline.compile import PaintComesBackWarning

    make, play, what = LIVE[kind]
    with pytest.warns(PaintComesBackWarning, match=f"{what}.* a value, and .* holds only while it plays.*set_value") as got:
        live(make, play).to_wire()
    line = play.__code__.co_firstlineno
    assert [(w.filename, line <= w.lineno <= line + 1) for w in got if w.category is PaintComesBackWarning] == [(__file__, True)]


def test_only_the_whole_film_says_that_a_paint_goes_back():
    """One frame's compile (`Scene.to_wire(at=...)`) leaves what only warns to the whole one, beside which it runs."""
    from palladion.timeline.compile import PaintComesBackWarning

    def said(**how) -> int:
        make, play, _ = LIVE["opacity"]
        s = live(make, play)
        with warnings.catch_warnings(record=True) as got:
            warnings.simplefilter("always")
            s.to_wire(**how)
        return sum(w.category is PaintComesBackWarning for w in got)

    assert [said(), said(last=True), said(at=0), said(at=Fraction(1, 2), last=True)] == [1, 1, 0, 0]


def test_a_change_of_no_time_to_a_paint_that_follows_a_value_says_it_never_shows():
    from palladion.timeline.compile import PaintComesBackWarning

    with pytest.warns(PaintComesBackWarning, match="takes no time, so what it sets never shows"):
        live(LIVE["opacity"][0], lambda m: m.animate(run_time=0).set_opacity(.2)).to_wire()


@pytest.mark.parametrize("make", [lambda v: disc().set_points_as_corners([(0, 0), (v.value, 0), (1, 1)]),
                                  lambda v: P.DoubleArrow().scale(v.value)], ids=["points", "an arrow's size"])
def test_a_play_that_bends_an_outline_that_follows_a_value_says_it_goes_back(make):
    from palladion.timeline.compile import PaintComesBackWarning

    for play in (lambda m: P.ApplyMatrix([[1, .3], [0, 1]], m), lambda m: P.PhaseFlow(lambda p: np.array([1 + p[0], p[1], 0]), m)):
        with pytest.warns(PaintComesBackWarning, match="the outline follows a value, and .* holds only while") as got:
            live(make, play).to_wire()
        assert sum(w.category is PaintComesBackWarning for w in got) == 1
    with warnings.catch_warnings():
        warnings.simplefilter("error", PaintComesBackWarning)
        live(make, P.ApplyWave).to_wire()


@pytest.mark.parametrize("play", [lambda m: m.animate(rate_func=P.there_and_back).set_opacity(.2), P.Indicate, P.FadeOut,
                                  lambda m: m.animate.shift(P.UP), lambda m: m.animate(suspend_mobject_updating=False).set_opacity(.2)],
                         ids=["there and back", "Indicate", "FadeOut", "a move", "the value wins"])
def test_a_play_that_ends_where_a_value_has_it_says_nothing(play):
    from palladion.timeline.compile import PaintComesBackWarning

    with warnings.catch_warnings():
        warnings.simplefilter("error", PaintComesBackWarning)
        live(LIVE["opacity"][0], play).to_wire()


def test_the_value_animated_in_place_of_the_paint_stays(tmp_path, pld_ir):  # noqa: F811
    s, v = P.Scene(fps=10), P.ValueTracker(.8)
    s.add(v, ring().set_stroke(opacity=v.value))
    s.play(v.animate.set_value(.2))
    s.wait(.2)
    assert frames(s, tmp_path, pld_ir)[-1] == Counter({(0, .2): 1})


def test_the_opacity_of_a_group_is_that_of_what_it_draws():
    label = P.VGroup(ring(), P.Line(), P.Dot())
    label.set_opacity(.3)
    np.testing.assert_allclose([paint(m) for m in label], [(0, .3), (0, .3), (.3, .3)])


# -- the rule, over the kinds of object and what came before ------------------------------------
# A kind is what goes on screen, what of it is given the opacity, and the rule: for each picture it is
# drawn by, whether that has a fill. Nothing here asks the SDK which is which.
def whole(make, *fills):
    return lambda: (lambda m: (m, m, fills))(make())


def part(make, of):
    return lambda: (lambda m: (m, of(m), (True,)))(make())


KINDS = {
    "ring": whole(ring, False), "disc": whole(disc, True), "dot": whole(P.Dot, True),
    "arrow": whole(lambda: P.Arrow(P.LEFT, P.RIGHT), False, True),
    "curve": whole(lambda: P.Axes(x_range=(0, 2), y_range=(0, 2), tips=False).plot(lambda x: x * x / 2), False),
    "text": whole(lambda: P.Text("ab"), True, True), "equation": whole(lambda: P.MathTex("a", "+", "b"), *[True] * 3),
    "glyph": part(lambda: P.Text("ab"), lambda t: t.chars[0]),
    "term": part(lambda: P.MathTex("a", "+", "b"), lambda eq: eq[0]),
    "group": whole(lambda: P.VGroup(ring(), disc(), P.Dot(), P.Text("a")), False, True, True, True),
    "table": whole(lambda: P.Table([["a", "b"], ["c", "d"]]), *[True] * 4, False, False),
}
BEFORE = {"nothing": lambda m: m, "hidden": lambda m: m.set_opacity(0), "faded": lambda m: m.fade(.5),
          "faded out": lambda m: m.fade(1)}


def drawn(ev, frame=-1) -> Counter:
    """The opacity of the fill and of the stroke of each picture on screen that has ink."""
    def held(n, prop) -> float:
        return round(float.fromhex(n["properties"][prop][0]) * float.fromhex(n["opacity"]), 4)

    on = [n for n in ev.frames[frame].values() if n["visible"] and n["geometry"]["kind"] != "None"]
    got = Counter((held(n, "fill_opacity"), held(n, "stroke_opacity")) for n in on)
    del got[0, 0]
    return got


def ruled(fills, v) -> Counter:
    return Counter((v if filled else 0, v) for filled in fills if v)


def dims_hides_and_shows(s, m, tmp_path, pld_ir):  # noqa: F811
    for v in (.3, 0, 1):
        s.play(m.animate(run_time=.2).set_opacity(v))
    ev = _run(s, tmp_path, pld_ir)
    return [(v, drawn(ev, at)) for v, at in ((.3, -5), (0, -3), (1, -1))]


@pytest.mark.parametrize("v", [.3, 1])
@pytest.mark.parametrize("copied", [False, True], ids=["", "copied"])
@pytest.mark.parametrize("before", BEFORE)
@pytest.mark.parametrize("kind", KINDS)
def test_at_rest(kind, before, copied, v, tmp_path, pld_ir):  # noqa: F811
    on, m, fills = KINDS[kind]()
    BEFORE[before](on)
    if copied:
        on = m = m.copy()
    m.set_opacity(v)
    s = P.Scene(fps=10)
    s.play(P.Add(on))
    s.wait(.1)
    got = drawn(_run(s, tmp_path, pld_ir))
    assert set(got) >= set(ruled(fills, v)) and (m is not on or set(got) == set(ruled(fills, v)))


@pytest.mark.parametrize("before", ["at rest", *BEFORE])
@pytest.mark.parametrize("kind", KINDS)
def test_as_an_animation(kind, before, tmp_path, pld_ir):  # noqa: F811
    on, m, fills = KINDS[kind]()
    s = P.Scene(fps=10)
    if before == "at rest":
        on.set_opacity(0)
    s.add(on)
    if before not in ("at rest", "nothing"):
        s.play(BEFORE[before](on.animate(run_time=.2)))
    for v, got in dims_hides_and_shows(s, m, tmp_path, pld_ir):
        assert set(got) >= set(ruled(fills, v)) and (m is not on or set(got) == set(ruled(fills, v))), v


@pytest.mark.parametrize("kind", KINDS)
def test_a_copy_of_what_a_play_hid(kind, tmp_path, pld_ir):  # noqa: F811
    on, m, fills = KINDS[kind]()
    s = P.Scene(fps=10)
    s.add(on)
    s.play(on.animate(run_time=.2).set_opacity(0))
    c = m.copy().set_opacity(.5)
    s.play(P.Add(c))
    for v, got in dims_hides_and_shows(s, c, tmp_path, pld_ir):
        assert set(got) == set(ruled(fills, v)), v


@pytest.mark.parametrize("source", ["its like", "its like, hidden", "ring", "disc", "text", "group"])
@pytest.mark.parametrize("kind", KINDS)
def test_transformed(kind, source, tmp_path, pld_ir):  # noqa: F811
    """What was transformed shows its target's look, so each of its pictures has a fill where the target's has."""
    m = KINDS[source if source in KINDS else kind]()[0]
    whole_target, target, fills = KINDS[kind]()
    s = P.Scene(fps=10)
    s.add(m)
    if "hidden" in source:
        whole_target.set_opacity(0)
    s.play(P.Transform(m, target, run_time=.2))
    try:
        after = dims_hides_and_shows(s, m, tmp_path, pld_ir)
    except NotImplementedError as e:
        if re.search("^Transform at .*(node opacities differ|has fewer members)", str(e)):
            pytest.skip("this Transform is refused by itself")
        raise
    for v, got in after:
        assert got == ruled(fills, v), v


# -- the lines around it ------------------------------------------------------------------------
def dots():
    return P.VGroup(*(P.Dot(i * P.RIGHT) for i in range(3)))


def frames(s, tmp_path, pld_ir):  # noqa: F811
    ev = _run(s, tmp_path, pld_ir)
    return [drawn(ev, f) for f in range(len(ev.frames))]


@pytest.mark.parametrize("line", [lambda m: m.set_fill(opacity=0), lambda m: m.set_fill(opacity=1)], ids=["taken", "given"])
@pytest.mark.parametrize("show", [P.ShowIncreasingSubsets, P.Blink])
def test_a_later_line_changes_nothing_before_it(show, line, tmp_path, pld_ir):  # noqa: F811
    """What an animation shows is settled where it is written."""
    def film(where, *after):
        s = P.Scene(fps=10)
        m = P.VGroup(ring(), disc(), P.Dot())
        s.add(m)
        s.play(show(m))
        for f in after:
            s.play(f(m.animate))
        (tmp_path / where).mkdir()
        return frames(s, tmp_path / where, pld_ir)

    alone, then = film("alone"), film("then", line)
    assert then[:len(alone) - 1] == alone[:-1] and len({tuple(sorted(f.items())) for f in alone}) > 1


def test_a_blink_of_what_was_transformed(tmp_path, pld_ir):  # noqa: F811
    s = P.Scene(fps=10)
    m = dots()
    s.add(m)
    s.play(P.Transform(m, dots().shift(P.UP)))
    s.play(P.Blink(m, hide_at_end=True))
    s.wait(.2)
    got = frames(s, tmp_path, pld_ir)
    assert got[12] == Counter({(1, 1): 3}) and got[-1] == Counter()


def test_a_group_whose_member_was_transformed(tmp_path, pld_ir):  # noqa: F811
    s = P.Scene(fps=10)
    m = P.VGroup(ring(), P.Dot(P.RIGHT))
    s.add(m)
    s.play(P.Transform(m[0], disc(), run_time=.2))
    for v, got in dims_hides_and_shows(s, m, tmp_path, pld_ir):
        assert got == ruled((True, True), v)


def test_what_is_said_of_a_fill_after_a_transform(tmp_path, pld_ir):  # noqa: F811
    s = P.Scene(fps=10)
    m = P.VGroup(P.Dot(), P.Dot(P.RIGHT))
    s.add(m)
    s.play(P.Transform(m, P.VGroup(ring(), P.Circle(radius=.2)), run_time=.2))
    s.play(m.animate(run_time=.2).set_fill(opacity=.5))
    for v, got in dims_hides_and_shows(s, m, tmp_path, pld_ir):
        assert got == ruled((True, True), v)


def test_a_transform_and_what_follows_it_in_one_play(tmp_path, pld_ir):  # noqa: F811
    s = P.Scene(fps=10)
    r, d = ring(), disc().shift(P.RIGHT)
    s.add(r, d)
    s.play(P.Sequential(P.Transform(r, P.Square(fill_opacity=1)), r.animate.set_opacity(.3)),
           P.Sequential(P.Transform(d, P.Square()), d.animate.set_opacity(.3)))
    assert frames(s, tmp_path, pld_ir)[-1] == Counter({(.3, .3): 1, (0, .3): 1})


@pytest.mark.parametrize("make", [ring, lambda: P.Axes(x_range=(0, 2), y_range=(0, 2), tips=False).plot(lambda x: x)],
                         ids=["ring", "curve"])
@pytest.mark.parametrize("one_chain", [False, True], ids=["", "one chain"])
def test_a_fade_gives_no_fill(make, one_chain, tmp_path, pld_ir):  # noqa: F811
    s = P.Scene(fps=10)
    m = make()
    s.add(m)
    if one_chain:
        s.play(m.animate.fade(.5).set_opacity(1))
    else:
        s.play(m.animate.fade(.5))
        s.play(m.animate.set_opacity(1))
    assert paint(m) == (0, 1) and frames(s, tmp_path, pld_ir)[-1] == Counter({(0, 1): 1})


def test_letters_of_a_hidden_text_come_one_after_another(tmp_path, pld_ir):  # noqa: F811
    s = P.Scene(fps=10)
    t = P.Text("abc").set_opacity(0)
    s.add(t)
    s.play(P.LaggedStart(*[c.animate.set_opacity(1) for c in t.chars], lag_ratio=.5))
    assert frames(s, tmp_path, pld_ir)[-1] == Counter({(1, 1): 3})


def test_a_term_taken_before_its_equation_is_hidden_and_one_that_follows_a_value(tmp_path, pld_ir):  # noqa: F811
    v = P.ValueTracker(0)
    eq = P.MathTex("a", "+", "b")
    a = eq[0]
    eq.set_opacity(0)
    a.set_opacity(1)
    eq[2].always.set_opacity(v.value)
    s = P.Scene(fps=10)
    s.add(eq, v)
    s.play(v.animate.set_value(.4))
    got = frames(s, tmp_path, pld_ir)
    assert got[0] == Counter({(1, 1): 1}) and got[-1] == Counter({(1, 1): 1, (.4, .4): 1})


def test_what_set_fill_hides_is_shown_again_where_nothing_else_draws_it(tmp_path, pld_ir):  # noqa: F811
    d, r = P.Dot().set_fill(opacity=0), disc().set_fill(opacity=0)
    assert paint(d.set_opacity(1)) == (1, 1) and paint(r.set_opacity(1)) == (0, 1)
    for hidden in (P.Dot(fill_opacity=0), P.Square(fill_opacity=0, stroke_width=0)):
        assert paint(hidden.set_opacity(.3)) == (.3, .3)
    assert paint(P.Dot().set_style(fill_opacity=0, stroke_width=3).set_opacity(1)) == (0, 1)
    assert paint(P.Dot().match_style(ring()).set_opacity(1)) == (0, 1)
    s = P.Scene(fps=10)
    m = dots()
    s.add(m)
    s.play(m.animate.set_fill(opacity=0))
    s.play(m.animate.set_opacity(1))
    assert frames(s, tmp_path, pld_ir)[-1] == Counter({(1, 1): 3})


def test_a_copy_in_the_play_that_fills_the_original(tmp_path, pld_ir):  # noqa: F811
    """A copy is what stands at its line, not what the line's other animations will leave."""
    s = P.Scene(fps=10)
    r = ring()
    s.add(r)
    s.play(r.animate.shift(P.LEFT))
    fill, c = r.animate.set_fill(opacity=1), r.copy()
    s.play(fill, P.FadeIn(c.set_opacity(.3)))
    assert frames(s, tmp_path, pld_ir)[-1] == Counter({(1, 1): 1, (0, .3): 1})
