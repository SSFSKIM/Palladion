"""Parts of a text in a style or colour of their own, how its lines stand to one another, and the classes made of
the two (`Paragraph`, `MarkupText`): held against the same words set by themselves."""

from __future__ import annotations

import warnings

import numpy as np
import pytest

import palladion as P
from palladion.text.text import FontWeightWarning


def hexes(letters) -> list[str]:
    return [letter.get_color().to_hex() for letter in letters]


def lefts(letters) -> list[float]:
    return [round(float(letter.get_left()[0]), 3) for letter in letters]


# -- parts of a text ---------------------------------------------------------------------------
def test_a_word_in_bold_is_as_wide_as_it_is_alone(tool):
    text = P.Text("one bold word", t2w={"bold": P.BOLD})
    assert text.select("bold").width == pytest.approx(P.Text("bold", weight=P.BOLD).width, abs=1e-3)
    assert text.select("one").width == pytest.approx(P.Text("one").width, abs=1e-3)
    assert len(text) == 11 and P.Text("one bold word").width < text.width


def test_parts_are_named_by_their_words_wherever_they_stand_or_by_their_characters(tool):
    text = P.Text("a cold, cold night", t2c={"cold": P.BLUE, "[-5:]": P.YELLOW, "[0:1]": P.RED, "warm": P.GREEN})
    blue, white, yellow, red = (c.to_hex() for c in (P.BLUE, P.WHITE, P.YELLOW, P.RED))
    assert hexes(text) == [red, *[blue] * 4, white, *[blue] * 4, *[yellow] * 5]


def test_what_is_said_of_overlapping_parts_adds_up(tool):
    text = P.Text("abcdef", t2w={"[0:4]": P.BOLD}, t2s={"[2:6]": P.ITALIC}, t2f={"[5:6]": "sans-serif"}, t2c={"[1:3]": P.RED})
    alone = [P.Text("a", weight=P.BOLD), P.Text("c", weight=P.BOLD, slant=P.ITALIC), P.Text("e", slant=P.ITALIC),
             P.Text("f", slant=P.ITALIC, font="sans-serif")]
    assert [text[i].width for i in (0, 2, 4, 5)] == pytest.approx([a.width for a in alone], abs=1e-3)


def test_a_ligature_over_two_colours_is_set_as_two_and_one_in_a_gradient_stays(tool):
    plain, half = P.Text("office"), P.Text("office", t2c={"of": P.RED})
    red, white = P.RED.to_hex(), P.WHITE.to_hex()
    assert len(plain) == 4 and hexes(half) == [red, red, white, white, white]
    assert half.width == pytest.approx(plain.width, abs=.05)
    assert len(P.Text("office", gradient=(P.RED, P.BLUE))) == 4
    assert len(P.Text("office", disable_ligatures=True)) == 6


def test_a_gradient_runs_over_the_text_or_over_words_of_it(tool):
    whole = P.Text("abc", gradient=(P.RED, P.BLUE))
    assert hexes(whole)[::2] == [P.RED.to_hex(), P.BLUE.to_hex()]
    part = P.Text("abc abc", t2g={"abc": (P.RED, P.BLUE)}, t2c={"[1:2]": P.GREEN})
    assert hexes(part)[:3] == [P.RED.to_hex(), P.GREEN.to_hex(), P.BLUE.to_hex()] and hexes(part)[5] == P.BLUE.to_hex()


def test_a_part_of_a_letter_is_refused_by_name(tool):
    with pytest.raises(Exception, match='characters 1 to 3 begin at 1, inside "e\u0301"'):
        P.Text("e\u0301a", t2w={"[1:3]": P.BOLD}).width  # noqa: B018
    with pytest.raises(ValueError, match="'f' is a part of one glyph of Text 'office', 'ffi'.*disable_ligatures=True"):
        P.Text("office").select("f")[0]


def test_letters_are_selected_by_words(tool):
    text = P.Text("to be or not to be")
    assert len(text.select("to")) == 4 and len(text.select("to be", 2)) == 4
    assert text.select("to be", 2)[0] is text[9]
    with pytest.raises(ValueError, match="'we' is not in Text"):
        text.select("we")
    with pytest.raises(ValueError, match="'be' is in Text 'to be or not to be' 2 times, so there is no occurrence=3"):
        text.select("be", 3)


def test_manims_long_names_are_the_same_words(tool):
    short, long = P.Text("ab", t2c={"a": P.RED}), P.Text("ab", text2color={"a": P.RED})
    assert hexes(short) == hexes(long)
    with pytest.raises(TypeError, match="text2color= and t2c= are the same"):
        P.Text("ab", t2c={"a": P.RED}, text2color={"b": P.RED})


def test_a_face_that_lacks_what_a_part_asks_for_is_warned_of(tool):
    with pytest.warns(FontWeightWarning, match="ITALIC is drawn upright: Noto Sans Mono"):
        P.Text("a mono", font="monospace", t2s={"mono": P.ITALIC})


def test_a_tab_goes_to_the_next_stop(tool):
    a, b = P.Text("a\tb", font="monospace"), P.Text("a   b", font="monospace")
    assert a.text == b.text and a.width == b.width


