"""`AnimatedBoundary`: its rounds, its colours, and that it stays on the object it goes round."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.glyphs.structure import TypesetToolProvider
from palladion.glyphs.tests.test_reveal_built import built  # noqa: F401 (a fixture: daemon, pld-ir, typesetting tool)
from palladion.mobject import using_measure_provider
from palladion.mobject.style import STROKE_WIDTH_UNIT
from palladion.theme.colors import color

COLORS = [P.RED, P.GREEN, P.BLUE]


@pytest.fixture
def film(built, tmp_path):  # noqa: F811
    def make(s):
        s.wait(.1)
        return _run(s, tmp_path, built[0])

    with using_measure_provider(TypesetToolProvider(built[1])):
        yield make


def test_each_round_is_drawn_in_the_next_colour_while_the_last_grows_thin(film):
    s, square = P.Scene(fps=10), P.Square(key="x", fill_opacity=1)
    s.add(square, P.AnimatedBoundary(square, COLORS, max_stroke_width=6, key="b", cycle_rate=1, draw_rate_func=P.linear, fade_rate_func=P.linear))
    s.wait(4)
    ev = film(s)

    def at(frame):
        (start,), (end,), (thin,) = (ev.prop(k, p, frame) for k, p in (
            ("b.grows.0", "trim_start"), ("b.grows.0", "trim_end"), ("b.goes.0", "stroke_width")))
        colors = [tuple(np.round(ev.prop(k, "stroke_color", frame)[:3], 4)) for k in ("b.grows.0", "b.goes.0")]
        return pytest.approx((start, end, thin / STROKE_WIDTH_UNIT), abs=1e-6), colors

    r, g, b = (tuple(np.round(color(c)[:3], 4)) for c in COLORS)
    for frame, want, colors in [(0, (0, 0, 0), [r, b]), (4, (0, .4, 0), [r, b]), (12, (.8, 1, 4.8), [g, r]), (25, (0, .5, 3), [b, g]),
                                (37, (.3, 1, 1.8), [r, b])]:
        got, painted = at(frame)
        assert want == got and painted == colors, frame
    assert ev.prop("b.grows.0", "stroke_width", 5) == pytest.approx([6 * STROKE_WIDTH_UNIT])
    assert ev.prop("b.grows.0", "fill_opacity", 5) == [0] and ev.prop("x", "fill_opacity", 5) == [1]


def test_every_round_runs_the_same_way_where_it_is_not_back_and_forth(film):
    s, square = P.Scene(fps=10), P.Square()
    s.add(square, P.AnimatedBoundary(square, [P.WHITE], cycle_rate=1, back_and_forth=False, draw_rate_func=P.linear, key="b"))
    s.wait(2)
    ev = film(s)
    assert [ev.prop("b.grows.0", p, 13) for p in ("trim_start", "trim_end")] == [pytest.approx([0]), pytest.approx([.3])]


def test_its_first_round_begins_at_its_line_of_the_script(film):
    s, square = P.Scene(fps=10), P.Square()
    s.add(square)
    s.play(square.animate.shift(P.UP), run_time=.7)
    s.add(P.AnimatedBoundary(square, COLORS, cycle_rate=1, draw_rate_func=P.linear, key="b"))
    s.wait(.5)
    ev = film(s)
    assert not ev.visible("b.grows.0", 6)
    assert ev.prop("b.grows.0", "trim_end", 10) == pytest.approx([.3])


OBJECTS = {
    "a shape": lambda: P.Triangle().shift(P.RIGHT), "a group": lambda: P.VGroup(P.Square(), P.Circle().shift(2 * P.RIGHT)),
    "a text": lambda: P.Text("So shiny!"), "a word": lambda: P.Text("So shiny!").shift(P.UP).select("shiny!"),
    "a letter": lambda: P.Text("So shiny!").shift(P.UP)[1],
}


@pytest.mark.parametrize("kind", OBJECTS)
def test_it_stays_on_its_object(kind, film):
    s, x = P.Scene(fps=10), OBJECTS[kind]()
    boundary = P.AnimatedBoundary(x, cycle_rate=5, draw_rate_func=lambda t: 1.)
    for name, m in ("x", x), ("line", boundary.boundary_copies[1]):
        for i, part in enumerate(m.family_members_with_points()):
            part.node.key = f"{name}.{i}"
    text = vars(x).get("_equation")
    s.add(*([x, boundary] if text is None else [text]))
    if text is not None:
        s.play(P.Add(boundary))
    s.play(x.animate.shift(P.UP).scale(1.5), run_time=.2)
    s.play(P.VGroup(x, boundary).animate.rotate(1).shift(P.LEFT), run_time=.2)
    x.shift(P.DOWN)
    s.play(P.Rotate(x, .5), run_time=.2)
    ev = film(s)
    n = len(x.family_members_with_points())
    for f in range(len(ev.frames)):
        for i in range(n):
            a, b = (np.array(ev.node(f"{k}.{i}", f)["world"]) for k in ("x", "line"))
            np.testing.assert_allclose([float.fromhex(v) for v in a], [float.fromhex(v) for v in b], atol=1e-6, err_msg=f"{f} {i}")


def test_it_lies_on_a_shape_that_leans_with_what_holds_it(film):
    s, x = P.Scene(fps=10), P.Polygon([0, 0, 0], [2, 0, 0], [.5, 1.2, 0], key="x")
    box = P.Layer(P.Layer(x).rotate(.4), P.Dot(P.LEFT)).stretch(2, 0)
    boundary = P.AnimatedBoundary(x, cycle_rate=5, draw_rate_func=lambda t: 1.)
    boundary.boundary_copies[1].node.key = "line"
    s.add(box, boundary)
    for play in box.animate.flip(), box.animate.rotate(1.1).stretch(.5, 1), x.animate.rotate(.7), P.Rotate(box, .8, axis=P.RIGHT):
        s.play(play, run_time=.3)
    ev = film(s)
    for f in range(len(ev.frames)):
        a, b = (np.array([float.fromhex(v) for v in ev.node(k, f)["world"]]) for k in ("x", "line"))
        np.testing.assert_allclose(b, a, atol=1e-6, err_msg=str(f))


@pytest.mark.parametrize("before", [True, False], ids=["before the first play", "at a line"])
def test_it_is_on_a_text_that_nothing_has_asked_for_its_place(before, film):
    s, text = P.Scene(fps=10), P.Text("proved", key="text")
    if not before:
        s.add(P.Dot())
        s.wait(.2)
    s.add(text)
    s.add(P.AnimatedBoundary(text, cycle_rate=5, key="b"))
    s.wait(1)
    ev = film(s)
    np.testing.assert_allclose(ev.prop("b.grows.0", "translation", 8)[:2], ev.prop("text", "translation", 8)[:2], atol=1e-6)


def test_what_has_no_outline_is_refused():
    for it in (P.ValueTracker(1), P.Sphere(), "text"):
        with pytest.raises((TypeError, NotImplementedError), match="AnimatedBoundary"):
            P.AnimatedBoundary(it)
    with pytest.raises(ValueError, match="cycle_rate"):
        P.AnimatedBoundary(P.Square(), cycle_rate=0)
