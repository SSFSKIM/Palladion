"""An edit of a group in which one part follows another: what is drawn is what the same edit played leaves, and what
Manim draws, whose updater puts the part back where it follows."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401
from palladion.theme import constants as C, current_theme

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]


@pytest.fixture
def film(tmp_path, pld_ir):  # noqa: F811
    return lambda scene: _run(scene, tmp_path, pld_ir)


def boxes(ev, frame, keys="ab"):
    return np.array([[*ev.points(k, frame).min(0)[:2], *ev.points(k, frame).max(0)[:2]] for k in keys])


def ink(ev, text, frame) -> list:
    """The box of a text or an equation: its own ink's, where its node puts it."""
    w = np.array([float.fromhex(v) for v in ev.node(text.node.key, frame)["world"]]).reshape(4, 4).T
    p = np.array(text.ink_box()).reshape(2, 2) @ w[:2, :2].T + w[:2, 3]
    return [*p[0], *p[1]]


def pair(always=lambda b, a: b.always.next_to(a, P.RIGHT, buff=1)):
    a, b = P.Square(1, key="a").shift(P.LEFT), P.Rectangle(width=.5, height=.3, key="b").shift(P.UP)
    always(b, a)
    return P.VGroup(a, b)


FOLLOWS = {"beside": lambda b, a: b.always.next_to(a, P.RIGHT, buff=1),
           "as high": lambda b, a: b.always.set_y(a.live.get_y()),
           "as wide": lambda b, a: b.always.match_width(a)}
EDITS = {"shift": lambda g: g.shift(P.UP + P.RIGHT), "scale": lambda g: g.scale(.5),
         "scale about a point": lambda g: g.scale(.5, about_point=P.ORIGIN), "rotate": lambda g: g.rotate(.5),
         "half a turn": lambda g: g.rotate(P.PI), "flip": lambda g: g.flip(),
         "stretch": lambda g: g.stretch(2, 0), "move_to": lambda g: g.move_to(2 * P.UP), "center": lambda g: g.center(),
         "to_edge": lambda g: g.to_edge(P.LEFT), "next_to": lambda g: g.next_to(P.Dot(3 * P.RIGHT), P.DOWN),
         "set_height": lambda g: g.set_height(1.), "set_width": lambda g: g.set_width(4.),
         "scale_to_fit_height": lambda g: g.scale_to_fit_height(3.), "match_height": lambda g: g.match_height(P.Square(3.)),
         "match_width": lambda g: g.match_width(P.Square(3.)), "set_y": lambda g: g.set_y(2.),
         "stretch_to_fit_width": lambda g: g.stretch_to_fit_width(1.), "stretch_to_fit_height": lambda g: g.stretch_to_fit_height(3.),
         "align_to": lambda g: g.align_to(P.Square(3.), P.UL), "replace": lambda g: g.replace(P.Rectangle(width=3, height=5).shift(P.UL)),
         "replace, stretched": lambda g: g.replace(P.Rectangle(width=3, height=5).shift(P.UL), stretch=True),
         "surround": lambda g: g.surround(P.Rectangle(width=3, height=5).shift(P.UL))}


@pytest.mark.parametrize("edit", EDITS)
@pytest.mark.parametrize("follows", FOLLOWS)
def test_as_the_same_edit_played(film, follows, edit):
    drawn = []
    for played in (False, True):
        g, scene = pair(FOLLOWS[follows]), P.Scene(fps=10)
        scene.add(g)
        try:
            scene.play(EDITS[edit](g.animate)) if played else EDITS[edit](g)
        except NotImplementedError as e:
            drawn.append(str(e))
            continue
        scene.wait(.2)
        try:
            ev = film(scene)
        except Exception as e:  # noqa: BLE001
            drawn.append(str(e))
            continue
        last = len(ev.frames) - 1  # (a size that follows another is no mirrored one when a play flips it)
        drawn.append(boxes(ev, last) if follows == "as wide" else np.array([ev.points(k, last)[::4, :2] for k in "ab"]))
    before, after = drawn
    assert not isinstance(before, str) or isinstance(after, str), before
    if isinstance(before, str):
        assert "with an object it follows" in before
    elif not isinstance(after, str):
        np.testing.assert_allclose(before, after, atol=1e-4)


