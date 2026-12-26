"""Letters set apart (`letter_spacing`): against the same words set without, letter by letter."""

from __future__ import annotations

import random
import shutil

import numpy as np
import pytest

import palladion as P
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.plot.regions import at_base
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

from .test_own_fonts import CRATE, beside  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]
APART = 48 / 72  # an em of a text at the font size it has where none is given
KOREAN = CRATE / "tests/fonts/GowunBatang-subset.ttf"


def lefts(letters) -> np.ndarray:
    x = np.array([float(letter.get_left()[0]) for letter in letters])
    return x - x[0]


def further(spaced, plain) -> np.ndarray:
    """How much further from its first each letter stands than it did, in ems."""
    return (lefts(spaced) - lefts(plain)) / APART


# -- how letters stand -------------------------------------------------------------------------
@pytest.mark.parametrize("by", [.05, .3, -.04])
def test_every_letter_and_every_space_takes_the_same(by):
    words = "AVATAR To 12, Wo"
    spaced, plain = P.Text(words, letter_spacing=by), P.Text(words, disable_ligatures=True)
    places = [i for i, c in enumerate(words) if c != " "]
    assert further(spaced, plain) == pytest.approx([by * i for i in places], abs=2e-3), "kerned as it was"
    assert spaced.width - plain.width == pytest.approx(by * (len(words) - 1) * APART, abs=2e-3)
    assert spaced.letter_spacing == by and spaced.get_center() == pytest.approx([0, 0, 0], abs=1e-9)
    assert spaced.scale(2).letter_spacing == by == spaced.copy().letter_spacing


def test_letters_set_apart_are_letters_and_not_one_glyph():
    assert len(P.Text("office")) == 4 and len(P.Text("office", letter_spacing=.05)) == 6
    text = P.Text("an office", letter_spacing=.05, t2c={"f": P.RED})
    assert [i for i, a in enumerate(text) if a.get_color() == P.Color(P.RED)] == [3, 4]
    assert len(text.select("ffi")) == 3 and text.select("office")[0] is text[2]
    joined = P.Font("Noto Serif", features={"liga": 1})
    assert len(P.Text("office", letter_spacing=.05, font=joined)) == 4, "but where the author asks for it"


def test_no_spacing_says_nothing():
    assert P.Text("a", letter_spacing=0).node.style == P.Text("a").node.style
    assert P.Text("a").letter_spacing == 0 and P.Text("office", letter_spacing=0).node.style.font_family == "Noto Serif"


def test_korean_is_set_apart_syllable_by_syllable(beside):  # noqa: F811
    shutil.copy(KOREAN, beside / "fonts/Gowun.ttf")
    words = "별이 지는 밤, AVo"
    spaced, plain = (P.Text(words, font="fonts/Gowun.ttf", letter_spacing=by) for by in (.1, 0))
    places = [i for i, c in enumerate(words) if c != " "]
    assert len(spaced) == len(places)
    assert further(spaced, plain) == pytest.approx([.1 * i for i in places], abs=2e-3)
    assert list(spaced.select("지는")) == [spaced[2], spaced[3]]
    mixed = P.Text("별이 star", letter_spacing=.1, t2f={"별이": "fonts/Gowun.ttf"})
    assert len(mixed) == 6 and mixed.select("star").width == pytest.approx(P.Text("star", letter_spacing=.1).width, abs=2e-3)


# -- its parts, its lines and its kin ----------------------------------------------------------
def test_a_part_in_a_style_of_its_own_is_set_apart_as_the_text_is():
    text = P.Text("one bold word", letter_spacing=.1, t2w={"bold": P.BOLD}, t2s={"word": P.ITALIC}, t2c={"wo": P.RED})
    alone = [P.Text("one", letter_spacing=.1), P.Text("bold", weight=P.BOLD, letter_spacing=.1), P.Text("word", slant=P.ITALIC, letter_spacing=.1)]
    assert [text.select(t.text).width for t in alone] == pytest.approx([t.width for t in alone], abs=2e-3)
    assert text.select("bold") is not None and len(text) == 11


def test_markup_and_paragraphs_take_it_too():
    markup = P.MarkupText("a <b>bold</b> word", letter_spacing=.1)
    assert markup.node.style == P.Text("a bold word", t2w={"bold": P.BOLD}, letter_spacing=.1).node.style
    par = P.Paragraph("wide line", "no", alignment="center", letter_spacing=.2)
    assert par[0].width == pytest.approx(P.Text("wide line", letter_spacing=.2).width, abs=2e-3)
    assert float(par[1].get_center()[0]) == pytest.approx(float(par[0].get_center()[0]), abs=.02), "centred by its letters"
    code = P.Code(code_string="ab = 1", language="python", paragraph_config={"letter_spacing": .1})
    assert code.code_lines.letter_spacing == .1


