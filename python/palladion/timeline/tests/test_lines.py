"""A line after a play happens at its moment (rule 2 of the core's design page, 2026-12-23): every edit a
script can make before the first play it can make after one, and `Do(x.method, ...)` makes it inside a play.
Each is held against the same edit made before the film, which is drawn the same from the line on."""

import random
import runpy
import time
import warnings
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import DOWN, LEFT, RIGHT, UP, UR, Do, Sequential, Wait
from palladion.animation.tests.golden import Evaluated, _hex, look, paint_key
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.tests import test_by_value as by_value


def film(pld_ir, tmp_path, scene, name="film"):
    return Evaluated(pld_ir.exe, scene, tmp_path, name)


def same(one, other) -> None:
    assert len(one) == len(other)
    for (place, paint), (place2, paint2) in zip(one, other):
        np.testing.assert_allclose(place, place2, atol=2e-3)
        if paint and paint2:
            np.testing.assert_allclose(paint, paint2, atol=1e-5)


# -- the edits of an object -----------------------------------------------------------------------
KINDS = {
    "square": lambda: P.Square(1, fill_opacity=.5), "line": lambda: P.Line(LEFT, RIGHT + UP),
    "arrow": lambda: P.Arrow(LEFT, RIGHT), "group": lambda: P.VGroup(P.Square(1), P.Circle(.5).shift(RIGHT)),
    "axes": lambda: P.Axes(x_range=(-2, 2), y_range=(-1, 1), x_length=4, y_length=2),
}
EDITS = {
    "shift": lambda x, y: x.shift(UP), "move_to": lambda x, y: x.move_to(y), "next_to": lambda x, y: x.next_to(y, UP),
    "set_x": lambda x, y: x.set_x(2), "align_to": lambda x, y: x.align_to(y, UP), "to_corner": lambda x, y: x.to_corner(P.UL),
    "scale": lambda x, y: x.scale(2), "rotate": lambda x, y: x.rotate(.5), "flip": lambda x, y: x.flip(),
    "stretch": lambda x, y: x.stretch(2, 0), "turn, then stretch": lambda x, y: x.rotate(.5).stretch(2, 0),
    "width": lambda x, y: setattr(x, "width", 3), "set_height": lambda x, y: x.set_height(1),
    "set_color": lambda x, y: x.set_color(P.RED), "set_fill": lambda x, y: x.set_fill(P.RED, opacity=.7),
    "set_stroke": lambda x, y: x.set_stroke(P.RED, width=8), "set_opacity": lambda x, y: x.set_opacity(.3),
    "color": lambda x, y: setattr(x, "color", P.RED), "gradient": lambda x, y: x.set_color_by_gradient(P.RED, P.BLUE),
    "match_style": lambda x, y: x.match_style(y), "z_index": lambda x, y: x.set_z_index(-1),
    "set_order": lambda x, y: x.set_order("front"), "visible": lambda x, y: setattr(x, "visible", False),
    "apply_function": lambda x, y: x.apply_function(lambda p: p + np.array([0, p[0] ** 2 / 4, 0])),
    "apply_matrix": lambda x, y: x.apply_matrix([[1, .5], [0, 1]]), "replace": lambda x, y: x.replace(y),
    "a member": lambda x, y: x[0].set_color(P.RED).shift(UP), "arrange": lambda x, y: x.arrange(DOWN),
    "ends": lambda x, y: x.put_start_and_end_on(DOWN, UP), "reverse": lambda x, y: x.reverse_direction(),
    "corners": lambda x, y: x.set_points_as_corners([LEFT, RIGHT, UP, LEFT]), "add_tip": lambda x, y: x.add_tip(),
    "+=": lambda x, y: x.__iadd__(P.Dot()), "always": lambda x, y: x.always.next_to(y, UP),
    "a value": lambda x, y: x.set_x(y.live.get_x() + 1), "an opacity that follows": lambda x, y: x.set_opacity(y.live.get_x() / 5),
}


def pair(kind):
    return KINDS[kind](), P.Square(1.2, color=P.GREEN, fill_opacity=1).shift(3 * RIGHT + DOWN)


@pytest.mark.parametrize("kind", KINDS)
@pytest.mark.parametrize("edit", EDITS)
def test_an_edit_at_a_line_is_what_it_is_before_the_film(kind, edit, pld_ir, tmp_path):
    films, reads = [], []
    for late in (False, True):
        s = P.Scene(fps=10)
        x, y = pair(kind)
        s.add(*((y, x) if edit == "+=" else (x, y)))  # what joins a group on the stage comes on over what is there
        if late:
            s.wait(.2)
        try:
            EDITS[edit](x, y)
        except Exception:  # Manim's own is one for a group's points
            if late:
                raise
            return pytest.skip(f"no such edit of the {kind}")
        if edit not in ("always", "a value"):
            reads.append([*x.get_center(), x.width, x.height])
        if not late:
            s.wait(.2)
        s.play(y.animate(run_time=.2).shift(LEFT))
        s.wait(.1)
        films.append(film(pld_ir, tmp_path, s, f"film{late}"))
    before, line = films
    for f in range(2, 5):
        same(look(before, f), look(line, f))
    s = P.Scene(fps=10)
    s.add(*pair(kind)[::-1 if edit == "+=" else 1])
    s.wait(.2)
    same(look(film(pld_ir, tmp_path, s), 1), look(line, 1))  # nothing of it shows before the line
    if reads:
        np.testing.assert_allclose(*reads, atol=1e-6)


