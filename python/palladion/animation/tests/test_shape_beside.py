"""A change of shape beside what else happens to an object and its parts: a fade that is still running, an accent, an edit
that takes no time, a paint that starts with it, a warp, terms that came one by one."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.scene import SceneInvalid
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear

from .golden import written
from .ink import corners, ink, run
from .test_transform_typeset_build import daemon, release  # noqa: F401


def sq(x, y=0., s=1., **kw):
    return P.Square(s, **kw).shift((x, y, 0.))


def ci(x, y=0., s=.5, **kw):
    return P.Circle(s, **kw).shift((x, y, 0.))


def rgb(colour) -> list:
    return [int(colour.to_hex()[i:i + 2], 16) / 255 for i in (1, 3, 5)]


def box(points) -> list:
    lo, hi = corners(points)
    return [*lo[:2], *hi[:2]]


def boxes(ev, frame, *of) -> np.ndarray:
    return np.array(sorted(np.round(box(p), 6).tolist() for _, p, _ in ink(ev, frame, *of)))


def last(ev) -> int:
    return len(ev.frames) - 1


@pytest.fixture
def film(tmp_path, pld_ir):
    def go(scene):
        scene.wait(.1)
        return run(scene, tmp_path, pld_ir)
    return go


# -- a graph with a pole -------------------------------------------------------------------------
def in_a_frame(ev, n) -> np.ndarray:
    """The points of a node through the 32-bit numbers in which a frame holds an outline."""
    g = dict(n["geometry"])
    g["points"] = [float(np.float32(float.fromhex(v))).hex() for v in g["points"]]
    return ev.points_of({**n, "geometry": g})


@pytest.mark.parametrize("f", (lambda x: 1 / x, lambda x: 1 / (x - 1), lambda x: 1 / (x * x), lambda x: P.np.exp(4 * x)))
def test_a_graph_with_a_pole_becomes_what_it_is_told_to(film, f) -> None:
    ax = P.Axes(x_range=(-3, 3, 1), y_range=(-3, 3, 1), x_length=6, y_length=6)
    g, to = ax.plot(f, x_range=(-3, 3)), P.Circle(1.)
    s = P.Scene(fps=10)
    s.add(ax, g)
    s.play(P.Transform(g, to), run_time=.3)
    ev = film(s)
    ((i, points, _),) = ink(ev, last(ev), g)
    drawn = in_a_frame(ev, ev.frames[last(ev)][str(ev.nodes[i]["id"])])
    assert np.abs(drawn - points).max() < 1e-3
    assert np.allclose(box(drawn), [-1, -1, 1, 1], atol=1e-3)


# -- what a compile costs --------------------------------------------------------------------------
def test_a_change_after_a_move_costs_as_many_reads_as_it_has_parts() -> None:
    def size(n) -> int:
        s = P.Scene(fps=10)
        a, b = (P.VGroup(*(make(.1 * k) for k in range(n))) for make in (sq, ci))
        s.add(a)
        s.play(a.animate.shift(P.UP))
        s.play(P.Transform(a, b))
        return len(written(s)[0])

    assert size(48) < 2.6 * size(24)


def test_one_change_after_another_looks_at_what_overlaps_it_alone(monkeypatch) -> None:
    from palladion.timeline import shapes

    asked = []
    monkeypatch.setattr(shapes, "_comes_back", lambda clip, was=shapes._comes_back: asked.append(clip) or was(clip))
    s, a = P.Scene(fps=10), sq(0.)
    s.add(a)
    for k in range(8):
        s.play(P.Transform(a, ci(.1 * k, color=(P.RED, P.BLUE)[k % 2]), run_time=.2))
    written(s)
    assert not asked


# -- terms one by one ------------------------------------------------------------------------------
def equations():
    return P.MathTex("x", "=", "2"), P.MathTex("x", "=", "2", "+", "y", "-", "z")


@pytest.mark.parametrize("come", ("each", "two", "lagged", "out and in", "out after"))
def test_what_arrives_in_an_equation_whose_terms_came_one_by_one_is_drawn(film, release, come) -> None:
    s, (a, b) = P.Scene(fps=10), equations()
    if come == "each":
        for t in a:
            s.play(P.Write(t), run_time=.2)
    elif come == "two":
        s.play(P.Write(a[0]), run_time=.2)
        s.play(P.Write(a[1:]), run_time=.2)
    elif come == "lagged":
        s.play(P.LaggedStart(*map(P.Write, a), lag_ratio=.3), run_time=.4)
    else:
        s.add(a)
    if come == "out and in":
        s.play(P.FadeOut(a[1]), run_time=.2)
        s.play(P.FadeIn(a[1]), run_time=.2)
    s.play(P.TransformMatchingTex(a, b), run_time=.3)
    seen = 7
    if come == "out after":
        s.play(P.FadeOut(a[2]), run_time=.2)
        seen = 6
    ev = film(s)
    assert len(ink(ev, last(ev))) == seen


@pytest.mark.parametrize("go", ("fade", "uncreate"))
@pytest.mark.parametrize("how", (P.TransformMatchingTex, P.Transform, P.ReplacementTransform, P.TransformMatchingShapes))
def test_a_term_that_was_put_away_is_there_when_the_equation_is_rewritten(film, release, go, how) -> None:
    s, (a, b) = P.Scene(fps=10), equations()
    s.add(a)
    s.play((P.FadeOut if go == "fade" else P.Uncreate)(a[2]), run_time=.2)
    s.play(how(a, b), run_time=.3)
    ev = film(s)
    assert len(ink(ev, last(ev))) == 7


# -- paint ---------------------------------------------------------------------------------------
@pytest.mark.parametrize("of", ("shape", "group", "part"))
@pytest.mark.parametrize("line", (False, True))
def test_a_paint_that_an_object_had_before_is_taken_again(film, of, line) -> None:
    def blue(x):
        return ci(x, color=P.BLUE, fill_opacity=1., stroke_opacity=1.)

    s, a = P.Scene(fps=10), sq(-2., color=P.WHITE)
    g = P.VGroup(a) if of != "shape" else a
    s.add(g)
    end = (lambda x: P.VGroup(blue(x))) if of == "group" else blue
    a = g if of == "group" else a
    s.play(P.Transform(a, end(0.)), run_time=.3)
    if line:
        a.set_color(P.RED).set_opacity(.3)
        s.wait(.2)
    else:
        s.play(a.animate.set_color(P.RED).set_opacity(.3), run_time=.2)
    s.play(P.Transform(a, end(2.)), run_time=.3)
    ev = film(s)
    ((_, _, look),) = ink(ev, last(ev))
    assert np.allclose(look[:8], [*rgb(P.BLUE), 1., *rgb(P.BLUE), 1.])


@pytest.mark.parametrize("first", ("fade in", "group fades in", "out and in", "matching"))
def test_a_change_that_starts_while_a_fade_runs_ends_as_its_target(film, first) -> None:
    kw = dict(color=P.BLUE, fill_opacity=.5, stroke_opacity=1.)
    s, a, b = P.Scene(fps=10), sq(-2., **kw), ci(2., **kw)
    g = P.VGroup(a)
    if first == "matching":
        c = sq(0., **kw)
        s.add(a)
        s.play(P.TransformMatchingShapes(a, c, run_time=1., rate_func=linear),
               P.Sequential(P.Wait(.2), P.Transform(c, b, run_time=1., rate_func=linear)))
    elif first == "out and in":
        s.add(a)
        s.play(P.FadeOut(a, run_time=1., rate_func=linear),
               P.Sequential(P.Wait(.8), P.Transform(a, b, run_time=1., rate_func=linear)))
        s.play(P.FadeIn(a), run_time=.5)
    else:
        s.play(P.FadeIn(a if first == "fade in" else g, run_time=1., rate_func=linear),
               P.Sequential(P.Wait(.2), P.Transform(a, b, run_time=1., rate_func=linear)))
    ev = film(s)
    for k in range(len(ev.frames)):
        for _, _, look in ink(ev, k):
            assert max(look[3], look[7]) <= 1. + 1e-9, k
            assert look[3] <= .5 + 1e-9, k
    ((_, _, look),) = ink(ev, last(ev))
    assert np.allclose(look[[3, 7]], [.5, 1.])


@pytest.mark.parametrize("on", ("target", "source", "group"))
@pytest.mark.parametrize("what", ("color", "fill", "stroke", "opacity", "gradient"))
@pytest.mark.parametrize("order", (0, 1))
def test_a_paint_that_starts_with_a_replacement_starts_from_what_is_seen(film, on, what, order) -> None:
    a = sq(-2., color=P.BLUE, fill_opacity=.2, stroke_width=6.)
    b = ci(1., color=P.WHITE, fill_opacity=1., stroke_width=2.)
    s, g = P.Scene(fps=10), P.VGroup(a)
    s.add(g)
    to = {"target": b, "source": a, "group": g}[on].animate(run_time=1., rate_func=linear)
    to = {"color": lambda: to.set_color(P.GREEN), "fill": lambda: to.set_fill(P.GREEN, .8),
          "stroke": lambda: to.set_stroke(P.GREEN, 9.), "opacity": lambda: to.set_opacity(.6),
          "gradient": lambda: to.set_color_by_gradient(P.GREEN, P.GREEN)}[what]()
    plays = [P.ReplacementTransform(a, b, run_time=1., rate_func=linear), to]
    s.play(*plays[::-1] if order else plays)
    ev = film(s)
    ((_, _, start),), ((_, _, second),) = ink(ev, 0), ink(ev, 1)
    was = [*rgb(P.BLUE), .2, *rgb(P.BLUE), 1., 6.]
    assert np.allclose(start, was, atol=1e-6)
    assert np.abs(second - was)[[0, 1, 2, 3, 4, 5, 6, 7]].max() < .15


# -- an accent -------------------------------------------------------------------------------------
@pytest.mark.parametrize("how", (P.Transform, P.ReplacementTransform))
def test_an_accent_beside_a_change_into_more_parts_leaves_them_their_paint(film, how) -> None:
    s, a = P.Scene(fps=10), sq(-1., color=P.BLUE, fill_opacity=.5)
    s.add(a)
    to = P.VGroup(ci(0., color=P.WHITE), ci(1., 1., color=P.PURPLE))
    s.play(how(a, to, run_time=.8), P.Indicate(a, run_time=.5))
    ev = film(s)
    got = sorted((look[4:7].tolist() for _, _, look in ink(ev, last(ev))))
    want = sorted(rgb(m.get_stroke_color()) for m in to)
    assert np.allclose(got, want, atol=1e-6)


# -- fewer parts, then edits -----------------------------------------------------------------------
EDITS = {
    "move_to": (lambda s, g: g.move_to((0., 0., 0.)), [-.5, -.5, .5, .5]),
    "scale": (lambda s, g: g.scale(2.), [1., 0., 3., 2.]),
    "rotate": (lambda s, g: g.rotate(P.PI), [1.5, .5, 2.5, 1.5]),
    "to_edge": (lambda s, g: g.to_edge(P.LEFT, buff=0.), [-P.config.frame_width / 2, .5, 1. - P.config.frame_width / 2, 1.5]),
    "next_to": (lambda s, g: g.next_to((0., 0., 0.), P.RIGHT, buff=0.), [0., -.5, 1., .5]),
    "width": (lambda s, g: g.set(width=2.), [1., 0., 3., 2.]),
    "arrange": (lambda s, g: g.arrange(), None),
    "no time": (lambda s, g: s.play(g.animate(run_time=0.).move_to((0., 0., 0.))), [-.5, -.5, .5, .5]),
}


@pytest.mark.parametrize("edit", EDITS)
def test_an_edit_without_time_after_a_change_into_fewer_parts_goes_by_what_is_drawn(film, edit) -> None:
    s, g = P.Scene(fps=10), P.VGroup(sq(-2.), sq(-1.))
    s.add(g)
    s.play(P.Transform(g, ci(2., 1.)), run_time=.3)
    do, want = EDITS[edit]
    try:
        do(s, g)
    except (DiagnosticError, NotImplementedError, SceneInvalid) as why:
        assert edit == "arrange" and str(why)
        return
    ev = film(s)
    (got,) = boxes(ev, last(ev))
    if want is not None:
        assert np.allclose(got, want, atol=2e-3)


# -- a warp ---------------------------------------------------------------------------------------
def warp(m):
    return P.ApplyMatrix([[1, 1], [0, 1]], m)


@pytest.mark.parametrize("make", (
    lambda a, b: (warp(b), P.ReplacementTransform(a, b)), lambda a, b: (P.ReplacementTransform(a, b), warp(b)),
    lambda a, b: (warp(a), P.Transform(a, b)), lambda a, b: (P.Transform(a, b), warp(a)),
    lambda a, b: (warp(a), P.ReplacementTransform(a, b)),
    lambda a, b: (P.Homotopy(lambda x, y, z, t: (x + t, y, z), b), P.ReplacementTransform(a, b)),
    lambda a, b: (P.ApplyPointwiseFunction(lambda p: (p[0] + p[1], p[1], p[2]), a), P.Transform(a, b)),
    lambda a, b: (P.ApplyComplexFunction(lambda z: z * z, b), P.ReplacementTransform(a, b)),
    lambda a, b: (P.Sequential(P.Wait(.4), warp(b)), P.ReplacementTransform(a, b)),
))
def test_a_warp_beside_a_change_of_shape_is_refused_by_name(make) -> None:
    s, a, b = P.Scene(fps=10), sq(-2.), ci(2., 1., 1.)
    s.add(a)
    with pytest.raises(DiagnosticError, match="test_shape_beside.py") as why:
        s.play(*make(a, b))
        written(s)
    assert why.value.code == "MANIM_FORM_UNSUPPORTED"


# -- one part ---------------------------------------------------------------------------------------
def test_a_change_of_one_part_leaves_what_belongs_to_the_whole(film) -> None:
    s, a = P.Scene(fps=10), P.VGroup(sq(-2.))
    s.add(a)
    s.play(P.Transform(a, P.VGroup(ci(0.), ci(1., 1.))), run_time=.3)
    s.play(P.Transform(a[0], sq(-3.)), run_time=.3)
    ev = film(s)
    for k in (last(ev), last(ev) - 3):
        assert any(np.allclose(b, [.5, .5, 1.5, 1.5], atol=1e-3) for b in boxes(ev, k)), boxes(ev, k)


@pytest.mark.parametrize("act", ("move", "change", "line"))
def test_a_read_after_acting_on_one_part_is_of_what_is_drawn(film, act) -> None:
    s, a = P.Scene(fps=10), P.VGroup(sq(-2.), sq(-1.))
    s.add(a)
    s.play(P.Transform(a, P.VGroup(ci(0.), ci(1.), ci(2., 1.))), run_time=.3)
    try:
        if act == "move":
            s.play(a[1].animate.shift(2 * P.RIGHT), run_time=.3)
        elif act == "change":
            s.play(P.Transform(a[1], sq(4.)), run_time=.3)
        else:
            a[1].shift(2 * P.RIGHT)
        dot = P.Dot().next_to(a, P.RIGHT, buff=.5)
        at = a.get_center(), a.get_corner(P.UR)
    except (DiagnosticError, NotImplementedError, SceneInvalid) as why:
        assert "part" in str(why) or "shape" in str(why)
        return
    s.add(dot)
    ev = film(s)
    group = np.concatenate([p for _, p, _ in ink(ev, last(ev), a)])
    lo, hi = corners(group)
    assert np.allclose(corners(ink(ev, last(ev), dot)[0][1])[0][0], hi[0] + .5, atol=1e-3)
    assert np.allclose(np.asarray(at[0], float)[:2], ((lo + hi) / 2)[:2], atol=1e-3)
    assert np.allclose(np.asarray(at[1], float)[:2], hi[:2], atol=1e-3)


# -- what is left over goes -------------------------------------------------------------------------
def test_a_part_that_goes_has_faded_whatever_else_paints_it(film) -> None:
    s, g = P.Scene(fps=20), P.VGroup(sq(-2., fill_opacity=1.), sq(-1., fill_opacity=1.))
    s.add(g)
    s.play(P.Transform(g, ci(2., fill_opacity=1.)), g.animate.set_opacity(.5), run_time=1.)
    ev = film(s)
    assert _drop(ev) < .1


def test_a_copy_that_goes_when_the_next_replacement_starts_goes_on_fading(film) -> None:
    s, (x, y, b, c) = P.Scene(fps=20), (sq(-2., fill_opacity=1.), sq(-1., fill_opacity=1.), ci(1.), ci(3.))
    s.add(x, y)
    s.play(P.ReplacementTransform(P.VGroup(x, y), b, run_time=.8),
           P.Sequential(P.Wait(.2), P.ReplacementTransform(b, c, run_time=.8)))
    ev = film(s)
    assert _drop(ev) < .2


def _drop(ev) -> float:
    """The most an outline still has of ink on the frame after which it is gone."""
    worst, was = 0., {}
    for k in range(len(ev.frames)):
        now = {i: max(look[3], look[7]) for i, _, look in ink(ev, k)}
        worst = max([worst, *(v for i, v in was.items() if i not in now and len(now) < len(was))])
        was = now
    return worst


# -- by name, or as said ---------------------------------------------------------------------------
def test_two_changes_of_one_object_at_once_are_refused() -> None:
    for order in (0, 1):
        s, a = P.Scene(fps=10), sq(-2.)
        s.add(a)
        its = [P.Transform(a, ci(0.)), P.ReplacementTransform(a, ci(2.))]
        with pytest.raises(DiagnosticError, match="both change the shape"):
            s.play(*its[::-1] if order else its)
            written(s)


def test_an_object_that_a_value_places_changes_its_shape_there(film) -> None:
    v = P.ValueTracker(0.)
    s, a, dot = P.Scene(fps=10), sq(0.), P.Dot()
    dot.add_updater(lambda m: m.move_to((v.get_value(), 0., 0.)))
    a.always.next_to(dot, P.UP, buff=.1)
    s.add(a, dot)
    s.play(P.Transform(a, ci(2., 1.)), v.animate.set_value(1.), run_time=.5)
    ev = film(s)
    (got,) = boxes(ev, last(ev), a)
    assert np.allclose(got[[0, 2]], [.5, 1.5], atol=1e-3) and abs(got[1] - .18) < 1e-3, got


@pytest.mark.parametrize("y", (0., 1.))
def test_and_a_way_that_its_updater_would_drop_is_refused(film, y) -> None:
    s, a, v = P.Scene(fps=10), sq(0.), P.ValueTracker(0.)
    s.add(a)
    a.add_updater(lambda m: m.set_x(v.get_value()))
    s.play(P.Transform(a, ci(2., y)), v.animate.set_value(1.), run_time=.5)
    if y:
        with pytest.raises(Exception, match="passes its y through unchanged"):
            written(s)
        return
    ev = film(s)
    assert np.allclose(boxes(ev, last(ev)), [[.5, -.5, 1.5, .5]], atol=1e-3)


@pytest.mark.parametrize("order", (0, 1))
@pytest.mark.parametrize("how", (P.Transform, P.ReplacementTransform))
def test_a_paint_given_on_the_instant_of_a_change_without_time_stays(film, how, order) -> None:
    s, a, b = P.Scene(fps=10), sq(-2., color=P.BLUE), ci(1., color=P.RED)
    s.add(a)
    of = a if how is P.Transform else b
    its = [how(a, b, run_time=0.), of.animate(run_time=0.).set_fill(P.GREEN, .5)]
    s.play(*its[::-1] if order else its)
    ev = film(s)
    ((_, _, look),) = ink(ev, last(ev))
    assert np.allclose(look[:7], [*rgb(P.GREEN), .5, *rgb(P.RED)])


@pytest.mark.parametrize("move", (lambda m: m.animate.shift(P.RIGHT), lambda m: P.Rotate(m, 1.), lambda m: m.animate.move_to(P.DOWN)))
@pytest.mark.parametrize("wait", (0., .2))
def test_a_placement_without_time_after_a_moved_replacement_is_by_where_it_stands(film, move, wait) -> None:
    a, new, b = sq(-3., -2.), P.Rectangle(width=2., height=1.).shift((0., 2., 0.)), sq(3., -1., .3)
    s = P.Scene(fps=10)
    s.add(a, b)
    s.play(P.ReplacementTransform(a, new), move(new), run_time=.4)
    if wait:
        s.wait(wait)
    s.play(b.animate(run_time=0.).next_to(new, P.UP, buff=.25))
    ev = film(s)
    k = last(ev)
    (of,), (at,) = boxes(ev, k, new), boxes(ev, k, b)
    assert np.allclose([(at[0] + at[2]) / 2, at[1]], [(of[0] + of[2]) / 2, of[3] + .25], atol=1e-6)


# -- in a time of its own, and a stroke's widths -----------------------------------------------------
@pytest.mark.parametrize("ends", ((0., 1.), (1., 0.)))
def test_a_change_goes_by_the_time_of_the_layer_that_holds_it(film, ends) -> None:
    def scene(time=None):
        s, a = P.Scene(fps=10), sq(-2., key="a").rotate(.4)
        s.add(P.Layer(a, time=time) if time is not None else a)
        s.play(P.Transform(a, ci(1., 1.)), P.Rotate(a, 1.), run_time=1.)
        s.wait(1.)
        return s, a

    plain, a = scene()
    want = film(plain)
    held, b = scene(ends[0] + (ends[1] - ends[0]) * P.time() / 2)
    got = film(held)
    for k in range(0, 21, 4):
        at = round(10 * (ends[0] + (ends[1] - ends[0]) * k / 20))
        (_, p, _), = ink(want, at, a)
        (_, q, _), = ink(got, k, b)
        assert np.allclose(p, q, atol=1e-9), (k, at)


def test_a_strokes_widths_go_with_its_points_into_an_even_stroke(film, release, tmp_path) -> None:
    (tmp_path / "art.svg").write_text(
        '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100"><path id="line" fill="none" stroke="#000" '
        'stroke-width="4" data-widths="0 1 .5" d="M10 10L50 60L90 10"/></svg>')
    s, a = P.Scene(fps=10), P.SVGMobject(tmp_path / "art.svg", height=2)
    s.add(a)
    s.play(P.Transform(a["line"], P.Polygon(P.LEFT, P.UP, P.RIGHT)), run_time=1.)
    ev = film(s)
    read = container.read(ev.package.read_bytes())
    bake = fb.ScenePackage.GetRootAs(read.ir, 0).Baked().Outlines(0)
    data = next(x for x in read.resources[bake.Verbs().Index()] if isinstance(x, (bytes, bytearray, memoryview)) and len(x) > 40)
    verbs = fb.PathVerbs.GetRootAs(data, 0)
    assert np.allclose(verbs.WidthsAsNumpy()[::3], [0., .5, 1., .5]) and np.allclose(verbs.WidthsToAsNumpy(), 1.)


# -- an accent over a change, two of them, gradients ---------------------------------------------------
def fills(ev, f) -> np.ndarray:
    return np.array([look[:4] for _, _, look in ink(ev, f)])


def two(accent):
    a = sq(0., color=P.RED, fill_opacity=1)
    t = P.Transform(a, ci(0., color=P.BLUE, fill_opacity=1), rate_func=linear)
    u = P.Transform(a, P.Triangle(color=P.GREEN, fill_opacity=1), rate_func=linear)
    return a, t, u, P.Indicate(a, 1, run_time=.6, rate_func=lambda p: 4 * p * (1 - p)) if accent else None


@pytest.mark.parametrize("second, begins", ((.7, .5), (.5, .8), (.3, .1), (1., .7), (1.2, .6)))
def test_an_accent_plays_on_what_two_changes_of_shape_make_of_the_paint(film, second, begins) -> None:
    """It mixes its colour with the paint that is there without it, and leaves that, whichever change it lies on."""
    def scene(accent):
        a, t, u, i = two(accent)
        s = P.Scene(fps=10)
        s.add(a)
        s.play(t, u.at(t.start + second), *([i.at(t.start + begins)] if accent else ()))
        return film(s)

    plain, ev = scene(False), scene(True)
    first = round(begins * 10)
    for f in range(last(ev) + 1):
        p = min(max((f - first) / 6, 0.), 1.)
        r, want = 4 * p * (1 - p), fills(plain, f)
        want[:, :3] = (1 - r) * want[:, :3] + r * np.array(rgb(P.PURE_YELLOW))
        assert np.allclose(fills(ev, f), want, atol=1e-6), f


def stops(ev, f) -> np.ndarray:
    return np.array([[float.fromhex(v) for v in ev.frames[f][str(n["id"])]["properties"]["fill_color"]] for n in ev.nodes
                     if n["type_name"] == "GradientStop"])


@pytest.mark.parametrize("a, b", (([P.RED, P.GREEN], [P.BLUE, P.WHITE]), (P.RED, [P.BLUE, P.WHITE]), ([P.RED, P.GREEN], P.BLUE)))
@pytest.mark.parametrize("begins", (0., .3))
def test_an_accent_leaves_a_gradient_what_the_change_makes_of_it(film, a, b, begins) -> None:
    got = []
    for accent in (False, True):
        s = P.Scene(fps=10)
        s.add(x := P.Square(fill_opacity=1, stroke_width=0, fill_color=a))
        t = P.Transform(x, P.Circle(fill_opacity=1, stroke_width=0, fill_color=b), rate_func=linear)
        s.play(t, *([P.Indicate(x, run_time=.5).at(t.start + begins)] if accent else ()))
        ev = film(s)
        got.append([stops(ev, f) for f in (round(10 * begins) + 5, last(ev))])
    assert len(got[0][1]) and np.allclose(got[0], got[1], atol=1e-6)


def test_two_paints_that_overlap_are_one_on_a_part_with_no_partner_too(film) -> None:
    s = P.Scene(fps=10)
    s.add(a := sq(0., color=P.RED, fill_opacity=1))
    s.play(P.Transform(a, P.VGroup(ci(0., color=P.BLUE, fill_opacity=1), ci(1., color=P.WHITE, fill_opacity=1))), run_time=.2)
    g = a.animate(run_time=.6, rate_func=linear).set_color(P.GREEN)
    s.play(g, a.animate(run_time=.6, rate_func=linear).set_color(P.YELLOW).at(g.start + .3))
    ev = film(s)
    then = (fills(ev, 2)[:, :3] + rgb(P.GREEN)) / 2  # where the second begins, from what it finds
    for f in range(5, last(ev) + 1):
        r = min((f - 5) / 6, 1.)
        assert np.allclose(fills(ev, f)[:, :3], (1 - r) * then + r * np.array(rgb(P.YELLOW)), atol=1e-6), f


# -- what a change begins in ------------------------------------------------------------------------
@pytest.mark.parametrize("over", (lambda a: P.Indicate(a), lambda a: P.Wiggle(a), lambda a: P.GrowFromCenter(a), lambda a: a.animate(
    rate_func=P.there_and_back).shift(P.UP)), ids=("indicate", "wiggle", "grow", "there and back"))
def test_a_change_that_begins_in_a_pose_of_the_moment_is_refused(film, over) -> None:
    """The outlines are taken in it: what comes out would be off by as much when it is over. Together they are right."""
    for later in (.4, 0.):
        s, a, to = P.Scene(fps=10), sq(0.), ci(2.)
        t = over(a)
        s.play(t, P.Transform(a, to).at(t.start + later))
        if later:
            with pytest.raises((DiagnosticError, SceneInvalid), match="for a moment"):
                s.to_wire()
        else:
            ev = film(s)
            assert np.allclose(boxes(ev, last(ev), a), [box(to.points)], atol=1e-5)


@pytest.mark.parametrize("also", (lambda h: P.Rotate(h, P.PI / 2), lambda h: h.animate.scale(2)), ids=("turn", "size"))
def test_parts_that_go_one_after_the_other_come_to_where_the_line_reads_them_beside_a_turn(film, also) -> None:
    s, a = P.Scene(fps=10), sq(0., s=.5)
    s.play(P.Transform(a, sq(0., 2., s=.5), lag_ratio=.4), also(a))
    assert np.allclose(a.get_center(), [0, 2, 0])
    ev = film(s)
    x0, y0, x1, y1 = boxes(ev, last(ev), a)[0]
    assert np.allclose([x0 + x1, y0 + y1], [0, 4], atol=1e-6)

    s, h = P.Scene(fps=10), P.VGroup(sq(0.), sq(1.))
    s.play(P.Transform(h, P.VGroup(sq(0., 2.), sq(1., 2.)), lag_ratio=.4), also(h))
    assert np.allclose(h.get_center(), [.5, 2, 0])
    ev = film(s)
    its = np.array(boxes(ev, last(ev), h))
    assert np.allclose([its[:, 0].min() + its[:, 2].max(), its[:, 1].min() + its[:, 3].max()], [1, 4], atol=1e-6)

    s, h, v = P.Scene(fps=10), P.VGroup(sq(0.), sq(1.)), P.ValueTracker(0.)
    h[0].always.set_x(v.value)
    s.play(P.Transform(h, P.VGroup(sq(0., 2.), sq(1., 2.)), lag_ratio=.4), also(h))
    with pytest.raises((DiagnosticError, SceneInvalid), match="Leave out lag_ratio"):
        s.to_wire()


def test_an_outline_is_drawn_as_the_last_change_left_it() -> None:
    from palladion.core import scene as core

    def line(y, **kw):
        return P.Line(P.LEFT, P.RIGHT, stroke_width=20, **kw).shift((0, y, 0))

    a, b, c = line(0), line(1, cap_style="round"), line(-1)
    s = P.Scene(fps=10)
    s.add(a, c)
    s.play(P.Transform(a, b))
    s.play(P.Transform(c, a))
    s.play(P.Transform(a, P.Square(fill_opacity=1, stroke_width=0)))
    looks = {}

    def keep(*_) -> None:
        looks.update((k, [d.look and d.look[2] for d in h.node.drawings]) for k, h in (("a", a), ("c", c)))

    core.WRITTEN_CHECKS.append(keep)
    try:
        s.to_wire()
    finally:
        core.WRITTEN_CHECKS.remove(keep)
    assert looks == {"a": [b.node.cap, b.node.cap], "c": [b.node.cap]}


@pytest.mark.parametrize("bright", ((1., .3), (.3, 1.), (.5, .5)))
def test_parts_of_another_brightness_are_refused_or_drawn_as_they_are(film, bright) -> None:
    def to():
        b, c = sq(-1.), sq(1.)
        b.set_brightness(bright[0]), c.set_brightness(bright[1])
        return P.VGroup(b, c)

    def lit(ev, *of) -> list:
        at, out = ev.frames[last(ev)], []
        for i, *_ in ink(ev, last(ev), *of):
            v = 1.
            while i >= 0:
                v, i = v * float.fromhex(at[str(ev.nodes[i]["id"])]["properties"]["brightness"][0]), ev.nodes[i]["parent"]
            out.append(v)
        return out

    s, a = P.Scene(fps=10), sq(0.)
    s.play(P.Transform(a, to()), run_time=.3)
    if bright[0] == bright[1]:
        assert np.allclose(lit(film(s), a), bright)
    else:
        with pytest.raises((DiagnosticError, SceneInvalid), match="differ in brightness"):
            s.to_wire()
    s, b = P.Scene(fps=10), to()
    s.play(P.ReplacementTransform(sq(0.), b), run_time=.3)
    assert np.allclose(lit(film(s), b), bright)


@pytest.mark.parametrize("to", (lambda: ci(0.), lambda: P.VGroup(ci(0.), ci(1.))), ids=("one", "two"))
def test_what_became_a_group_is_replaced(film, to) -> None:
    s, a, b = P.Scene(fps=10), sq(0.), to()
    s.add(a)
    s.play(P.Transform(a, P.VGroup(sq(0.), sq(2.))), run_time=.3)
    s.play(P.ReplacementTransform(a, b), run_time=.3)
    ev = film(s)
    assert np.allclose(boxes(ev, last(ev)), sorted(box(m.points) for m in b.family_members_with_points()), atol=1e-5)


def test_what_lies_about_a_target_begins_where_that_will_stand(film) -> None:
    """After a change whose end only the build knows: the way of the replacement is a value then."""
    s, a, b = P.Scene(fps=10), sq(0.), ci(-1., 1.)
    s.add(a)
    s.play(P.Transform(a, ci(2.)), run_time=.3)
    r = P.ReplacementTransform(a, b, run_time=.6, rate_func=linear)
    s.play(r, P.Circumscribe(b, run_time=1., fade_out=True).at(r.start + .3))
    ev, seen = film(s), []
    for f in range(8, 12):
        its = {i for i, *_ in ink(ev, f, a, b)}
        seen += [box(p) for i, p, _ in ink(ev, f) if i not in its]
    assert np.allclose(seen[-1], [-1.6, .4, -.4, 1.6], atol=1e-5)  # drawn out by then


def last_with_and_without(film, plays) -> list:
    """What is seen at the end, by `plays(whether the accent plays)`: `(a scene, its plays)`."""
    out = []
    for accent in (True, False):
        s, its = plays(accent)
        s.play(*its)
        ev = film(s)
        out.append([np.concatenate([np.ravel(corners(p)[:, :2]), look[:9]]) for _, p, look in ink(ev, last(ev))])
    assert len(out[0]) == len(out[1])
    return out


@pytest.mark.parametrize("sizes", ((2, 1, 2), (3, 2, 3), (2, 1, 1), (1, 2, 1), (3, 1, 2)))
@pytest.mark.parametrize("begins", (0., .1, .3))
def test_an_opacity_for_the_moment_leaves_parts_that_go_and_come_as_the_last_target_has_them(film, sizes, begins) -> None:
    """Over two changes that overlap, the first of which loses a part that the second takes up again."""
    def plays(accent):
        a, b, c = (P.VGroup(*(sq(1.5 * k, color=(P.RED, P.GREEN, P.BLUE)[k], fill_opacity=o) for k in range(n)))
                   for n, o in zip(sizes, (1., .5, .6)))
        s = P.Scene(fps=10)
        s.add(a)
        t = P.Transform(a, b, rate_func=linear)
        its = [t, P.Transform(a, c, run_time=.6, rate_func=linear).at(t.start + .2)]
        if accent:
            its.append(a.animate(rate_func=P.there_and_back, run_time=.3).set_opacity(.2).at(t.start + begins))
        return s, its

    assert np.allclose(*last_with_and_without(film, plays), atol=1e-6)


def test_an_accent_over_a_paint_that_ends_leaves_the_next_change_its_paint(film) -> None:
    def plays(accent):
        s, a = P.Scene(fps=10), sq(0., color=P.RED, fill_opacity=1)
        s.add(a)
        t = P.Transform(a, ci(0., color=P.BLUE, fill_opacity=1), run_time=.6)
        its = [t, P.Transform(a, sq(1., color=P.PURPLE, fill_opacity=1), run_time=.6).at(t.start + .4),
               a.animate(run_time=.4).set_color(P.GREEN)]
        return s, [*its, P.Indicate(a, 1, run_time=.8)] if accent else its

    assert np.allclose(*last_with_and_without(film, plays), atol=1e-6)


def test_a_gradient_that_shows_one_colour_is_what_a_part_becomes(film) -> None:
    s, a = P.Scene(fps=10), sq(0., fill_opacity=1, fill_color=[P.RED, P.GREEN])
    s.add(a)
    s.play(P.Transform(a, P.VGroup(ci(0., fill_opacity=1), sq(2., fill_opacity=1, fill_color=[P.BLUE] * 3))), run_time=.3)
    assert np.allclose(fills(ev := film(s), last(ev))[1, :3], rgb(P.BLUE), atol=1e-6)


@pytest.mark.parametrize("numbers", ((2, 2, 3, 2), (2, 3, 2, 2), (2, 2, 3, 0), (0, 2, 3, 2)))
@pytest.mark.parametrize("sizes", ((2, 1, 2, 1), (1, 3, 3, 1)))
@pytest.mark.parametrize("edit", (False, True))
def test_parts_of_gradients_of_other_numbers_of_colours_become_one_another_in_turn(film, numbers, sizes, edit) -> None:
    def thing(size, number):
        its = [sq(1.5 * k, fill_opacity=1, fill_color=[P.RED, P.GREEN, P.BLUE][:number] if number and k == size - 1 else P.YELLOW)
               for k in range(size)]
        return P.VGroup(*its) if size > 1 else its[0]

    s, (a, b, c, d) = P.Scene(fps=10), map(thing, sizes, numbers)
    alone = P.Scene(fps=10)
    alone.add(d.copy())
    want = [look for *_, look in ink(film(alone), 0)]
    s.add(a)
    s.play(P.ReplacementTransform(a, b), run_time=.2)
    s.play(P.Transform(b, c), run_time=.2)
    s.play(P.ReplacementTransform(b, d, run_time=.2), *([P.Indicate(b, 1, run_time=.2)] if edit else []))
    ev = film(s)
    assert np.allclose([look for *_, look in ink(ev, last(ev))], want, atol=1e-6)


def test_moves_at_once_beside_a_change_in_a_layer_follow_no_point_of_the_shape(film) -> None:
    s, a, b = P.Scene(fps=10), P.Triangle(), ci(1.)
    s.add(P.Layer(a).scale(1.5))
    t = P.Transform(a, b)
    s.play(t, a.animate.next_to(P.ORIGIN, P.UP), P.Wiggle(a, run_time=.8).at(t.start + .1))
    film(s)


def _dots(*at) -> P.VGroup:
    return P.VGroup(*(P.Circle(radius=.5, fill_opacity=1, stroke_width=0).shift(x * P.RIGHT + y * P.UP) for x, y in at))


@pytest.mark.parametrize("how", ["plain", "lagged", "at once", "in a layer", "a line"])
@pytest.mark.parametrize("target, ends", [
    ([(3, 2), (5, 2)], [(-2, 2), (5, 2)]),
    ([(-1, 2), (1, 2)], [(-2, 2), (1, 2)]),  # its middle stays where it was
])
def test_a_part_that_a_value_places_on_one_axis_stays_there_and_goes_with_the_target_on_the_other(
        how, target, ends, release, tmp_path, pld_ir) -> None:
    s, v, a = P.Scene(fps=10), P.ValueTracker(-2), _dots((0, 0), (2, 0))
    a[0].always.set_x(v.value)
    s.add(P.Layer(a) if how == "in a layer" else a)
    s.wait(.2)
    if how == "a line":
        a.become(_dots(*target))
        s.wait(.4)
    else:
        s.play(P.Transform(a, _dots(*target), run_time=0 if how == "at once" else .4, **({"lag_ratio": .5} if how == "lagged" else {})))
        s.wait(.4 if how == "at once" else .1)
    s.play(v.animate.set_value(-1), run_time=.4)
    s.wait(.4)
    ev = run(s, tmp_path, pld_ir)
    for frame, moved in ((6, 0), (13, 1)):
        got = [p[:, :2].min(0) / 2 + p[:, :2].max(0) / 2 for _, p, _ in ink(ev, frame)]
        np.testing.assert_allclose(got, [np.add(ends[0], (moved, 0)), ends[1]], atol=.01)