def test_a_span_has_a_spacing_of_its_own():
    text = P.MarkupText('a <span letter_spacing=".2em">CAP</span> b')
    assert text.select("CAP").width == pytest.approx(P.Text("CAP", letter_spacing=.2).width, abs=2e-3)
    ten = P.MarkupText('<span letter_spacing="2pt">CAP</span>'), P.MarkupText('<span letter_spacing="2048">CAP</span>')
    assert [t.width for t in ten] == pytest.approx([P.Text("CAP", letter_spacing=.2).width] * 2, abs=2e-3)
    near = P.MarkupText('AB <span letter_spacing="0">office</span>', letter_spacing=.2)
    assert near.select("office").width == pytest.approx(P.Text("office").width, abs=2e-3)
    for wrong in ("wide", "-1em"):
        with pytest.raises(ValueError, match=r'<span letter_spacing=.*"\.05em"'):
            P.MarkupText(f'<span letter_spacing="{wrong}">x</span>')


def test_it_breaks_into_lines_by_the_width_it_has():
    words = " ".join(["nab"] * 14)

    def placed(**more):
        t = P.Text(words, **more)
        P.Grid(width=3.2, height=9, areas=["a"]).area("a").place(t)
        return t

    text, plain = placed(letter_spacing=.2), placed()
    assert text.text.count("\n") > plain.text.count("\n") and text.width <= 3.2 + 1e-6
    column = P.Text(words, letter_spacing=.2)
    scene = P.Scene()
    scene.add(P.Flex(column, direction="column", width=3.2))
    scene.to_wire()
    longest = max((P.Text(line, letter_spacing=.2) for line in text.text.split("\n")), key=lambda t: t.width)
    assert text.width == pytest.approx(longest.width * text.node.scale[0], abs=2e-3)
    assert column.width == pytest.approx(longest.width, abs=2e-3)


@pytest.mark.parametrize("by", [.05, .3])
def test_a_number_in_a_texts_face_is_set_apart_as_the_text_is(by):
    face, rng, v = dict(font="Noto Serif", letter_spacing=by), random.Random(5), P.ValueTracker(0.5)
    n = P.DecimalNumber(-1234.5, unit=" °C", **face)
    t = P.Text("–1,234.50 °C", **face)
    assert (n.width, n.height) == pytest.approx((t.width, t.height), abs=1e-6)
    n = P.DecimalNumber(v.value, num_decimal_places=1, unit=" °C", value_range=(-2000, 2000), **face)
    for value in [0.5, *(round(rng.uniform(-1, 1) * rng.choice((9, 99, 1999)), 1) for _ in range(12))]:
        v.set_value(value)
        l, r, *_ = (float(at_base(c, "a number")) for c in n._follow.layout.box)
        assert r - l == pytest.approx(P.Text(f"{value:,.1f} °C".replace("-", "–"), **face).width, abs=3e-3), value


# -- a line of words and numbers ---------------------------------------------------------------
def em(part) -> float:
    return part.node.style.font_size


def gaps(line) -> list[float]:
    """The room between each part and the next, in ems of its words."""
    parts = list(line)
    return [float(b.get_left()[0] - a.get_right()[0]) / em(parts[0]) for a, b in zip(parts, parts[1:])]


@pytest.mark.parametrize("face", [dict(mob_class=P.Text), {}])
def test_a_readout_is_set_apart_at_its_joins_and_in_its_numbers(face):
    def line(by, **own):
        return P.Readout("speed ", P.DecimalNumber(1234.5, font_size=48, **face, **own), " km, ", P.MathTex("x^2"), "of",
                         P.Integer(7, font_size=48, **face), letter_spacing=by)

    plain, wide = line(0), line(.1)
    assert np.subtract(gaps(wide), gaps(plain)) == pytest.approx([.2, .2, .2, .1, .1], abs=2e-3), "twice at a space, once where parts touch"
    assert (wide[0].width - plain[0].width) / em(wide[0]) == pytest.approx(.1 * 4, abs=2e-3)
    assert (wide[1].width - plain[1].width) / em(wide[1]) == pytest.approx(.1 * (len(plain[1]) - 1), abs=2e-3)
    assert wide[3].width == pytest.approx(plain[3].width, abs=1e-6), "an equation is no word"
    if face:
        assert wide[1].width == pytest.approx(P.Text("1,234.50", letter_spacing=.1).width, abs=2e-3)
        assert line(.1, letter_spacing=.3)[1].width == pytest.approx(P.Text("1,234.50", letter_spacing=.3).width, abs=2e-3), "its own"
        assert line(.1, letter_spacing=0)[1].width == pytest.approx(plain[1].width, abs=1e-6)
    else:
        assert line(.1, digit_buff_per_font_unit=.002)[1].width == pytest.approx(line(0, digit_buff_per_font_unit=.002)[1].width, abs=1e-6)


