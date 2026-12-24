"""The distance between a text's lines (`line_spacing`), as Manim's: from one line to the next, its size
and `line_spacing` times that more, its size being `font_size / 4.8` points where an em is `font_size / 3.6`."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]
WORDS = " ".join(["nab"] * 14)


def steps(t) -> list[float]:
    """How far each line's first letter stands under the one's before it, in ems. Every line begins alike."""
    lines = t.text.split("\n")
    at = np.cumsum([0] + [len(line.replace(" ", "")) for line in lines[:-1]])
    return [round((t[int(a)].get_center()[1] - t[int(b)].get_center()[1]) / t.node.style.font_size, 4)
            for a, b in zip(at, at[1:])]


@pytest.mark.parametrize("spacing", [-1, -.5, 0, .3, 1, 2.5])
def test_lines_stand_as_far_apart_as_manim_sets_them(spacing):
    t = P.Text("nab\nnab\n\nnab", font_size=30, line_spacing=spacing)
    line = .75 * (1 + (.3 if spacing == -1 else spacing))
    assert steps(P.Text("nab\nnab\nnab", line_spacing=spacing)) == pytest.approx([line, line], abs=2e-3)
    assert t.get_center() == pytest.approx([0, 0, 0], abs=1e-9), "a text stands centred"
    plain = P.Text("nab\nnab\n\nnab", font_size=30)
    assert t.height - plain.height == pytest.approx(3 * (line - .975) * 30 / 72, abs=1e-3)


@pytest.mark.parametrize("spacing", [-1, 0, 1, 2.5])
def test_the_font_size_is_the_types_however_far_apart_its_lines_stand(spacing):
    """It read 66.5 where the lines were set apart by moving letters."""
    t = P.Text("nab\nnab\nnab", font_size=48, line_spacing=spacing)
    assert t.font_size == pytest.approx(48) and len(t) == 9 and t.font_size == pytest.approx(48)
    t.font_size = 24
    assert t.font_size == pytest.approx(24) and t.node.scale[1] == pytest.approx(.5)


def test_a_text_that_says_nothing_or_has_one_line_stays_one_path():
    assert not P.Text("nab\nnab").glyphs_declared and not P.Text("nab", line_spacing=2).glyphs_declared
    assert P.Text("nab", line_spacing=2).height == P.Text("nab").height
    for wrong in (-1.5, None, "1"):
        with pytest.raises(ValueError, match="line_spacing is how much further"):
            P.Text("nab\nnab", line_spacing=wrong)


def test_lines_set_apart_are_moved_copied_and_animated_like_any_text():
    t = P.Text("nab\nnab", line_spacing=1).scale(2).shift(P.UP)
    assert steps(t.copy()) == steps(t) == pytest.approx([3.0], abs=4e-3)
    s = P.Scene(fps=10)
    s.play(P.Write(t))
    s.play(t.animate.shift(P.LEFT))
    s.play(P.ReplacementTransform(t, P.Text("x")))
    s.to_wire()


def test_an_area_breaks_the_text_and_keeps_its_lines_apart():
    def placed(width, **more):
        t = P.Text(WORDS, **more)
        P.Grid(width=width, height=7, areas=["a"]).area("a").place(t)
        return t

    t, plain = placed(3.2, line_spacing=1), placed(3.2)
    assert t.text == plain.text and "\n" in t.text
    k = t.node.scale[0]
    assert steps(t) == pytest.approx([1.5 * k] * t.text.count("\n"), abs=4e-3)
    assert t.get_corner(P.UL) == pytest.approx(plain.get_corner(P.UL), abs=1e-6)
    with pytest.raises(Exception, match="too high|does not fit|fits"):  # its own height is what is fitted
        s = P.Scene()
        s.add(placed(1.8, line_spacing=6))
        s.to_wire()
    # placed again where one line is enough, its letters stand on it
    P.Grid(width=30, height=7, areas=["a"]).area("a").place(t)
    assert "\n" not in t.text and t.height == pytest.approx(P.Text(WORDS).height, abs=1e-6)


def test_a_container_that_breaks_the_text_by_its_own_width_keeps_the_distance():
    """The build sets those lines, and it is told how far apart: as an area that breaks the same text."""
    def column(text, **more):
        t = P.Text(text, line_spacing=1.4)
        s = P.Scene()
        s.add(P.Flex(t, direction="column", **more))
        s.to_wire()
        return t

    lines = column("nab\nnab", width=5)
    assert lines.height == pytest.approx(P.Text("nab\nnab", line_spacing=1.4).height, abs=1e-6)
    wrapped, area = column(WORDS, width=3.2), P.Text(WORDS, line_spacing=1.4)
    P.Grid(width=3.2, height=99, areas=["a"]).area("a").place(area)
    assert area.text.count("\n") >= 2
    assert (wrapped.width, wrapped.height) == pytest.approx((area.width, area.height), abs=1e-4)
    assert wrapped.height > 1.2 * P.Text(area.text).height


def test_a_text_takes_its_layer_and_its_outline_where_it_is_made():
    """`MathTex` took `z_index=`; `Text` refused every one of these."""
    t = P.Text("nab", z_index=2, fill_opacity=.5, stroke_color=P.RED, stroke_width=2, stroke_opacity=.7)
    assert t.z_index == 2 and t.node.z_index == 2
    assert (t.get_fill_opacity(), t.get_stroke_width(), t.get_stroke_opacity()) == (.5, 2, .7)
    assert t[0].node.z_index == 2 and t[0].get_stroke_width() == 2
    assert P.Text("nab", color=P.RED, fill_color=P.BLUE).get_fill_color() == P.Color(P.BLUE)
    with pytest.raises(TypeError, match="Text takes no line_width"):
        P.Text("nab", line_width=2)


def test_a_text_with_parts_breaks_in_an_area_and_keeps_its_letters():
    text = P.MarkupText("some <b>words in bold</b> and a line <u>under a few</u> of them", font_size=40, align="center")
    letters, says = list(text), text.node.style.font_family
    P.Grid(width=3.2, height=4, areas=["a"]).area("a").place(text)
    assert "\n" in text.text and text.width <= 3.2 + 1e-3 and list(text) == letters
    assert text.node.style.font_family == says and text.select("words in bold").height > .5
    lines = [text.select(line) for line in text.text.split("\n")]
    assert np.ptp([float(line.get_center()[0]) for line in lines]) < .05