def test_it_is_put_where_it_is_said_to_be_once_it_has_another_size(film):
    scene = P.Scene(fps=10)
    scene.add(pair().scale(2).to_corner(P.DR, buff=.5))
    scene.wait(.2)
    got = boxes(film(scene), 0)
    x, y = current_theme().frame_x_radius, current_theme().frame_y_radius
    np.testing.assert_allclose([got[:, 2].max(), got[:, 1].min()], [x - .5, .5 - y], atol=1e-4)


@pytest.mark.parametrize("edit, across", [
    ("replace", 0), ("surround", 0), ("replace, stretched", 1), ("replace upwards", 1)])
@pytest.mark.parametrize("follows", FOLLOWS)
def test_it_stands_where_what_it_replaces_did(film, follows, edit, across):
    box = P.Rectangle(width=3., height=1.).shift(P.UL)
    g = pair(FOLLOWS[follows])
    {"replace": lambda: g.replace(box), "surround": lambda: g.surround(box, buff=.5),
     "replace, stretched": lambda: g.replace(box, stretch=True), "replace upwards": lambda: g.replace(box, dim_to_match=1)}[edit]()
    scene = P.Scene(fps=10)
    scene.add(g)
    scene.wait(.2)
    got = boxes(film(scene), 0)
    low, high = got[:, :2].min(0), got[:, 2:].max(0)
    np.testing.assert_allclose((low + high) / 2, [-1, 1], atol=1e-4)
    if follows != "beside" or across:  # what stands beside another keeps its distance, whatever the size
        np.testing.assert_allclose((high - low)[across], 3.5 if edit == "surround" else [3., 1.][across], atol=1e-4)


def test_it_follows_on(film):
    g = pair()
    g.scale(.5).shift(P.UP)
    scene = P.Scene(fps=10)
    scene.add(g)
    scene.play(g[0].animate.shift(P.DOWN + P.LEFT))
    ev = film(scene)
    now, then = boxes(ev, 0), boxes(ev, len(ev.frames) - 1)
    np.testing.assert_allclose(then - now, [[-1, -1] * 2] * 2, atol=1e-4)


def test_a_chain_of_followers_and_one_outside(film):
    a, b, c, d = (P.Square(.5, key=k) for k in "abcd")
    b.always.next_to(a, P.RIGHT)
    c.always.next_to(b, P.RIGHT)
    d.always.next_to(c, P.RIGHT)
    P.VGroup(a, c, d).shift(P.UP)  # b is no part of it, and goes along with a
    scene = P.Scene(fps=10)
    scene.add(a, b, c, d)
    scene.wait(.2)
    got = boxes(film(scene), 0, "abcd")
    np.testing.assert_allclose(got[:, 1], [.75] * 4, atol=1e-4)
    np.testing.assert_allclose(np.diff(got[:, 0]), [.75] * 3, atol=1e-4)


def test_what_follows_a_value_outside_keeps_it(film):
    t, a, b = P.ValueTracker(1.), P.Square(1, key="a"), P.Square(.5, key="b")
    a.set_x(t.value)
    b.always.next_to(a, P.UP, buff=.5)
    g = P.VGroup(a, b).scale(.5, about_point=P.ORIGIN).shift(P.UP)
    scene = P.Scene(fps=10)
    scene.add(g)
    scene.play(t.animate.set_value(3))
    ev = film(scene)
    now, then = boxes(ev, 0), boxes(ev, len(ev.frames) - 1)
    np.testing.assert_allclose(now[:, ::2].mean(axis=1), [.5, .5], atol=1e-4)
    np.testing.assert_allclose(then - now, [[1, 0] * 2] * 2, atol=1e-4)