def test_what_a_line_hides_stays_hidden_until_a_line_shows_it(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    x, v = P.Square(1, fill_opacity=1), P.ValueTracker(0)
    s.play(P.FadeIn(x, run_time=.1))
    x.visible = False
    s.wait(.1)
    x.rotate(.5).stretch(2, 0)  # drawn anew
    s.wait(.1)
    s.play(P.Transform(x, P.Circle(fill_opacity=1), run_time=.1))
    x.visible = True
    s.wait(.1)
    s.play(P.FadeOut(x, run_time=.1))
    x.visible = False
    x.visible = True  # it is off the stage
    s.wait(.1)
    s.play(P.FadeIn(x, run_time=.1))
    x.visible = v.live.get_value() < .5
    s.play(v.animate(run_time=.2, rate_func=P.linear).set_value(1))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    assert [bool(look(ev, f)) for f in range(11)] == [
        True, False, False, False, True, True, False, True, True, False, False]


def test_a_line_reads_what_the_film_alone_knows(pld_ir, tmp_path):
    """The place of what an updater moves is not known at a line; an object put beside it is put there by the film."""
    s = P.Scene(fps=10)
    t, y, x = P.ValueTracker(0), P.Square(1), P.Dot(key="x")
    y.add_updater(lambda m: m.set_x(t.get_value()))
    s.add(y, x, t)
    s.play(t.animate(run_time=.4).set_value(2))
    with pytest.raises(DiagnosticError, match="PLAY_READ_UNKNOWN"):
        y.get_center()
    x.next_to(y, UP, buff=0)
    s.play(t.animate(run_time=.4).set_value(3))
    ev = film(pld_ir, tmp_path, s)
    np.testing.assert_allclose([ev.points("x", f)[:, :2].mean(0)[0] for f in (3, 4, 7)], [0, 2, 2], atol=.01)


def test_an_object_the_film_does_not_hold_is_simply_edited():
    s = P.Scene(fps=10)
    s.add(P.Square())
    s.wait(.2)
    held, plays = P.Square(), len(s._plays)
    held.shift(UP).set_color(P.RED)
    assert len(s._plays) == plays and tuple(held.get_center()) == (0, 1, 0)


def test_what_the_package_does_in_its_own_functions_is_no_line():
    s = P.Scene(fps=10)
    x = P.Square()
    s.add(x)
    s.wait(.2)
    plays = len(s._plays)
    P.VGroup(x), P.Brace(x), P.SurroundingRectangle(x), x.copy(), x.get_center(), x.animate.shift(UP)
    assert len(s._plays) == plays
    x.shift(UP).scale(2)
    assert len(s._plays) == plays + 2


# -- become, numbers, trackers ---------------------------------------------------------------------
@pytest.mark.parametrize("solid", [lambda: P.Sphere(key="x"), lambda: P.Cube(key="x")])
def test_a_solid_is_painted_and_faded_at_a_line(solid, pld_ir, tmp_path):
    films = []
    for late in (False, True):
        s, x = P.Scene(fps=10), solid()
        s.add(x)
        if late:
            s.wait(.1)
        x.set_color(P.RED).set_opacity(.5)
        s.wait(.2 if not late else .1)
        films.append(film(pld_ir, tmp_path, s, f"film{late}"))
    a, b = (e.node("x", 1)["properties"] for e in films)
    for name in ("base_color", "opacity"):
        np.testing.assert_allclose(*([float.fromhex(v) for v in p[name]] for p in (a, b)), atol=1e-12)


def test_become_at_a_line_is_the_other_from_there_on(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    x, y = P.Square(1), P.Square(1.2, fill_opacity=1)
    s.add(x, y)
    s.wait(.2)
    x.become(P.Triangle(color=P.RED).shift(DOWN))
    assert tuple(np.round(x.get_center(), 6)) == tuple(np.round(P.Triangle().shift(DOWN).get_center(), 6))
    s.play(x.animate(run_time=.2).shift(RIGHT))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    t = P.Triangle().shift(DOWN).points
    np.testing.assert_allclose(look(ev, 2)[0][0], (*t[:, :2].min(0), *t[:, :2].max(0)), atol=1e-3)
    np.testing.assert_allclose(look(ev, 4)[0][0], (*(t + RIGHT)[:, :2].min(0), *(t + RIGHT)[:, :2].max(0)), atol=1e-3)


def test_a_tracker_is_set_and_follows_from_a_line_on(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    v, w, x = P.ValueTracker(1), P.ValueTracker(0), P.Dot(key="x")
    x.set_x(w.get_value())
    s.add(x, v)  # w is never on the stage
    s.wait(.2)
    w.set_value(3)
    s.wait(.1)
    w += 1
    s.wait(.1)
    w.set_value(2 * v.get_value())
    s.play(v.animate(run_time=.2).set_value(5))
    w.set_value(0)
    s.play(v.animate(run_time=.2).set_value(1))
    ev = film(pld_ir, tmp_path, s)
    np.testing.assert_allclose([ev.node("x", f)["world"] and _hex(ev.node("x", f)["world"])[12] for f in (0, 2, 3, 4, 6, 7)],
                               [0, 3, 4, 2, 0, 0], atol=1e-6)


# -- what follows from a line on ---------------------------------------------------------------------
LATER = {
    "nothing": lambda s, x, y: None, "a move": lambda s, x, y: s.play(x.animate(run_time=.2).shift(UP)),
    "a scale": lambda s, x, y: s.play(x.animate(run_time=.2).scale(2)), "a line": lambda s, x, y: x.shift(UP).rotate(.5),
    "a move of both": lambda s, x, y: s.play(x.animate(run_time=.2).shift(UP), y.animate(run_time=.2).shift(DOWN)),
    "a colour": lambda s, x, y: x.set_color(P.GREEN), "a fade": lambda s, x, y: s.play(P.FadeOut(x, shift=UP, run_time=.2)),
    "another": lambda s, x, y: x.always.next_to(y, DOWN), "an accent": lambda s, x, y: s.play(P.Indicate(x, run_time=.4)),
    "one that follows it": lambda s, x, y: s.add(P.Dot().next_to(x.live, UP)),
    "a replacement": lambda s, x, y: s.play(P.ReplacementTransform(x, P.Triangle().shift(DOWN), run_time=.2)),
}
BINDS = {"always": lambda x, y, v: x.always.next_to(y, UP), "set_x": lambda x, y, v: x.set_x(v.get_value()),
         "opacity": lambda x, y, v: x.set_opacity(.2 + .3 * v.get_value()),
         "sized first": lambda x, y, v: x.scale(2).always.move_to(y)}


@pytest.mark.parametrize("kind", ["square", "group", "arrow"])
@pytest.mark.parametrize("bind", BINDS)
@pytest.mark.parametrize("later", LATER)
def test_what_follows_from_a_line_on_goes_on_as_what_followed_from_the_start(kind, bind, later, pld_ir, tmp_path):
    films, refused = [], []
    for late in (False, True):
        s = P.Scene(fps=10)
        (x, y), v = pair(kind), P.ValueTracker(0)
        s.add(x, y, v)
        if late:
            s.wait(.1)
        BINDS[bind](x, y, v)
        if not late:
            s.wait(.1)
        s.play(y.animate(run_time=.2).shift(LEFT), v.animate(run_time=.2).set_value(1))
        try:
            LATER[later](s, x, y)
            s.play(y.animate(run_time=.2).shift(2 * UP), v.animate(run_time=.2).set_value(2))
            s.wait(.1)
            films.append(film(pld_ir, tmp_path, s, f"film{late}"))
        except NotImplementedError as e:
            refused.append(str(e))
    if refused:  # the one is refused as the other is
        assert len(refused) == 2 or (kind, bind) == ("arrow", "sized first"), refused  # its shape is a new one there
        return
    for f in range(1, len(films[0].frames)):
        same(look(films[0], f), look(films[1], f))


@pytest.mark.parametrize("fill", [P.RED, P.LinearGradient(P.RED, P.BLUE)], ids=["a colour", "a gradient"])
def test_a_shape_goes_where_a_live_object_is_from_a_line_on(fill, pld_ir, tmp_path):
    s = P.Scene(fps=10)
    x, y = P.Square(1, key="x").set_fill(fill, 1), P.Dot(LEFT)
    s.add(x, y)
    s.wait(.1)
    x.move_to(y.live)
    s.play(y.animate(run_time=.2).shift(UP))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    np.testing.assert_allclose([_hex(ev.node("x", f)["world"])[12:14] for f in (0, 1, 2, 3)], [(0, 0), (-1, 0), (-1, .5), (-1, 1)], atol=1e-6)
    assert ev.node("x", 0)["properties"].keys() == ev.node("x", 3)["properties"].keys()


# -- a turn, a size and a place by a value, from a line on ---------------------------------------------
BY_VALUE = {
    "turn": lambda x, v: x.rotate(.5 + .3 * v), "turn about": lambda x, v: x.rotate(.5 + .3 * v, about_point=(.5, -.3 + .4 * v, 0)),
    "turn about an edge": lambda x, v: x.rotate(.3 * v, about_edge=LEFT), "size": lambda x, v: x.scale(1.2 + .1 * v),
    "size about": lambda x, v: x.scale(1.2 + .1 * v, about_point=(.5, v / 5, 0)), "stretch": lambda x, v: x.stretch(1.2 + .1 * v, 0),
    "width": lambda x, v: x.set_width(1.2 + .1 * v), "place": lambda x, v: x.shift((v / 2, -.3, 0)), "x": lambda x, v: x.set_x(v),
    "two": lambda x, v: x.rotate(.3 * v).shift((0, v, 0)).rotate(-.2 * v, about_point=(0, 0, 0)),
}
BEFORE = {"nothing": lambda x: x, "turned": lambda x: x.rotate(.4), "moved": lambda x: x.shift((.4, .2, 0)), "sized": lambda x: x.scale(1.4)}


@pytest.mark.parametrize("kind", by_value.KINDS)
@pytest.mark.parametrize("edit", BY_VALUE)
@pytest.mark.parametrize("before", BEFORE)
def test_a_value_from_a_line_on_says_what_its_number_says(kind, edit, before, pld_ir, tmp_path):
    """The number the value has at a frame, given to the points of the same thing before any play, is the oracle."""
    s, k = P.Scene(fps=10), P.ValueTracker(by_value.AT[0])
    x = by_value.key(by_value.KINDS[kind](), "x")
    s.add(k, x)
    s.wait(.1)
    BEFORE[before](x)
    shape = kind == "arrow" and edit in ("size", "size about", "width")  # its head keeps its size
    try:
        BY_VALUE[edit](x, k.value)
        for v in by_value.AT[1:]:
            s.play(k.animate(run_time=.1).set_value(v))
        s.wait(.1)
        ev = film(pld_ir, tmp_path, s)
    except (NotImplementedError, TypeError) as e:
        assert shape and "only a shape made so follows one" in str(e), e
        return
    assert not shape
    for frame, v in enumerate(by_value.AT, 1):
        want = BY_VALUE[edit](BEFORE[before](by_value.KINDS[kind]()), v)
        still = film(pld_ir, tmp_path, by_value.still(want), "still")
        if kind == "arrow":  # a line that sizes one draws it anew
            same(look(ev, frame), look(still, 0))
            continue
        for a, b in zip(by_value.drawn(ev, x, frame), by_value.drawn(still, want, 0), strict=True):
            np.testing.assert_allclose(a[:, :2], b[:, :2], atol=1e-5, err_msg=f"at {v}")


@pytest.mark.parametrize("edit", BY_VALUE)
@pytest.mark.parametrize("before", ["nothing", "turned", "turned by a play", "sized by a play"])
def test_a_value_from_a_line_on_after_a_change_of_shape(edit, before, pld_ir, tmp_path):
    """As above, of an object that took another shape: the number, given to the shape it took."""
    s, k = P.Scene(fps=10), P.ValueTracker(by_value.AT[0])
    x, target = P.Triangle(), P.Rectangle(width=2, height=.7).rotate(.3).shift((.4, -.2, 0))
    s.add(k, x)
    s.play(P.Transform(x, target), run_time=.1)
    now = target.copy()
    for m in (x, now):
        if before == "turned":
            m.rotate(.4)
        elif "play" in before and m is x:
            s.play(P.Rotate(m, .6) if "turned" in before else m.animate.scale(1.5), run_time=.1)
        elif "play" in before:
            m.rotate(.6) if "turned" in before else m.scale(1.5)
    BY_VALUE[edit](x, k.value)
    for v in by_value.AT[1:]:
        s.play(k.animate(run_time=.1).set_value(v))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    first = 1 + ("play" in before)
    for frame, v in enumerate(by_value.AT, first):
        want = BY_VALUE[edit](now.copy(), v)
        corners = want.points[:, :2]
        np.testing.assert_allclose(look(ev, frame)[0][0], (*corners.min(0), *corners.max(0)), atol=2e-3, err_msg=f"at {v}")


GOES_ON = {
    "to": lambda s, x, at, by: s.play(x.animate.move_to(at), run_time=.2), "shift": lambda s, x, at, by: s.play(x.animate.shift(at), run_time=.2),
    "turn": lambda s, x, at, by: s.play(P.Rotate(x, by), run_time=.2), "size": lambda s, x, at, by: s.play(x.animate.scale(1 + by / 4), run_time=.2),
    "turn about": lambda s, x, at, by: s.play(P.Rotate(x, by, about_point=at), run_time=.2),
    "turn and shift": lambda s, x, at, by: s.play(x.animate.rotate(by).shift(at), run_time=.2),
    "along": lambda s, x, at, by: s.play(P.MoveAlongPath(x, P.Line((0, 0, 0), at)), run_time=.2),
    "a line's to": lambda s, x, at, by: x.move_to(at), "a line's turn": lambda s, x, at, by: x.rotate(by),
    "a line's turn about": lambda s, x, at, by: x.rotate(by, about_point=at), "a line's size": lambda s, x, at, by: x.scale(1 + by / 4),
    "a line's next_to": lambda s, x, at, by: x.next_to(P.Dot(at), UP),
}


@pytest.mark.parametrize("kind", by_value.KINDS)
@pytest.mark.parametrize("seed", range(8))
def test_what_a_value_places_from_a_line_on_plays_and_edits_as_its_number_does(kind, seed, pld_ir, tmp_path):
    films = []
    for given in (lambda k: k.value, lambda k: by_value.AT[0]):
        rng = np.random.default_rng([seed, list(by_value.KINDS).index(kind)])
        s, k = P.Scene(fps=10), P.ValueTracker(by_value.AT[0])
        x = by_value.KINDS[kind]()
        g = (P.VGroup if isinstance(x, P.VMobject) else P.Group)(x, P.Dot((1, 1, 0)))
        s.add(k, g)
        s.wait(.1)
        for name in rng.permutation(["turn", "place", "size"][:3 - (kind == "arrow")])[:2]:
            about = (None, (*np.round(rng.uniform(-1, 1, 2), 2), 0))[rng.integers(2)]
            {"turn": lambda: x.rotate(.3 + given(k), about_point=about), "place": lambda: x.shift((given(k) / 2, .3, 0)),
             "size": lambda: x.scale(1.2 + .2 * given(k), about_point=about)}[name]()
        for name in rng.choice([n for n in GOES_ON if kind != "arrow" or "size" not in n], 4):
            of = g if rng.random() < .3 else x
            GOES_ON[name](s, of, (*np.round(rng.uniform(-2, 2, 2), 2), 0), float(np.round(rng.uniform(-1.5, 1.5), 2)))
            s.wait(.1)
        s.add(P.Dot(x.get_corner(UR)), P.Dot(g.get_center()))  # what is read is where it stands
        s.wait(.1)
        films.append(film(pld_ir, tmp_path, s, f"film{len(films)}"))
    for f in range(len(films[0].frames)):
        boxes = [np.array(sorted(np.round(np.asarray(b, float), 4).tolist() for b, _ in look(e, f))) for e in films]
        np.testing.assert_allclose(boxes[0], boxes[1], atol=5e-4, err_msg=f"frame {f}")


def test_a_groups_trackers_change_at_a_line(pld_ir, tmp_path):
    s, v, w = P.Scene(fps=10), P.ValueTracker(1), P.ValueTracker(2)
    g = P.VGroup(P.Square(1, key="x"), v)
    s.add(g)
    s.wait(.1)
    g.add(w)
    assert g.trackers == (v, w) and len(g) == 1 and g.copy().trackers != ()
    g[0].set_x(w.get_value())
    s.play(w.animate(run_time=.2).set_value(4))
    g.remove(v)
    assert g.trackers == (w,)
    s.play(g.animate(run_time=.1).shift(UP))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    np.testing.assert_allclose([look(ev, f)[0][0][:2] for f in (0, 1, 2, 3)], [(-.5, -.5), (1.5, -.5), (2.5, -.5), (3.5, -.5)], atol=1e-5)


def test_what_follows_something_changes_shape_where_that_puts_it(pld_ir, tmp_path):
    """The outline changes about its middle, and the place stays the value's, before, while and after."""
    for late in (False, True):
        s = P.Scene(fps=10)
        x, y = pair("square")
        s.add(x, y)
        if late:
            s.wait(.1)
        x.always.next_to(y, UP, buff=0)
        if not late:
            s.wait(.1)
        s.play(P.Transform(x, P.Square(2).shift(2 * DOWN), run_time=.2), y.animate(run_time=.2).shift(LEFT))
        s.play(y.animate(run_time=.2).shift(LEFT))
        ev = film(pld_ir, tmp_path, s)
        for f, left, wide in ((1, 3, .5), (2, 2.5, .75), (3, 2, 1), (4, 1.5, 1)):
            np.testing.assert_allclose(look(ev, f)[0][0], (left - wide, .1 - wide, left + wide, .1 + wide), atol=2e-3)


def test_what_took_another_shape_follows_from_a_line_on(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    x, y = pair("square")
    s.add(x, y)
    s.play(P.Transform(x, P.Triangle(), run_time=.2))
    x.always.next_to(y, UP, buff=0)
    s.play(y.animate(run_time=.2).shift(LEFT))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    for f in (2, 4):
        (x0, y0, x1, _), (u0, _, u1, top) = look(ev, f)[0][0], look(ev, f)[1][0]
        assert x0 + x1 == pytest.approx(u0 + u1, abs=1e-3) and y0 == pytest.approx(top, abs=1e-3)
    s, v = P.Scene(fps=10), P.ValueTracker(.2)
    s.add(x := P.Square(fill_opacity=1), v)
    s.play(P.Transform(x, P.VGroup(P.Circle(fill_opacity=.5), P.Dot()), run_time=.2))
    with pytest.raises(NotImplementedError, match="of other parts.*ReplacementTransform"):
        x.set_opacity(v.get_value())
    s.play(P.Transform(x, P.Circle(), run_time=.1))
    x.set_opacity(v.get_value())
    s.play(v.animate(run_time=.2).set_value(.6))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    for f, want in ((3, .2), (4, .4), (5, .6)):
        assert [paint[7] for _, paint in look(ev, f)] == pytest.approx([want], abs=1e-6)


# -- the scene's lists, the camera, areas ---------------------------------------------------------------
def order(ev, frame) -> str:
    return "".join(k for k in sorted((k for k in ev.drawn(frame) if k), key=lambda k: paint_key(ev.node(k, frame))))


def test_the_scenes_lists_at_lines(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c = (P.Square(key=k, fill_opacity=1) for k in "abc")
    s.add(a, b)
    want = []

    def then(order, *foreground):
        s.wait(.1)
        want.append(order)
        assert s.foreground_mobjects == list(foreground)

    then("ab")
    s.add(c), then("abc")
    s.bring_to_front(a), then("bca")
    s.bring_to_back(c), then("cba")
    s.add_foreground_mobject(b), then("cab", b)
    s.add(a, c), then("acb", b)
    s.remove_foreground_mobject(b), then("acb")
    s.remove(c), then("ab")
    s.replace(a, c), then("cb")
    s.clear(), then("")
    s.add(b), then("b")
    ev = film(pld_ir, tmp_path, s)
    assert [order(ev, f) for f in range(len(want))] == want


def test_the_cameras_frame_at_a_line(pld_ir, tmp_path):
    made = []
    for how in ("line", "play", "do"):
        s = P.Scene(fps=10, key="s")
        x, f = P.Square(), s.camera.frame
        s.add(x)
        s.wait(.2)
        if how == "line":
            f.move_to(2 * RIGHT), f.set_width(5)
        else:
            for name, given in (("move_to", 2 * RIGHT), ("set_width", 5)):
                s.play(getattr(f.animate(run_time=0), name)(given) if how == "play" else Do(getattr(f, name), given))
        assert f.get_width() == pytest.approx(5) and f.get_center()[0] == pytest.approx(2)
        s.wait(.2)
        made.append([[n["world"] for n in frame.values() if "world" in n] for frame in film(pld_ir, tmp_path, s, how).frames])
    assert made[0] == made[1] == made[2] and made[0][1] != made[0][2]


# -- members ----------------------------------------------------------------------------------------------
def test_a_play_takes_a_groups_members_as_they_are_at_its_line(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c = (P.Square(.5, key=k) for k in "abc")
    g = P.VGroup(a, b)
    s.add(g)
    s.play(g.animate(run_time=.1).shift(UP))
    g.add(c)
    s.play(g.animate(run_time=.1).shift(UP))
    g.remove(a)
    s.play(g.animate(run_time=.1).shift(UP))
    g.submobjects = [a]
    s.play(g.animate(run_time=.1).shift(UP))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    assert [order(ev, f) for f in range(5)] == ["ab", "abc", "bc", "a", "a"]
    for k, ys in {"a": {0: 0, 1: 1, 2: 2, 3: 2, 4: 3}, "b": {1: 1, 2: 2, 3: 3}, "c": {1: 0, 2: 1, 3: 2}}.items():
        for f, y in ys.items():
            if k in order(ev, f):
                assert ev.points(k, f)[:, 1].mean() == pytest.approx(y, abs=1e-6), (k, f)


def test_an_updater_that_reads_a_group_reads_the_members_it_has_then(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b = P.Square(1), P.Square(1).shift(4 * RIGHT)
    g, x = P.VGroup(a), P.Dot(key="x")
    x.add_updater(lambda m: m.set_x(g.get_center()[0]))
    s.add(g, x)
    s.wait(.2)
    g.add(b)
    s.wait(.2)
    g.remove(a)
    s.wait(.2)
    ev = film(pld_ir, tmp_path, s)
    np.testing.assert_allclose([ev.points("x", f)[:, 0].min() / 2 + ev.points("x", f)[:, 0].max() / 2 for f in range(6)],
                               [0, 0, 0, 2, 2, 4], atol=1e-6)  # an updater writes from the frame after its line


def test_what_follows_a_group_follows_the_members_it_has_then(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b = P.Square(1), P.Square(1).shift(4 * RIGHT)
    g, x, y, t = P.VGroup(a), P.Dot(key="x"), P.Dot(key="y"), P.ValueTracker(0)
    x.always.move_to(g)
    t.set_value(g.live.width)
    y.set_x(t.get_value())
    s.add(g, x, y)
    s.wait(.1)
    g.add(b)
    s.wait(.1)
    a.shift(RIGHT)
    s.wait(.1)
    g.remove(a)
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    np.testing.assert_allclose([[ev.points(k, f)[:, 0].min() / 2 + ev.points(k, f)[:, 0].max() / 2 for f in range(4)]
                                for k in "xy"], [[0, 2, 2.5, 4], [1, 5, 4, 1]], atol=1e-3)
    s = P.Scene()
    s.add(g := P.VGroup(P.Square()), P.SurroundingRectangle(g.live))
    s.wait()
    with pytest.raises(DiagnosticError, match=r"the shape of <SurroundingRectangle> follows its box.*visible = False"):
        g.add(P.Dot())


def test_a_line_draws_each_member_of_a_group_anew_in_its_own_place(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b, c = P.Square(1, key="a"), P.Square(1.2, key="b"), P.Square(1.4, key="c")
    s.add(a, b, c)
    s.wait(.1)
    P.VGroup(a, c).rotate(.5).stretch(2, 0)
    s.wait(.1)
    a.set_z_index(1)
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    wide = [[round(float(x1 - x0), 2) for (x0, _, x1, _), _ in look(ev, f)] for f in range(3)]
    assert wide[0] == [1., 1.2, 1.4] and wide[1][1] == 1.2 and wide[1][0] < wide[1][2]
    assert wide[2] == [wide[1][1], wide[1][2], wide[1][0]]


def test_an_object_knows_the_parts_a_line_gave_it_by_their_names(pld_ir, tmp_path):
    s, chart = P.Scene(fps=10), P.BarChart([1, 2, 3], y_range=(0, 5, 1), numbers=False)
    line = P.NumberLine((0, 2, 1))
    s.add(chart, line)
    s.wait(.1)
    chart.change_bar_values([3, 2, 1])
    assert chart.bars is chart.submobjects[-1]
    chart.bars[0].node.key = "first"
    chart.bars[0].set_color(P.RED)
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    assert not ev.visible("first", 0) and ev.visible("first", 1)
    np.testing.assert_allclose(ev.prop("first", "fill_color", 1)[:3], P.RED[:3], atol=1e-5)


@pytest.mark.parametrize("before", [True, False])
def test_a_copy_knows_the_names_a_line_gave(before):
    s, x = P.Scene(fps=10), P.SampleSpace()
    s.add(x)
    if before:
        s.play(x.animate.shift(RIGHT))
    else:
        s.wait(1)
    x.divide_vertically(.5)
    x.said = "this"
    s.play(x.animate.shift(UP))
    y = x.copy()
    assert y.vertical_parts is y.submobjects[0] is not x.vertical_parts and y.said == "this"
    np.testing.assert_allclose(y[0].get_center(), [-.75 + before, 1, 0], atol=1e-6)


def test_what_a_value_brings_along_at_a_line_joins(pld_ir, tmp_path):
    s, x, v = P.Scene(fps=10), P.SampleSpace(), P.ValueTracker(.5)
    s.add(v, x)
    s.wait(.1)
    x.divide_horizontally(v.value)
    x[0].node.key = "part"
    s.play(v.animate(run_time=.1).set_value(1))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    np.testing.assert_allclose([np.ptp(ev.points("part", f)[:, 1]) for f in (1, 2)], [1.5, 3], atol=1e-5)
    assert not ev.visible("part", 0)


def test_an_object_drawn_as_one_takes_more_parts_at_a_line(pld_ir, tmp_path):
    ends = []
    for late in (True, False):
        s = P.Scene(fps=10)
        x = {k: P.Square(w, key=k).shift(at) for k, w, at in (("a", 1, LEFT), ("b", 1.2, RIGHT), ("c", .5, 2 * UP), ("d", .7, 3 * UP))}
        k = P.Layer(x["a"], x["b"])
        s.add(k)

        def more():
            k.add(x["c"])
            k.insert(1, x["d"])
            k.remove(x["a"])

        if not late:
            more()
        s.wait(.1)
        if late:
            more()
        s.wait(.1)
        s.play(k.animate(run_time=.1).shift(DOWN))
        k.rotate(.5).scale(1.2)
        s.wait(.1)
        ev = film(pld_ir, tmp_path, s, f"late{late}")
        ends.append([look(ev, f) for f in range(1, len(ev.frames))])
        if late:
            assert [round(float(x1 - x0), 2) for (x0, _, x1, _), _ in look(ev, 0)] == [1., 1.2]
            assert [round(float(x1 - x0), 2) for (x0, _, x1, _), _ in look(ev, 1)] == [.7, 1.2, .5]
    assert len(ends[0]) == len(ends[1])
    for one, other in zip(*ends):
        same(one, other)


@pytest.mark.parametrize("edit, said", [
    (lambda k, x: k.add(x["c"]), r"\.add: <Square key='c'>.*was in the film before this line, by itself.*x\.copy\(\)"),
    (lambda k, x: k.add(x["in a layer"]), r"\.add: <Square key='d'>.*is or was a part of <Layer.*x\.copy\(\)"),
    (lambda k, x: (k.remove(x["a"]), k.add(x["a"])), r"\.add: <Square key='a'>.*is or was a part of <Layer.*x\.copy\(\)"),
    (lambda k, x: k.sort(), r"<Layer>.*drawn as one.*x\.add\(y\)"), (lambda k, x: k.shuffle(), r"<Layer>.*drawn as one"),
    (lambda k, x: setattr(k, "submobjects", [x["a"]]), r"<Layer>.*drawn as one"),
    (lambda k, x: x["group"].add(P.Dot()), r"<Layer>.*drawn as one")],
    ids=["shown before", "another's", "taken out before", "sort", "shuffle", "submobjects", "a group in it"])
def test_what_an_object_drawn_as_one_cant_do_at_a_line(edit, said):
    s = P.Scene(fps=10)
    x = {k: P.Square(1, key=k) for k in "abcd"}
    x["in a layer"], x["group"] = x["d"], P.VGroup(x["b"])
    k = P.Layer(x["a"], x["group"])
    s.add(k, x["c"], P.Layer(x["d"]))
    s.wait(.1)
    with pytest.raises(DiagnosticError, match=rf"SCENE_EDIT_AFTER_PLAY: .*{said}"):
        edit(k, x)


def test_a_layouts_items_at_a_line_are_its_pose():
    made = []
    for line in (True, False):
        s = P.Scene(fps=10, key="s")
        a, b, n = (P.Square(1, key=k) for k in "abn")
        row = P.Flex(a, b, gap=.5)
        s.add(row)
        s.wait(.2)
        row.insert(1, n) if line else s.play(row.animate(run_time=0).insert(1, n)); row.remove(a) if line else s.play(row.animate(run_time=0).remove(a))
        s.wait(.1)
        made.append(s.to_wire())
    assert made[0] == made[1]


# -- updaters ----------------------------------------------------------------------------------------------
def test_an_updater_is_attached_and_taken_off_at_its_line(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    x, y = P.Dot(key="x"), P.Square(1)
    s.add(x, y)

    def go():
        s.play(y.animate(run_time=.2).shift(RIGHT))

    go()
    x.add_updater(f := lambda m: m.set_x(y.get_x()))
    go()
    x.suspend_updating()
    go()
    x.resume_updating()
    go()
    x.remove_updater(f)
    go()
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    np.testing.assert_allclose([_hex(ev.node("x", f)["world"])[12] + ev.points("x", f)[:, 0].mean() * 0 for f in (2, 4, 6, 8, 10)]
                               if False else [round(float(ev.points("x", f)[:, 0].min() + ev.points("x", f)[:, 0].max()) / 2, 3)
                                              for f in (1, 4, 6, 8, 10)], [0, 2, 2, 4, 4], atol=1e-3)


# -- Do --------------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("edit", ["shift", "next_to", "set_x", "scale", "rotate", "stretch", "set_color", "set_opacity", "z_index",
                                  "set_order", "gradient", "apply_function", "always", "a value", "become"])
@pytest.mark.parametrize("where", ["alone", "sequential", "parallel"])
def test_do_of_a_method_is_the_line_at_its_place(edit, where, pld_ir, tmp_path):
    def call(x, y):
        return {"shift": (x.shift, UP), "next_to": (x.next_to, y, UP), "set_x": (x.set_x, 2), "scale": (x.scale, 2),
                "rotate": (x.rotate, 1), "stretch": (x.stretch, 2, 0), "set_color": (x.set_color, P.RED),
                "set_opacity": (x.set_opacity, .3), "z_index": (x.set_z_index, 3), "set_order": (x.set_order, "front"),
                "gradient": (x.set_color_by_gradient, P.RED, P.BLUE), "always": (x.always.next_to, y, UP),
                "apply_function": (x.apply_function, lambda p: p * [2, 1, 1]), "a value": (x.set_x, y.live.get_x()),
                "become": (x.become, P.Triangle())}[edit]

    films = []
    for do in (False, True):
        s = P.Scene(fps=10)
        x, y = pair("square")
        s.add(x, y)
        up, down = y.animate(run_time=.2).shift(UP), y.animate(run_time=.2).shift(DOWN)
        if not do or where == "alone":
            s.play(up)
            fn, *given = call(x, y)
            s.play(Do(fn, *given)) if do else fn(*given)
            s.play(down)
        else:
            fn, *given = call(x, y)
            s.play(Sequential(up, Do(fn, *given), down) if where == "sequential" else
                   P.Parallel(Sequential(up, down), Do(fn, *given).at(.2)))
        s.wait(.1)
        films.append(film(pld_ir, tmp_path, s, f"film{do}"))
    for f in range(len(films[0].frames)):
        same(look(films[0], f), look(films[1], f))


def test_do_in_a_script_that_sets_its_timeline(pld_ir, tmp_path):
    s = P.Scene(fps=10)
    a, b = (P.Square(key=k, fill_opacity=1) for k in "ab")
    s.add(a, b)
    s.timeline = Sequential(Wait(.1), Do(a.set, visible=False), Wait(.1), Do(a.set, visible=True), Do(a.set_z_index, 3),
                            Wait(.1), Do(s.remove, b), Do(a.shift, UP), Wait(.1))
    ev = film(pld_ir, tmp_path, s)
    assert [order(ev, f) for f in range(4)] == ["ab", "b", "ba", "a"]
    assert ev.points("a", 3)[:, 1].mean() == pytest.approx(1, abs=1e-6)


def test_do_that_cannot_be_made_inside_a_play_is_refused_by_name():
    s = P.Scene(fps=10)
    x, g = P.Square(), P.VGroup(P.Dot())
    s.add(x, g)
    s.wait(.1)
    with pytest.raises(NotImplementedError, match=r"Do\(add\).*members.*`x\.add\(\.\.\.\)` on a line of its own"):
        Do(g.add, P.Dot())
    s.play(Sequential(x.animate.shift(UP), Do(x.apply_function, lambda p: 2 * p)))
    with pytest.raises(DiagnosticError, match=r"Do\(apply_function\).*changes <Square.*before that.*on a line of its own"):
        s.to_wire()


def test_do_of_a_function_stays_what_a_callback_reads():
    s = P.Scene(fps=10)
    x = P.Square()
    s.add(x)
    assert type(Do(lambda: None)) is type(Do(x.get_center)) is Do
    s.play(Do(lambda: None))
    with pytest.raises(UpdaterRefused, match="changes nothing any updater of this scene reads"):
        s.to_wire()


# -- where a line has no moment ---------------------------------------------------------------------------
def test_a_script_that_sets_its_timeline_has_no_lines():
    x = P.Square()
    s = P.Scene()
    s.add(x)
    s.timeline = Sequential(P.FadeIn(x))
    with pytest.raises(DiagnosticError, match=r"BASE_EDIT_AFTER_TIMELINE.*sets `scene\.timeline`.*`Do\(mob\.shift, \.\.\.\)`"):
        x.shift(UP)


@pytest.mark.parametrize("edit", [lambda s, x, g: x.shift(UP), lambda s, x, g: g.add(P.Dot()), lambda s, x, g: s.remove(x),
                                  lambda s, x, g: x.add_updater(lambda m: m), lambda s, x, g: s.camera.frame.shift(UP)])
def test_a_line_after_the_film_is_handed_over_says_so(edit):
    x, g = P.Square(), P.VGroup(P.Dot())
    s = P.Scene()
    s.add(x, g)
    s.wait(.1)
    s.to_wire()
    with pytest.raises(DiagnosticError, match="hand(ed|-over).*"):
        edit(s, x, g)


# -- at random --------------------------------------------------------------------------------------------------
SIZES = dict(zip("abcd", (1., .5, 1.5, .8)))


class Numbers:
    """The film's objects as numbers, worked out line by line without the package."""

    def __init__(self):
        self.points = {k: np.array([[1, 1], [-1, 1], [-1, -1], [1, -1]]) * r / 2 for k, r in SIZES.items()}
        self.paint = {k: [1., 1.] for k in SIZES}  # its fill's opacity, its stroke's
        self.shown, self.members = set(SIZES), ["a", "b"]
        self.follows = {}  # key: (whom, what its place does of the other's place, plus this much)

    def at(self, k):
        if k not in self.follows:
            return self.points[k]
        other, does, by = self.follows[k]
        return self.points[k] - middle([self.points[k]]) + does @ middle([self.at(other)]) + by

    def move(self, keys, fn, stays=(False, False)) -> None:
        """`stays`: along an axis where an object's place is said outright, it no longer follows. None for a group:
        it moves what it finds, the place a follower has, whatever that will be; and one that follows another of
        its members goes with that one, as far from it as before."""
        new, went = {k: fn(self.at(k)) for k in keys}, {}
        for k in keys & self.follows.keys():
            other, does, by = self.follows[k]
            if stays is not None:
                does = np.where(np.array(stays)[:, None], 0, does)
            elif other in keys:
                went[k] = other, does, np.where(does.any(1), by, middle([new[k]]))
                continue
            else:
                does = (fn(np.eye(2)) - fn(np.zeros((2, 2)))).T @ does
            self.follows[k] = other, does, middle([new[k]]) - does @ middle([new[other] if other in keys else self.at(other)])
        self.points.update(new)
        self.follows.update(went)

    def picture(self) -> list:
        return [([*self.at(k).min(0), *self.at(k).max(0)], tuple(self.paint[k])) for k in sorted(self.shown)]


def middle(points):
    p = np.concatenate(points)
    return (p.min(0) + p.max(0)) / 2


def steps(rng, n=22) -> list:
    """A script: each step a line, a play or a wait, with all it is given."""
    out = []
    for _ in range(n):
        whom = rng.choice("abcdgg")
        by, how = [rng.randint(-3, 3) / 2, rng.randint(-2, 2) / 2], rng.choice(("line", "line", "line", "play"))
        what = rng.choice(("shift", "scale", "turn", "place", "x", "beside", "fade", "fill", "stretch"))
        k = rng.random()
        if k < .75:
            out.append((how, whom, what, {"scale": rng.choice((.5, 2.)), "beside": rng.choice("abcd"),
                                          "fade": rng.choice((.25, .5)), "fill": rng.choice((.25, .5))}.get(what, by)))
        else:
            out.append((rng.choice(("wait", "member", "visible", "follow")), rng.choice("abcd"), None, rng.choice("abcd")))
    return out


def run(script, pld_ir, tmp_path) -> None:
    """The script's film against the numbers, at the start of every play and at the end."""
    s, o = P.Scene(fps=10), Numbers()
    mob = {k: P.Square(r, key=k, fill_opacity=1) for k, r in SIZES.items()}
    group, want, frame = P.VGroup(mob["a"], mob["b"]), [], 0
    s.add(*mob.values())
    s.wait(.1)
    frame = 1

    def edit(x, its, what, given) -> None:
        mid, group = middle([o.at(k) for k in its]), whom == "g"
        if what == "shift":
            o.move(its, lambda p: p + given, None if group else (False, False)), x.shift([*given, 0])
        elif what == "scale":
            o.move(its, lambda p: (p - mid) * given + mid, None if group else (False, False)), x.scale(given)
        elif what == "stretch":
            o.move(its, lambda p: (p - mid) * [2, 1] + mid), x.stretch(2, 0)
        elif what == "turn":
            o.move(its, lambda p: (p - mid) @ [[0, 1], [-1, 0]] + mid, None if group else (False, False)), x.rotate(np.pi / 2)
        elif what == "place":
            o.move(its, lambda p: p - mid + given, None if group else (True, True)), x.move_to([*given, 0])
        elif what == "x":
            o.move(its, lambda p: p + [given[0] - mid[0], 0], None if group else (True, False)), x.set_x(given[0])
        elif what == "beside":
            (x0, y0), other = np.concatenate([o.at(k) for k in its]).min(0), o.at(given)
            o.move(its, lambda p: p + [middle([other])[0] - mid[0], other.max(0)[1] - y0]), x.next_to(mob[given], UP, buff=0)
        else:
            for k in its:
                o.paint[k] = [given, given if what == "fade" else o.paint[k][1]]
            x.set_opacity(given) if what == "fade" else x.set_fill(opacity=given)

    for how, whom, what, given in script:
        its = list(o.members) if whom == "g" else [whom]
        moved = o.follows.keys() & set(its)
        if how in ("line", "play"):
            if not its or what == "stretch" and (how == "play" or moved) or what == "beside" and (
                    given in its or moved or given in o.follows):
                continue
            x, was = group if whom == "g" else mob[whom], o.picture()
            chain = x if how == "line" else x.animate(run_time=.2)
            edit(chain, its, what, given)
            if how == "play":
                want.append((frame, was))
                s.play(chain)
                frame += 2
        elif how == "wait":
            want.append((frame, o.picture()))
            s.wait(.1)
            frame += 1
        elif how == "member":
            o.members.remove(whom) if whom in o.members else o.members.append(whom)
            group.add(mob[whom]) if whom in o.members else group.remove(mob[whom])
        elif how == "visible":
            o.shown ^= {whom}
            mob[whom].visible = whom in o.shown
        elif given != whom and given not in o.follows and all(other != whom for other, *_ in o.follows.values()):
            o.follows[whom] = given, np.eye(2), np.zeros(2)
            mob[whom].always.move_to(mob[given])
    want.append((frame, o.picture()))
    s.wait(.1)
    ev = film(pld_ir, tmp_path, s)
    for f, shot in want:
        drawn = look(ev, f)
        assert len(drawn) == len(shot), f"frame {f}: {drawn}, not {shot}"
        for box, paint in shot:  # what a line drew anew has no key of its own
            at = next((i for i, (b, p) in enumerate(drawn) if np.allclose(b, box, atol=2e-3)
                       and (not p or np.allclose((p[3], p[7]), paint, atol=1e-5))), None)
            assert at is not None, f"frame {f}: none of {drawn} is {box}, {paint}"
            drawn.pop(at)


@pytest.mark.parametrize("seed", range(40))
def test_random_scripts_against_numbers(seed, pld_ir, tmp_path):
    script = steps(random.Random(seed))
    with warnings.catch_warnings():
        warnings.simplefilter("ignore")
        try:
            run(script, pld_ir, tmp_path)
        except DiagnosticError as e:  # a turn of a group with what follows one of it along one axis alone
            assert "so the turn cannot be made of the two" in str(e), e


def test_a_copy_that_an_instant_keeps_has_an_outline_of_its_own():
    """Whatever the outline is made of; the object it is a copy of goes on by its own values."""
    from palladion.core import ExprPath, LinearPath, PathSwitch, Tracker
    from palladion.ir.schema_fb import PathVerb as V
    from palladion.timeline.mapped import _redraw

    t, other = Tracker().read("value"), Tracker().read("value")
    bent = LinearPath([V.MoveTo, V.LineTo], [(np.ones((2, 1)), [(t, 0.0)])])
    formed = ExprPath([V.MoveTo], [(t, 1.0)])
    for node in (bent, formed, PathSwitch([bent, formed])):
        mine, copy = node.points, node.copy()
        _redraw(copy, lambda values: tuple(other if v is t else v for v in values))
        assert any(v is t for v in mine) and all(a is b for a, b in zip(node.points, mine, strict=True))
        assert [v is other for v in copy.points] == [v is t for v in mine]


def test_a_group_moved_at_lines_is_written_in_a_size_and_a_time_that_grow_with_its_members() -> None:
    """Each member's step goes by the box of them all, which is written once for each line. Once for each member, the 300 of the
    workload took 51 MB and 84 s, and 1.3 MB and 16 s where they follow a value afterwards, on a Mac that takes 3 s for both now and
    where a slow machine of GitHub's takes 42."""
    film = runpy.run_path(str(Path(P.__file__).parents[2] / "perf/workloads/group_lines/scene.py"))["scene"]
    start = time.process_time()
    sizes = [len(film(300, followed).to_wire()) for followed in (False, True)]
    took = time.process_time() - start
    assert sizes[0] < 1.5e6 and sizes[1] < 2.5e6 and took < 80, (sizes, took)


def test_what_is_left_of_a_value_is_written_the_same_whatever_was_asked_before() -> None:
    from palladion import expr as X
    from palladion.timeline.mapped import _Sum

    a, b, c = (P.ValueTracker(k).node.read("value", captured=True) for k in range(3))
    one, two = a * b * c + X.minimum(b * a, c), c * a
    fresh, asked = _Sum(), _Sum()
    asked.left(two), asked.left(b * c)
    assert X.lift(asked.left(one)) is X.lift(fresh.left(one))
