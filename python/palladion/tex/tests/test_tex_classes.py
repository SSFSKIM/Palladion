"""`Tex`, `SingleStringMathTex`, `Title`, `BulletedList` and the rest of Manim's
keywords (C3 V6 M1), and the control of AD3: a constant equation's intrinsic size
reads as a number."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.mobject import point
from palladion.tex import BulletedList, MathTex, SingleStringMathTex, Tex, TexGlyph, Title
from palladion.theme import MED_LARGE_BUFF, MED_SMALL_BUFF, RED, SMALL_BUFF, Color
from palladion.theme.default import current_theme
from palladion.timeline import Scene


def sources(collection) -> list:
    return [g.item.source for g in collection]


def test_tex_keeps_the_authors_string_with_manims_markers_and_maps_selections_to_it(fake) -> None:
    t = Tex("Hello ", r"world $x^2$")
    assert t.tex_string == "Hello world $x^2$" and t.arg_separator == "" and t.tex_environment == "center"
    # a paragraph of the author's string, in Manim's environment, broken at Manim's group markers
    assert t.node.source == "Hello world $x^2$" and t.node.environment == "center" and t.node.markers == (0, 6, 17)
    assert [len(p) for p in t] == [5, 7]
    x2 = t.select_tex("x^2")
    assert [t.node.source.encode()[a:b].decode() for a, b in (g.item.source for g in x2)] == ["x", "2"]
    assert Tex(r"a\\b").node.source == r"a\\b"
    assert Tex(r"cost \$5 and \(y\)").node.source == r"cost \$5 and \(y\)"
    # tex_environment=None is the request's "", and an environment a Tex is not set in is refused
    assert Tex("a", tex_environment=None).node.environment == ""
    assert Tex("a", tex_environment="minipage}{4cm").node.environment == "minipage}{4cm"
    with pytest.raises(ValueError, match="tex_environment 'align\\*' is not one a Tex is set in"):
        Tex("a", tex_environment="align*")
    # isolated substrings and colour keys are markers too, from the one resolution
    assert Tex("office", tex_to_color_map={"ff": RED}).node.markers == (0, 1, 3, 6)


def test_tex_parts_meet_at_manims_marker_and_math_parts_at_a_space(fake) -> None:
    t = Tex(r"$\pi$", "$x$")
    assert t.node.source == r"$\pi$$x$" and t.node.markers == (0, 5, 8)  # the marker parts \pi from x
    assert [sources(p) for p in t] == [[(1, 4)], [(6, 7)]]
    # the marker inside `\pix` ends the control word (the library reads it so, test_library.py)
    assert Tex(r"$\pi", "x$").node.markers == (0, 4, 6)
    # A part seam is a token boundary, as Manim's group marker makes it: a control word
    # ending a part never takes the next part's letters; all else is joined as written.
    sq = MathTex(r"\sq", "rt{x}", arg_separator="")
    assert sq.node.source == r"\sq rt{x}" and sq.tex_string == r"\sqrt{x}"  # fails to typeset, as in Manim
    assert [sources(p) for p in MathTex(r"\pi", "x", arg_separator="")] == [[(0, 3)], [(4, 5)]]
    assert MathTex("a", "b", arg_separator="").node.source == "ab"
    # The boundary is after the separator, which Manim appends inside the part before it.
    assert MathTex("a", "b", arg_separator=r"\quad").node.source == r"a\quad b"
    sinh = MathTex(r"\sin", "x", arg_separator="h ")
    assert sinh.node.source == r"\sinh x" and sinh.tex_string == r"\sinh x"


def test_single_string_mathtex_members_are_its_glyphs(fake) -> None:
    s = SingleStringMathTex("x+y")
    assert not s.glyphs_declared
    assert len(s) == 3 and all(isinstance(g, TexGlyph) for g in s) and s.submobjects == list(s)
    assert isinstance(MathTex("a"), SingleStringMathTex) and s.get_tex_string() == "x+y"


def test_title_is_at_the_top_edge_with_manims_underline(fake) -> None:
    t = Title("A title")
    text_top = t.select_tex("A title").get_top()[1]
    text_bottom = t.select_tex("A title").get_bottom()[1]
    assert text_top == pytest.approx(current_theme().frame_y_radius - MED_LARGE_BUFF)
    drawn = t.underline.points  # held by the title, read in scene coordinates
    assert np.allclose(drawn[:, 1], text_bottom - MED_SMALL_BUFF)
    assert np.ptp(drawn[:, 0]) == pytest.approx(current_theme().frame_width - 2)
    assert t.get_bottom()[1] == pytest.approx(text_bottom - MED_SMALL_BUFF) and len(t) == 2 and t[1] is t.underline
    narrow = Title("A title", match_underline_width_to_text=True, include_underline=True)
    assert np.ptp(narrow.underline.points[:, 0]) == pytest.approx(narrow.select_tex("A title").width)
    assert not hasattr(Title("x", include_underline=False), "underline")


def test_bulleted_list_places_bullets_and_items_as_manim(fake) -> None:
    b = BulletedList("One", "Two", "Three", font_size=36)
    assert [p.tex_string for p in b] == ["One\\\\", "Two\\\\", "Three\\\\"] and b.tex_environment is None
    em = b.node.style.font_size
    for part in b:
        bullet, first = part[0], part[1]
        assert bullet.width == pytest.approx(0.4 * em * 2 * 48 / 36)  # Manim's \cdot at its default size, x2
        assert bullet.get_right()[0] == pytest.approx(first.get_left()[0] - SMALL_BUFF)
        assert bullet.get_center()[1] == pytest.approx(first.get_center()[1])
    for upper, lower in zip(b[:-1], b[1:]):
        assert lower.get_top()[1] == pytest.approx(upper.get_bottom()[1] - MED_LARGE_BUFF)
        assert lower.get_left()[0] == pytest.approx(upper.get_left()[0])
    assert np.allclose(b.get_center(), 0.0)
    b.fade_all_but("Two", opacity=0.25)
    assert [p[1].get_fill_opacity() for p in b] == [0.25, 1, 0.25]


def test_bulleted_list_bullet_is_manims_independent_dot(fake) -> None:
    # Measured on the pinned release: the dot of BulletedList("One", "Two", color=RED,
    # height=2) is as wide and as white as that of the plain list.
    plain = BulletedList("One", "Two")
    sized = BulletedList("One", "Two", color=RED, height=2)
    for part in sized:
        assert part[0].width == pytest.approx(plain[0][0].width)
        assert part[0].get_fill_color() == Color("#FFFFFF") and part[0].get_fill_opacity() == 1
        assert part[0].get_stroke_width() == 0
        assert part[1].get_fill_color() == Color(RED)


@pytest.mark.parametrize("source", ["", "{{}}"])
def test_an_empty_equation_is_as_manims(fake, source) -> None:
    # Measured on the pinned release: no parts, nothing wide or tall, centred at the origin.
    eq = MathTex(source)
    assert len(eq) == 0 and eq.submobjects == [] and eq.tex_string == ""
    assert eq.width == 0 and eq.height == 0 and np.allclose(eq.get_center(), 0.0)


def test_manims_keywords(fake) -> None:
    assert MathTex("x+y", height=2).height == pytest.approx(2)
    # The pinned release scales a given width by font_size / 960 afterwards.
    assert MathTex("x+y", width=2).width == pytest.approx(0.1)
    assert MathTex("x+y", height=1, width=2).width == pytest.approx(2)
    off = MathTex("x+y", should_center=False)
    assert off.get_left()[0] == pytest.approx(0.05 * off.node.style.font_size)  # the typesetting origin stays put
    styled = MathTex("x", fill_color=RED, stroke_width=2, stroke_opacity=0.5, z_index=3, opacity=0.3)
    n = styled.node
    assert n.fill_color == pytest.approx(Color(RED)) and n.stroke_width == pytest.approx(0.02)
    assert n.stroke_opacity == 0.5 and n.z_index == 3 and n.fill_opacity == 1.0
    assert MathTex("x", tex_environment="gather*").tex_environment == "gather*"
    with pytest.raises(ValueError, match="engine='tex'"):
        MathTex("x", tex_template=object())
    assert MathTex("x", engine="tex", tex_template="preamble").tex_template == "preamble"
    with pytest.raises(TypeError):
        MathTex("x", no_such_keyword=1)


def test_a_constant_equations_intrinsic_size_reads_as_a_number(fake) -> None:
    s = Scene()
    x = s.core.runtime_input("x", 0.0, min=-2, max=2)
    eq = MathTex("a", "+b")
    w, h = float(eq.width), float(eq.height)
    eq.shift(point([x, 0, 0]))  # placed by a runtime input: its size is still a number
    assert float(eq.width) == w and float(eq.height) == h and float(eq[1].width) > 0
    assert bool(eq.width > 0)


def test_a_vdict_that_shows_its_keys_labels_each_value_with_tex(fake) -> None:
    """Manim's `VDict(show_keys=True)`: a `Tex` of the key, left of the value and a member
    of it (measured on 0.20.1: the label's right edge is at (-0.25, 0.5) beside this
    triangle)."""
    from palladion.mobject import VDict, VMobject
    from palladion.theme import ORIGIN, RIGHT, UP

    value = VMobject().set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN])
    d = VDict({"a": value}, show_keys=True)
    (label,) = value.submobjects
    assert isinstance(label, Tex) and label.tex_string == "a" and list(d) == [value]
    assert np.allclose(label.get_right(), (-0.25, 0.5, 0)) and value.get_left()[0] < -0.25