def test_a_label_kept_beside_a_term_is_placed_in_an_area_with_its_equation(film):
    eq = P.MathTex("m", "=", "a^2", "+", "b^2", font_size=.8, key="a")
    label = P.Text("area", key="b").always.next_to(eq[2], P.DOWN)
    area = P.Area(-3, -2, 3, 2)
    g = area.place(P.VGroup(eq, label), align=P.UL)
    scene = P.Scene(fps=10)
    scene.add(g)
    scene.play(g.animate.shift(P.RIGHT))
    ev = film(scene)
    for frame, by in ((0, 0), (len(ev.frames) - 1, 1)):
        (x0, _, x1, y1), (u0, v0, u1, v1) = (ink(ev, h, frame) for h in g)
        np.testing.assert_allclose([min(x0, u0), max(y1, v1)], [by - 3, 2], atol=1e-4)
        assert (u0 + u1) / 2 == pytest.approx(eq[2].get_center()[0] + by, abs=1e-4)
        assert v1 == pytest.approx(eq[2].get_bottom()[1] - C.DEFAULT_MOBJECT_TO_MOBJECT_BUFFER, abs=.2)


def test_a_group_still_refuses_what_follows_a_value():
    t = P.ValueTracker(1.)
    g = P.VGroup(P.Square(1), P.Square(1).shift((t.value, 0, 0)))
    with pytest.raises(ValueError, match="no size to fit"):
        P.Area(-3, -2, 3, 2).place(g)


DRAWN = {"a line": lambda a, b: P.Line(a.live.get_center(), b.live.get_center(), key="l"),
         "between the edges": lambda a, b: P.Line(a.live.get_right(), b.live.get_left(), key="l"),
         "an outline": lambda a, b: P.Polygon(a.live.get_center(), b.live.get_center(), a.live.get_center() + 2 * P.UP, key="l"),
         "a frame": lambda a, b: P.SurroundingRectangle(a.live, buff=.1, key="l"),
         "a brace": lambda a, b: P.BraceBetweenPoints(a.live.get_center(), b.live.get_center(), key="l"),
         "an arrow": lambda a, b: P.Arrow([a.live.get_x(), a.live.get_y(), 0], [b.live.get_x(), b.live.get_y(), 0], key="l")}
CHANGES = {"shift": lambda g: g.shift(P.UP + P.RIGHT), "scale": lambda g: g.scale(.5), "stretch": lambda g: g.stretch(2, 1),
           "rotate": lambda g: g.rotate(.7, about_point=P.ORIGIN), "to_corner": lambda g: g.to_corner(P.DL)}


@pytest.mark.parametrize("change", CHANGES)
@pytest.mark.parametrize("shape", DRAWN)
def test_a_shape_drawn_from_others_of_its_group_goes_where_they_do(film, shape, change):
    """It is not moved a second time: it is what drawing it anew makes, where they have gone."""
    for how in ("before", "played", "again"):
        a, b, scene = P.Square(1., key="a").shift(2 * P.LEFT), P.Square(1., key="b"), P.Scene(fps=10)
        g = P.VGroup(a, b, DRAWN[shape](a, b))
        scene.add(g)
        CHANGES[change](g) if how == "before" else scene.play(CHANGES[change](g.animate))
        if how == "again":
            scene.play(a.animate.shift(P.UP))
            scene.play(P.Rotate(g, .3))
            scene.play(g.animate.shift(P.LEFT))
        scene.wait(.2)
        ev = film(scene)
        last = len(ev.frames) - 1
        a, b = (P.Polygon(*[[*p[:2], 0] for p in ev.points(k, last)[::4]], key=k) for k in "ab")
        scene = P.Scene(fps=10)
        scene.add(a, b, DRAWN[shape](a, b))
        scene.wait(.2)
        np.testing.assert_allclose(ev.points("l", last), film(scene).points("l", 0), atol=1e-3, err_msg=how)


def test_one_as_large_as_another_of_its_group_stands_by_itself(film):
    for played in (False, True):
        a, scene = P.Square(1., key="a"), P.Scene(fps=10)
        b = P.Rectangle(width=a.live.width, height=.2, key="b").shift(3 * P.RIGHT)
        g = P.VGroup(a, b)
        scene.add(g)
        scene.play(g.animate.scale(.5, about_point=P.ORIGIN)) if played else g.scale(.5, about_point=P.ORIGIN)
        scene.wait(.2)
        ev = film(scene)
        np.testing.assert_allclose(boxes(ev, len(ev.frames) - 1), [[-.25, -.25, .25, .25], [1.25, -.1, 1.75, .1]], atol=1e-4)


