"""A `Text`'s letters as members (C3 AD9, AD10; V6 M6): one path until a member is used,
then a glyph node per typeset item, in the typesetter's order, painted, read, placed and
refused as an equation's glyphs are, on the lazy base the two share."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.animation import FadeIn
from palladion.core import Glyph
from palladion.geometry import Square
from palladion.glyphs.structure import Item, Structure
from palladion.mobject import VGroup, using_measure_provider
from palladion.tex import SingleStringMathTex, TexGlyph
from palladion.text import Text, TextGlyph
from palladion.text.text import EM_PER_FONT_SIZE
from palladion.theme import BLUE, PI, RED, Color
from palladion.timeline import Scene, Sequential

from .conftest import Letters, letters


def glyph_nodes(t) -> list:
    return [c for c in t.node.children if isinstance(c, Glyph)]


def test_a_text_whose_letters_are_never_used_stays_one_path(composed) -> None:
    t = Text("office", color=RED)
    t.set_color(BLUE).shift([1.0, 0.0, 0.0]).scale(2)
    assert t.width > 0
    s = Scene()
    s.add(t)
    s.timeline = Sequential(FadeIn(t))
    s.to_wire()
    assert composed.asked == [] and not t.glyphs_declared and glyph_nodes(t) == []


def test_a_member_is_a_glyph_node_of_a_shaped_glyph(composed) -> None:
    t = Text("office", color=RED)
    ffi = t[1]
    assert isinstance(ffi, TextGlyph) and not isinstance(ffi, TexGlyph)
    assert "'ffi'" in repr(ffi)
    assert len(t) == 4 and t.submobjects == list(t)  # o, ffi, c, e: a ligature is one member
    assert sorted((*n.source_range, n.ordinal) for n in glyph_nodes(t)) == [(0, 1, 0), (1, 4, 0), (4, 5, 0), (5, 6, 0)]
    assert all(n.fill_color == pytest.approx(Color(RED)) and n.fill_opacity == 1.0 for n in glyph_nodes(t))


def test_whitespace_is_no_member(composed) -> None:
    assert len(Text("a b")) == 2 and len(Text("  a  ")) == 1


def test_members_are_in_the_typesetters_order_not_an_equations() -> None:
    # A letter and a combining accent above it: the typesetter gives the letter first,
    # as Pango does; an equation's rule (columns, top to bottom) would put the accent first.
    src = "é"
    st = Structure((Item(source=(0, 1), node=None, ink=(0.05, -0.01, 0.45, 0.45), origin=(0.0, 0.0)),
                    Item(source=(1, 3), node=None, ink=(0.15, 0.55, 0.35, 0.7), origin=(0.1, 0.0))))
    assert st.order == (1, 0)
    with using_measure_provider(Letters({("text", src): st})):
        t = Text(src)
        assert [g.index for g in t] == [0, 1] and [g.index for g in t.declare_glyphs()] == [0, 1]


def test_chars_is_its_members_and_reading_it_declares_nothing(composed) -> None:
    t = Text("abc")
    chars = t.chars
    assert composed.asked == [] and not t.glyphs_declared
    assert list(chars) == list(t) and len(chars) == 3
    assert t.chars is chars


def test_a_member_reads_where_the_typesetter_put_it(composed) -> None:
    t = Text("ab", font_size=36)
    em = 36 * EM_PER_FONT_SIZE
    ink = letters("ab").ink
    centre = np.array([(ink[0] + ink[2]) / 2, (ink[1] + ink[3]) / 2])
    x0, y0, x1, y1 = letters("ab").items[1].ink
    assert t[1].get_center()[:2] == pytest.approx((np.array([(x0 + x1) / 2, (y0 + y1) / 2]) - centre) * em)
    t.shift([0.0, 1.0, 0.0])
    t[0].shift([2.0, 0.0, 0.0])  # a member moved alone moves where the author sees it
    assert t[0].get_left()[0] == pytest.approx((ink[0] - centre[0]) * em + 2.0)
    assert t[1].get_center()[1] == pytest.approx(((y0 + y1) / 2 - centre[1]) * em + 1.0)


def test_paint_reaches_one_letter_or_all_of_them(composed) -> None:
    t = Text("abc")
    t[1].set_color(BLUE)
    nodes = glyph_nodes(t)
    assert [n.fill_color == pytest.approx(Color(BLUE)) for n in nodes] == [False, True, False]
    t.set_fill(RED)  # the family walk reaches every letter, as Manim's
    assert all(n.fill_color == pytest.approx(Color(RED)) for n in glyph_nodes(t))
    assert t._paint_nodes() == glyph_nodes(t)


def test_a_gradient_colours_each_letter(composed) -> None:
    t = Text("ABC").set_color_by_gradient("#FC6255", "#58C4DD")
    # Manim: Text('ABC').set_color_by_gradient(RED, BLUE) gives #FC6255, #AA9399, #58C4DD.
    assert [Color(n.fill_color).hex for n in glyph_nodes(t)] == ["#FC6255", "#AA9399", "#58C4DD"]


def test_a_background_is_drawn_beneath_the_letters(composed) -> None:
    t = Text("ab")
    rect = t.add_background_rectangle().background_rectangle
    children = list(t.node.children)
    assert children[0] is rect.node and all(isinstance(c, Glyph) for c in children[1:]) and len(children) == 3


def test_a_letter_turned_off_a_quarter_turn_refuses_its_extent(composed) -> None:
    t = Text("ab")
    t.rotate(PI / 4)
    with pytest.raises(NotImplementedError, match="Text 'ab' is turned, not by a quarter turn"):
        t[0].width
    t.rotate(PI / 4, about_point=np.zeros(3))  # a quarter turn in all: the ink box's extent is the letters'
    assert t[0].height > 0


def test_a_text_keeps_its_letters(composed) -> None:
    t = Text("ab")
    with pytest.raises(ValueError, match="a text draws all of its letters or none"):
        t.remove(t[0])
    other = Text("cd")
    with pytest.raises(TypeError, match="belongs to another text"):
        t.add(other[0])
    sq = Square()
    t.add(sq)  # a mobject drawn with the text: kept where it was drawn
    assert t.submobjects[-1] is sq and len(glyph_nodes(t)) == 2


def test_a_text_is_not_an_equation(composed) -> None:
    t = Text("x")
    assert not isinstance(t, SingleStringMathTex)
    assert isinstance(VGroup(t[0], Square())[0], TextGlyph)


def test_declared_letters_reach_the_build(composed, pld_ir) -> None:
    s = Scene(fps=30)
    whole = Text("whole", key="whole")
    t = Text("office", key="t")
    t[1].set_color(RED)
    s.add(whole, t)
    p = pld_ir.build(s)
    # Until K9.b binds typeset items to glyph nodes the build refuses an unbound glyph,
    # naming that stage; then it builds.
    assert p.returncode == 0 or ("SCHEMA_MEMBER_UNIMPLEMENTED" in p.stderr and "K9.b" in p.stderr), p.stderr


def test_letters_an_animation_uses_are_declared_at_the_hand_over(composed) -> None:
    t = Text("office", key="t")
    s = Scene()
    s.add(t)
    s.timeline = Sequential(FadeIn(t.chars))  # its letters, lazy until the hand-over
    assert not t.glyphs_declared and composed.asked == []
    s.to_wire()
    assert t.glyphs_declared and composed.asked == ["office"] and len(glyph_nodes(t)) == 4


def test_a_gradient_through_a_group_reaches_the_letters(composed) -> None:
    sq = Square()
    t = Text("abc")
    VGroup(sq, t).set_color_by_gradient("#FC6255", "#58C4DD")  # Manim grades the square and each letter
    colours = [Color(m.node.fill_color).hex for m in (sq, *t)]
    assert colours[0] == "#FC6255" and colours[-1] == "#58C4DD" and len(set(colours)) == 4


@pytest.mark.parametrize("member", [lambda t: t[0], lambda t: t.chars, lambda t: VGroup(t[0])],
                         ids=["a letter", "chars", "a group holding a letter"])
def test_a_copy_of_a_member_sits_where_the_member_is(composed, member) -> None:
    from palladion.mobject import InWorld
    from palladion.theme import RIGHT

    t = Text("abc")
    InWorld(t).shift(2 * RIGHT)  # an owner above the text moves it too
    t.shift(RIGHT)
    m = member(t)
    assert m.copy().get_center() == pytest.approx(m.get_center())
