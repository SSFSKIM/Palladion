"""`SampleSpace`: where its parts are, what they are painted, and what stands beside them, for numbers and for values."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import built  # noqa: F401 (a fixture: daemon, pld-ir, typesetting tool)
from palladion.mobject import using_measure_provider


@pytest.fixture
def film(built, tmp_path):  # noqa: F811
    with using_measure_provider(TypesetToolProvider(built[1])):
        yield lambda s: _run(s, tmp_path, built[0])


def box(m) -> list:
    """Its left, right, lower and upper end."""
    (x0, y0, _), (x1, y1, _) = m.get_corner(P.DL), m.get_corner(P.UR)
    return pytest.approx([x0, x1, y0, y1], abs=1e-6)


def shown(ev, key: str, frame: int) -> list:
    pts = ev.points(key, frame)
    return pytest.approx([*(f(pts[:, i]) for i in (0, 1) for f in (np.min, np.max))], abs=1e-5)


def test_its_parts_are_as_large_as_they_are_likely():
    space = P.SampleSpace(height=2, width=4).shift(P.RIGHT)
    assert space.divide_horizontally([.25, .5]) is space
    assert [box(m) == want for m, want in zip(space.horizontal_parts, [[-1, 3, .5, 1], [-1, 3, -.5, .5], [-1, 3, -1, -.5]])] == [True] * 3
    space[1].divide_vertically(.25)
    assert box(space[1][0]) == [-1, 0, -.5, .5] and box(space[1][1]) == [0, 3, -.5, .5]
    assert [m.get_fill_color().to_hex() for m in space.horizontal_parts] == [c.to_hex() for c in P.color_gradient([P.GREEN_E, P.BLUE_E], 3)]
    up, left = space.get_horizontal_division(.25, vect=P.UP), space.get_vertical_division([.5, .5], [P.RED], P.LEFT)
    assert box(up[0]) == [-1, 3, -1, -.5] and box(left[0]) == [1, 3, -1, 1] and len(left) == 2


def test_dividing_it_again_puts_the_new_parts_in_place_of_the_old():
    space = P.SampleSpace().divide_vertically(.3).divide_vertically([.2, .2, .6])
    assert len(space.submobjects) == 1 and len(space.vertical_parts) == 3
    keyed = P.SampleSpace(key="s").divide_vertically(.3).divide_vertically(.4)
    keyed[0].divide_horizontally(.5)
    assert [n.key for n in keyed.family_nodes()] == ["s", "s.vertical0", "s.vertical0.horizontal0", "s.vertical0.horizontal1", "s.vertical1"]


def test_a_turned_space_is_cut_along_its_own_sides():
    space, still = (P.SampleSpace(height=2, width=4) for _ in range(2))
    space.rotate(.4).divide_horizontally(.25)
    still.divide_horizontally(.25).rotate(.4)
    for a, b in zip(space.horizontal_parts, still.horizontal_parts, strict=True):
        np.testing.assert_allclose(a.points, b.points, atol=1e-9)


def test_a_copy_has_parts_of_its_own():
    space = P.SampleSpace().divide_vertically(.5)
    other = space.copy().shift(P.UP)
    assert box(other[0]) == [-1.5, 0, -.5, 2.5] and box(space[0]) == [-1.5, 0, -1.5, 1.5]


def test_parts_braces_and_labels_go_with_a_probability(film):
    s, p, q = P.Scene(fps=10), P.ValueTracker(.25), P.ValueTracker(.5)
    space = P.SampleSpace(height=4, width=4).divide_horizontally(p.value)
    space[0].divide_vertically(q.value)
    side = space.get_side_braces_and_labels([P.Dot(key="label"), "B"])
    space.add_braces_and_labels()
    assert side[0] is space.horizontal_parts.braces and len(space.submobjects) == 3
    space[0].node.key, space[1].node.key, space[0][1].node.key, side[0][0].node.key = "upper", "lower", "inner", "brace"
    s.add(space)
    s.play(p.animate.set_value(.75), q.animate.set_value(.125), run_time=.4)
    s.wait(.1)
    ev = film(s)
    assert shown(ev, "upper", 0) == [-2, 2, 1, 2] and shown(ev, "lower", 0) == [-2, 2, -2, 1] and shown(ev, "inner", 0) == [0, 2, 1, 2]
    assert shown(ev, "upper", 4) == [-2, 2, -1, 2] and shown(ev, "lower", 4) == [-2, 2, -2, -1] and shown(ev, "inner", 4) == [-1.5, 2, -1, 2]
    for frame, low in (0, 1), (4, -1):
        brace, dot = ev.points("brace", frame), ev.points("label", frame)
        assert [brace[:, 1].min(), brace[:, 1].max(), brace[:, 0].max()] == pytest.approx([low, 2, -2.1], abs=1e-5)
        assert [(dot[:, 1].min() + dot[:, 1].max()) / 2, dot[:, 0].max()] == pytest.approx([(low + 2) / 2, brace[:, 0].min() - .1], abs=1e-5)


def test_the_braces_of_a_turned_space_go_with_a_probability(film):
    s, p, turn = P.Scene(fps=10), P.ValueTracker(.25), .4
    space = P.SampleSpace(height=4, width=4).rotate(turn).divide_horizontally(p.value)
    braces, labels = space.get_side_braces_and_labels([P.Dot(radius=.05, key="label"), P.Dot()])
    braces[0].node.key = "brace"
    s.add(space, braces, labels)
    s.play(p.animate.set_value(.75), run_time=.4)
    s.wait(.1)
    ev = film(s)
    back = np.array([[np.cos(turn), np.sin(turn)], [-np.sin(turn), np.cos(turn)]])
    for frame, low in (0, 1), (4, -1):
        brace, dot = (ev.points(k, frame)[:, :2] @ back.T for k in ("brace", "label"))
        assert [brace[:, 1].min(), brace[:, 1].max(), brace[:, 0].max()] == pytest.approx([low, 2, -2.1], abs=1e-5)
        assert (dot[:, 1].min() + dot[:, 1].max()) / 2 == pytest.approx((low + 2) / 2, abs=1e-4) and dot[:, 0].max() < brace[:, 0].min()


def test_two_values_that_are_1_together_leave_no_rest():
    p = P.ValueTracker(.3)
    space = P.SampleSpace()
    assert len(space.complete_p_list([p.value, 1 - p.value])) == 2
    assert len(space.complete_p_list([p.value, .2])) == 3
    assert space.complete_p_list(1) == [1] and space.complete_p_list([.5, .5]) == [.5, .5]


def test_labels_and_a_title_stand_where_they_do_in_manim(film):
    space = P.SampleSpace(width=2, default_label_scale_val=.5).divide_vertically([.5, .5])
    top, bottom = space.get_top_braces_and_labels(["x"]), space.get_bottom_braces_and_labels(["x", "x"])
    assert len(top[1]) == 1 and len(bottom[1]) == 2
    assert top[1][0].width == pytest.approx(P.MathTex("x").width / 2)
    assert top[0][0].get_bottom()[1] == pytest.approx(1.6) and top[1][0].get_bottom()[1] == pytest.approx(top[0][0].get_top()[1] + .1)
    assert bottom[1][1].get_x() == pytest.approx(.5) and bottom[1][1].get_top()[1] < -1.6
    title = P.SampleSpace(width=2).add_title("All that can ever happen").title
    assert title.width == pytest.approx(2) and title.get_bottom()[1] == pytest.approx(1.75)
    p = P.ValueTracker(.5)
    space = P.SampleSpace(width=2).divide_horizontally(p.value)
    space.get_side_braces_and_labels(["a", "b"])
    assert space.add_braces_and_labels().add_title("All that can ever happen").title.width == pytest.approx(2)


@pytest.mark.parametrize("live", [False, True], ids=["a number", "a value"])
def test_what_it_is_divided_into_at_a_line_after_a_play_is_what_it_then_has(film, live):
    s, space, p = P.Scene(fps=10), P.SampleSpace(height=2, width=2), P.ValueTracker(.25)
    s.add(p, space)
    s.play(space.animate.shift(P.RIGHT), run_time=.2)
    space.divide_vertically(p.value if live else .25)
    assert space[0] is space.submobjects[0][0]
    first = space[0]
    first.set_color(P.RED).divide_horizontally(.5)
    first.node.key, first[1].node.key = "part", "half"
    space.get_top_braces_and_labels([P.Dot(key="label")])
    space.add_braces_and_labels().add_title(P.Dot(key="title"))
    s.play(p.animate.set_value(.5), run_time=.2)
    space.divide_vertically(.75)
    space[0].node.key = "again"
    s.play(space.animate.shift(P.UP), run_time=.2)
    s.wait(.1)
    ev = film(s)
    assert not ev.visible("part", 1) and shown(ev, "part", 2) == [0, .5, -1, 1] and shown(ev, "half", 2) == [0, .5, -1, 0]
    assert ev.prop("part", "fill_color", 2)[:3] == pytest.approx(P.RED[:3], abs=1e-6)
    assert ev.visible("label", 2) and ev.visible("title", 6) and space.title.node.key == "title"
    assert shown(ev, "part", 3) == [0, .75 if live else .5, -1, 1]
    assert not ev.visible("part", 4) and not ev.visible("half", 5) and shown(ev, "again", 6) == [0, 1.5, 0, 2]


@pytest.mark.parametrize("make, says", [
    (lambda s: s.divide_vertically([.7, .5]), "0.7, 0.5 are to be 0 or more and 1 together"), (lambda s: s.divide_vertically(-.1), "-0.1"),
    (lambda s: s.divide_vertically(.5, vect=P.UP), "RIGHT or LEFT"), (lambda s: s.divide_horizontally(.5, vect=P.UR), "DOWN or UP"),
    (lambda s: s.get_top_braces_and_labels(["a"]), "divide_vertically"),
    (lambda s: s.divide_vertically(.5).get_top_braces_and_labels(["a", "b", "c"]), "3 labels for 2 parts"),
    (lambda s: s.add_label("rain"), "add_title"), (lambda s: s.animate.divide_vertically(.5), "get_vertical_division"),
], ids=["more than 1", "less than 0", "up", "slanted", "undivided", "labels", "add_label", "animate"])
def test_what_it_cannot_do_is_refused_with_what_to_write(make, says):
    with pytest.raises((ValueError, NotImplementedError), match=says):
        make(P.SampleSpace())