@pytest.mark.parametrize("played", [False, True])
def test_a_line_that_goes_only_part_of_the_way_is_refused(played):
    a, scene = P.Square(1.), P.Scene(fps=10)
    g = P.VGroup(a, P.Line(a.live.get_center(), 3 * P.RIGHT))
    scene.add(g)
    with pytest.raises(NotImplementedError, match="goes only part of the way with .* Draw all of it from objects of the group"):
        scene.play(g.animate.shift(P.UP)) if played else g.shift(P.UP)
        scene.to_wire()


def test_a_line_follows_on_one_axis(film):
    for played in (False, True):
        a, b, scene = P.Square(1., key="a"), P.Square(1., key="b").shift(2 * P.RIGHT), P.Scene(fps=10)
        g = P.VGroup(a, b, P.Line([a.live.get_x(), -1, 0], [b.live.get_x(), -1, 0], key="l"))
        scene.add(g)
        scene.play(g.animate.shift(P.UP + P.LEFT)) if played else g.shift(P.UP + P.LEFT)
        scene.wait(.2)
        ev = film(scene)
        np.testing.assert_allclose(boxes(ev, len(ev.frames) - 1, "l"), [[-1, 0, 1, 0]], atol=1e-4)


@pytest.mark.parametrize("animation", [
    lambda g: P.FadeIn(g, shift=P.UP), lambda g: P.GrowFromCenter(g), lambda g: P.SpinInFromNothing(g), lambda g: P.Indicate(g),
    lambda g: P.Wiggle(g), lambda g: P.MoveAlongPath(g, P.Line(P.ORIGIN, 2 * P.UP)), lambda g: P.ScaleInPlace(g, .5),
    lambda g: g.animate(lag_ratio=.3).shift(P.UP), lambda g: P.Parallel(g.animate.shift(P.UP), P.Rotate(g[0], 1.))])
def test_a_line_between_two_of_its_group_joins_them_at_every_frame(film, animation):
    a, b, scene = P.Square(1., key="a").shift(2 * P.LEFT), P.Square(1., key="b"), P.Scene(fps=10)
    g = P.VGroup(a, b, P.Line(a.live.get_center(), b.live.get_center(), key="l"))
    play = animation(g)
    if not isinstance(play, (P.FadeIn, P.GrowFromPoint)):  # these bring it
        scene.add(g)
    scene.play(play)
    ev = film(scene)
    for frame in range(len(ev.frames)):
        ends = ev.points("l", frame)[[0, -1]]
        np.testing.assert_allclose(ends, [ev.points(k, frame)[::4].mean(axis=0) for k in "ab"], atol=1e-3, err_msg=str(frame))


def between(a, b, key="l"):
    return P.Line(a.live.get_center(), b.live.get_center(), key=key)


@pytest.mark.parametrize("line", [False, True])
@pytest.mark.parametrize("shape, change", [
    (between, lambda x: x.animate.shift(P.UP)), (between, lambda x: x.animate.scale(.5)), (between, lambda x: P.Rotate(x, 1.)),
    (lambda a, b: P.SurroundingRectangle(a.live, key="l"), lambda x: x.animate.scale(2).shift(P.UP)),
    (lambda a, b: P.Circle(radius=b.live.get_x() - a.live.get_x(), key="l").shift(3 * P.RIGHT), None),
    (lambda a, b: P.Rectangle(width=a.live.width, height=.2, key="l").shift(2 * P.UP), None),
    (lambda a, b: P.Line(P.ORIGIN, a.live.get_center(), key="l"), "a")])