@pytest.mark.parametrize("face", [dict(mob_class=P.Text), {}])
def test_a_number_that_changes_is_set_apart_in_its_line(face):
    v = P.ValueTracker(3.5)

    def line(by, value):
        return P.Readout("t =", P.DecimalNumber(value, num_decimal_places=1, value_range=(0, 200), unit=" s" if face else r"\\,s", **face), "now",
                         letter_spacing=by, font_size=48)

    plain, wide = line(0, v.value), line(.1, v.value)
    for value, letters in ((3.5, 4), (12.0, 5), (140.5, 6)):
        v.set_value(value)
        ends = [[float(at_base(c, "a number")) for c in at[1]._follow.layout.box[:2]] for at in (plain, wide)]
        more = (np.ptp(ends[1]) - np.ptp(ends[0])) / em(wide[1])
        assert more == pytest.approx(.1 * (letters if face else letters - 1), abs=4e-3), value
    s = P.Scene(fps=10)
    s.add(wide)
    s.play(v.animate.set_value(100))
    s.to_wire()


def test_a_number_keeps_what_its_author_did_to_it_when_a_line_sets_it_apart():
    n = P.DecimalNumber(12.5, mob_class=P.Text)
    n[0].set_color(P.RED)
    n[1].shift(.1 * P.UP)
    digits, high = list(n), float(n[1].get_bottom()[1] - n[0].get_bottom()[1])
    line = P.Readout("a", n, letter_spacing=.2)
    assert list(line[1]) == digits and n[0].get_color() == P.Color(P.RED)
    assert float(n[1].get_bottom()[1] - n[0].get_bottom()[1]) == pytest.approx(high, abs=1e-6)
    n.set_value(98.5)
    assert n.width == pytest.approx(P.Text("98.50", letter_spacing=.2).width, abs=2e-3), "and what it shows next is set as it was"
    with pytest.raises(ValueError, match="include_background_rectangle.*letter_spacing="):
        P.Readout("a", P.DecimalNumber(1, include_background_rectangle=True), letter_spacing=.2)
    with pytest.raises(ValueError, match="letter_spacing is what is added"):
        P.Readout(P.Integer(1), letter_spacing="wide")


@pytest.mark.parametrize("given", [dict(letter_spacing=.1), dict(letter_spacing=0), dict(weight=P.BOLD), dict(slant=P.ITALIC), {}])
def test_a_word_about_a_number_leaves_it_in_the_themes_face(given):
    was = P.set_theme(number_font="sans-serif")
    try:
        assert "Noto Sans" in P.DecimalNumber(1.5, **given).node.style.font_family
        assert "Noto Serif" in P.DecimalNumber(1.5, mob_class=P.Text, **given).node.style.font_family
        assert "Noto Serif" in P.DecimalNumber(1.5, font="serif", **given).node.style.font_family
    finally:
        P.set_theme(was)
    assert not given or "Noto Serif" in P.DecimalNumber(1.5, **given).node.style.font_family


# -- what it does not take ---------------------------------------------------------------------
@pytest.mark.parametrize("wrong", [-1, -1.5, None, "1", True, float("nan"), float("inf")])
def test_what_is_no_spacing_is_refused(wrong):
    for make in (P.Text, P.MarkupText, P.Paragraph):
        with pytest.raises(ValueError, match="letter_spacing is .* em of its size: .05"):
            make("nab", letter_spacing=wrong)


def test_a_text_is_set_once_and_changes_its_spacing_by_becoming_another():
    text, v = P.Text("office", letter_spacing=.02), P.ValueTracker(.1)
    for change in (lambda: setattr(text, "letter_spacing", .2), lambda: text.set(letter_spacing=.2),
                   lambda: P.Text("office", letter_spacing=v.value)):
        with pytest.raises((ValueError, AttributeError), match=r"P\.Transform\(text, P\.Text\(words, letter_spacing=\.2\)\)"):
            change()
    # what it says to write
    words, scene, wide = "office", P.Scene(fps=10), P.Text("office", letter_spacing=.2).width
    scene.add(text)
    scene.play(P.Transform(text, P.Text(words, letter_spacing=.2)))
    assert text.width == pytest.approx(wide, abs=1e-6)
    scene.to_wire()