# -- lines ------------------------------------------------------------------------------------
def test_lines_stand_to_one_another(tool):
    def ends(align):
        text = P.Text("a\nbbbbbb\ncc", align=align)
        lines = [text.select(w) for w in ("a", "bbbbbb", "cc")]
        return [(float(line.get_left()[0]), float(line.get_center()[0]), float(line.get_right()[0])) for line in lines]

    for align, k in (("left", 0), ("center", 1), ("right", 2)):
        assert np.ptp([e[k] for e in ends(align)]) < .05, align
    assert np.ptp([e[1] for e in ends("left")]) > .5
    with pytest.raises(ValueError, match='"left", "center" or "right"'):
        P.Text("a", align=P.LEFT)


def test_a_text_that_says_nothing_of_its_parts_is_set_as_it_was(tool):
    assert P.Text("a\nb").node.style.font_family == "Noto Serif"
    assert P.Text("a", t2w={"b": P.BOLD}, t2c={}).node.style.font_family == "Noto Serif"


def test_a_text_takes_its_parts_with_it_through_a_change_of_words(tool):
    a, b = P.Text("one bold word", t2w={"bold": P.BOLD}), P.Text("two words", t2w={"words": P.BOLD}, t2c={"two": P.RED})
    scene = P.Scene(fps=10)
    scene.play(P.Transform(a, b))
    scene.play(P.ReplacementTransform(a, P.Text("three")))
    assert b.copy().node.style == b.node.style != a.node.style
    scene.to_wire()


# -- Paragraph --------------------------------------------------------------------------------
def test_a_paragraphs_lines_are_its_members(tool):
    par = P.Paragraph("ask", "", "what a\nnumber", alignment="right", t2c={"a": P.RED})
    assert len(par) == 4 and [line.text for line in par] == ["ask", "", "what a", "number"]
    assert [len(line) for line in par] == [3, 0, 5, 6] and par.text == "ask\n\nwhat a\nnumber"
    rights = [float(par[i].get_right()[0]) for i in (0, 2, 3)]
    assert np.ptp(rights) < .05 and par[0].get_center()[1] > par[3].get_center()[1]
    par[3].set_color(P.BLUE)
    assert hexes(par[2]) != hexes(par[3]) and par[2].select("a").submobjects == [par[2][2], par[2][4]]
    assert len(par.chars) == 4 and par.lines == [list(par), ["right"] * 4]


def test_a_copy_of_a_paragraph_has_lines_of_its_own(tool):
    par = P.Paragraph("ab", "cd")
    other = par.copy()
    other[1].set_color(P.RED)
    assert hexes(par[1]) == [P.WHITE.to_hex()] * 2 and other[1].text == "cd"
    assert lefts(other[1]) == lefts(par[1])


# -- MarkupText -------------------------------------------------------------------------------
def test_markup_is_the_text_that_t2x_writes(tool):
    tags = P.MarkupText('a <b>bold</b> <i>word</i> <span foreground="#FF0000">red</span>')
    text = P.Text("a bold word red", t2w={"bold": P.BOLD}, t2s={"word": P.ITALIC}, t2c={"red": "#FF0000"})
    assert tags.text == text.text and tags.node.style == text.node.style and hexes(tags) == hexes(text)


def test_scripts_are_smaller_and_off_the_line(tool):
    water = P.MarkupText("H<sub>2</sub>O<sup>+</sup>")
    h, two, o, plus = water
    assert two.height < .75 * h.height and two.get_bottom()[1] < h.get_bottom()[1] < plus.get_bottom()[1]
    assert o.get_bottom()[1] == pytest.approx(h.get_bottom()[1], abs=.03)
    assert water.text == "H2O+" and water.markup == "H<sub>2</sub>O<sup>+</sup>"


def test_sizes_are_shares_of_the_text(tool):
    a, b, c, d, e = P.MarkupText('x<big>x</big><span size="200%">x</span><span size="10pt">x</span><small><small>x</small></small>')
    assert [m.height / a.height for m in (b, c, d, e)] == pytest.approx([1.2, 2, 1, 1 / 1.44], abs=.02)


def test_a_line_under_letters_has_their_colours_or_its_own(tool):
    text = P.MarkupText('<u>one <span foreground="red">two</span></u> <span strikethrough="true" strikethrough_color="blue">x</span>')
    letters, lines = text[:len(text.chars)], text[len(text.chars):]
    assert hexes(lines) == ["#FFFFFF", "#FF0000", "#0000FF"] and len(letters) == 7
    assert lines[0].get_right()[0] == pytest.approx(float(lines[1].get_left()[0]), abs=1e-3)
    assert lines[0].get_top()[1] < letters[0].get_bottom()[1] < lines[2].get_bottom()[1]


@pytest.mark.parametrize("markup, says", [
    ("3 < 4", "a < that begins no tag is written &lt;"),
    ("<b><i>x</b></i>", "a tag is closed that is not the last one opened"),
    ("<em>x</em>", "write <i>"),
    ("<br/>", r"a line ends with \\n"),
    ('<span wieght="bold">x</span>', "write weight="),
    ('<span background="red">x</span>', "BackgroundRectangle"),
    ('<span foreground="rred">x</span>', "there is no colour 'rred'"),
    ('<span size="huge">x</span>', '"150%"'),
    ('<span font_features="zzzz">x</span>', "Noto Serif has no feature 'zzzz'"),
    ('<gradient from="RED" to="BLUE" offset="1">x</gradient>', "leave it out"),
    ('<color col="red">x</color>', "<span foreground="),
])
def test_what_markup_cannot_say_is_refused_with_what_to_write(tool, markup, says):
    with pytest.raises(ValueError, match=says):
        P.MarkupText(markup)


def test_nothing_warns_where_nothing_is_lost(tool):
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        P.MarkupText("<b>a</b> <i>b</i> <tt>c</tt>")
