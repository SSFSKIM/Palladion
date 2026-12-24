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
         "align_to": lambda g: g.align_to(P.Square(3.), P.UL)}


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