def test_a_shape_drawn_from_others_goes_back_with_its_group(film, shape, change, line):
    """A placement says where a thing is to be, not by how much it moves."""
    a, b, scene = P.Square(1., key="a").shift(2 * P.LEFT), P.Square(1., key="b"), P.Scene(fps=10)
    g = P.VGroup(a, b, shape(a, b))
    scene.add(g)
    home = g.placement
    scene.play(a.animate.shift(P.UP) if change == "a" else g.animate.shift(P.UP) if change is None else change(g[2]))
    if line:
        g.set(placement=home)
    else:
        scene.play(g.animate.set(placement=home))
    scene.wait(.2)
    ev = film(scene)
    for key in "abl":
        np.testing.assert_allclose(ev.points(key, len(ev.frames) - 1), ev.points(key, 0), atol=1e-4, err_msg=key)


@pytest.mark.parametrize("shape, move", [
    (lambda d: P.Line([d.live.get_x(), 0, 0], [0, 0, 0], key="l"), lambda g: g.shift(P.UP)),
    (lambda d: P.Line([d.live.get_x(), 0, 0], [0, 0, 0], key="l"), lambda g: g.to_edge(P.UP)),
    (lambda d: P.Circle(radius=d.live.get_y(), key="l"), lambda g: g.shift(P.RIGHT)),
    (lambda d: P.Circle(radius=d.live.get_x(), key="l"), lambda g: g.shift(P.UP))])
def test_a_shape_that_follows_on_an_axis_the_move_leaves_alone(film, shape, move):
    drawn = []
    for played in (False, True):
        d, scene = P.Dot(2 * P.RIGHT + P.UP, key="d"), P.Scene(fps=10)
        g = P.VGroup(d, shape(d))
        scene.add(g)
        scene.play(move(g.animate)) if played else move(g)
        scene.wait(.2)
        ev = film(scene)
        drawn.append(boxes(ev, len(ev.frames) - 1, "dl"))
    d = P.Dot(2 * P.RIGHT + P.UP, key="d")
    scene = P.Scene(fps=10)
    scene.add(P.VGroup(d, shape(d)))
    scene.wait(.2)
    went = drawn[0] - (was := boxes(film(scene), 0, "dl"))
    assert np.abs(went).max() > .5 and was.shape == (2, 4)
    np.testing.assert_allclose(went[0], went[1], atol=1e-4)  # both by the same
    np.testing.assert_allclose(drawn[0], drawn[1], atol=1e-4)


@pytest.mark.parametrize("animation", [lambda g: P.FadeIn(g, shift=P.UP), lambda g: P.GrowFromCenter(g), lambda g: P.Indicate(g),
                                       lambda g: P.Wiggle(g), lambda g: P.FadeOut(g, shift=P.DOWN), lambda g: P.FadeOut(g, scale=.5)])
def test_an_effect_that_does_not_last_is_no_reason_to_refuse_a_group(film, animation):
    d, scene = P.Dot(2 * P.RIGHT + P.UP, key="d"), P.Scene(fps=10)
    g = P.VGroup(d, P.Line(P.ORIGIN, d.live.get_center(), key="l"))
    play = animation(g)
    if not isinstance(play, (P.FadeIn, P.GrowFromPoint)):
        scene.add(g)
    scene.play(play)
    scene.wait(.2)
    ev = film(scene)
    if not isinstance(play, P.FadeOut):
        np.testing.assert_allclose(ev.points("l", len(ev.frames) - 1)[[0, -1], :2], [[0, 0], [2, 1]], atol=1e-4)


def OFF(g, scene):
    scene.play(P.FadeOut(g, shift=P.UP))


@pytest.mark.parametrize("move", [lambda g, s: s.play(g.animate.shift(P.UP)), lambda g, s: g.shift(P.UP), OFF])
def test_a_line_whose_end_a_transform_drew_anew(film, move):
    a, b, scene = P.Square(1., key="a").shift(2 * P.LEFT), P.Square(1., key="b"), P.Scene(fps=10)
    g = P.VGroup(a, b, between(a, b))
    scene.add(g)
    scene.play(P.Transform(a, P.Circle(.3).shift(P.DOWN)))
    move(g, scene)
    scene.wait(.2)
    ev = film(scene)
    up = 0 if move is OFF else 1  # what has gone off stands where it did
    np.testing.assert_allclose(ev.points("l", len(ev.frames) - 1)[[0, -1], :2], [[0, up - 1], [0, up]], atol=1e-4)


@pytest.mark.parametrize("line", [False, True])
@pytest.mark.parametrize("beside", [False, True])
def test_a_drawn_line_that_became_another_shape_moves_with_the_group(film, line, beside):
    """Its outline is then the other's, and no longer drawn from what goes along."""
    a, b, scene = P.Square(1., key="a").shift(2 * P.LEFT), P.Dot(key="b"), P.Scene(fps=10)
    g = P.VGroup(a, b, joined := DRAWN["a line"](a, b))
    scene.add(g)
    turns = P.Transform(joined, P.Square(1.).shift(P.UP))
    if beside:
        scene.play(P.AnimationGroup(turns, g.animate.scale(2, about_point=P.ORIGIN), run_time=1, rate_func=P.linear))
    else:
        scene.play(turns)
        if line:
            g.scale(2, about_point=P.ORIGIN)
            scene.wait(.2)
        else:
            scene.play(g.animate.scale(2, about_point=P.ORIGIN))
        np.testing.assert_allclose(joined.get_center(), [0, 2, 0], atol=1e-6)
    ev = film(scene)
    p = ev.points("l", len(ev.frames) - 1)
    np.testing.assert_allclose([p.min(0), p.max(0)], [[-1, 1, 0], [1, 3, 0]], atol=1e-4)


BETWEEN = {**DRAWN, "a shortened line": lambda a, b: P.Line(a.live.get_center(), b.live.get_center(), buff=.2, key="l"),
           "a dashed line": lambda a, b: P.DashedLine(a.live.get_center(), b.live.get_center(), key="l"),
           "from the middle": lambda a, b: P.Line((a.live.get_center() + b.live.get_center()) / 2, b.live.get_center(), key="l"),
           "along a value": lambda a, b: P.Line(a.live.get_center(), a.live.get_center() + P.ValueTracker(1.).value * (
               b.live.get_center() - a.live.get_center()), key="l")}


@pytest.mark.parametrize("shape", BETWEEN)
def test_what_a_drawn_shape_depends_on_is_worked_out_once(monkeypatch, shape):
    """Not anew for each move: from its expressions, which give what trying it on numbers does, to the byte."""
    from palladion.timeline import mapped

    asked, tried = [], []
    monkeypatch.setattr(mapped, "_steps", lambda *args, steps=mapped._steps: asked.append(1) or steps(*args))
    monkeypatch.setattr(mapped._Together, "along", lambda self, node, along=mapped._Together.along: tried.append(1) or along(self, node))

    def wire() -> bytes:
        a, b, scene = P.Square(1., key="a").shift(2 * P.LEFT), P.Dot(key="b"), P.Scene(fps=10)
        g = P.VGroup(a, b, BETWEEN[shape](a, b))
        scene.add(g)
        for move in (*CHANGES.values(), lambda g: g.shift(P.UP + P.OUT)):
            scene.play(move(g.animate))
            scene.play(a.animate.shift(P.UP))
        return scene.to_wire()

    quick = wire()
    parts = sum(m.node is not None for m in BETWEEN[shape](P.Square(), P.Dot()).get_family())
    assert not tried and 0 < len(asked) <= 3 * parts  # by the script's state, again once a play has sized it, and by the compile
    monkeypatch.setattr(mapped, "_joined", lambda *_: None)
    assert wire() == quick and tried


@pytest.mark.parametrize("played", [False, True])
def test_a_shape_that_is_only_placed_by_another_is_sized_with_the_group(film, played):
    """Its outline reads a value, and nothing that moves."""
    a, width, scene = P.Square(1., key="a"), P.ValueTracker(1.), P.Scene(fps=10)
    box = P.Rectangle(width=width.value, height=.5, key="l").move_to(a.live.get_center())
    g = P.VGroup(a, box)
    scene.add(g)
    if played:
        scene.play(g.animate.scale(2).shift(P.UP))
    else:
        g.scale(2).shift(P.UP)
    scene.wait(.2)
    ev = film(scene)
    np.testing.assert_allclose(boxes(ev, len(ev.frames) - 1, "l"), [[-1, .5, 1, 1.5]], atol=1e-4)
