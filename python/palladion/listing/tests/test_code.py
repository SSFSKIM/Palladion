"""`Code`: a program on a card, addressed by its lines and words, and what a morph of one into another moves."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.morph.transform import ReplacementTransform, Transform

ONE = "def area(r):\n    # by hand\n    return PI * r**2\n\nprint(area(2))"
TWO = "PI = 3\n\ndef area(r):\n    return PI * r**2\n\nprint(area(12))"


def listing(program: str = ONE, **more) -> P.Code:
    return P.Code(code_string=program, language="python", **more)


def hexes(letters) -> set[str]:
    return {letter.get_color().to_hex() for letter in letters}


# -- what it shows -----------------------------------------------------------------------------
def test_a_listing_is_a_card_numbers_and_lines(tool):
    code = listing()
    card, numbers, lines = code
    assert (card, numbers, lines) == (code.background, code.line_numbers, code.code_lines)
    assert code.text == ONE and [n.text for n in numbers] == list("12345") and [line.text for line in lines] == ONE.split("\n")
    assert np.allclose(code.get_center(), 0) and np.allclose(card.get_center(), 0)
    assert lines.get_left()[0] > numbers.get_right()[0] > card.get_left()[0]
    for n, letter, occurrence in ((1, "f", 1), (2, "h", 1), (5, "r", 6)):
        assert code.select(letter, occurrence).get_bottom()[1] == pytest.approx(numbers[n - 1].get_bottom()[1], abs=.01)


def test_words_have_colours_by_what_they_are(tool):
    code = listing()
    keyword, comment = hexes(code.select("def")), hexes(code.select("# by hand".replace(" ", " ")))
    assert keyword == hexes(code.select("return")) and len({*keyword, *comment, *hexes(code.select("area", 1)), *hexes(code.select("2", 1))}) == 4
    assert hexes(code.line_numbers) != hexes(code.select("PI"))
    other = listing(formatter_style="monokai")
    assert hexes(other.select("def")) == {"#66D9EF"} and other.background.get_fill_color().to_hex() == "#272822"


def test_a_program_between_quotes_is_shown_without_its_indentation_and_blank_lines(tool):
    code = listing("""
        def f():
        \treturn 1

    """)
    assert code.text == "def f():\n    return 1"


def test_a_file_beside_the_script_says_its_language(tool, tmp_path, monkeypatch):
    from palladion.core import invocation

    (tmp_path / "sort.py").write_text("\ndef f(x):\n\treturn x\n\n")
    (tmp_path / "scene.py").write_text("")
    monkeypatch.setattr(invocation, "scene_script", lambda: tmp_path / "scene.py")
    monkeypatch.setenv("PALLADION_BLOB_ROOT", str(tmp_path / "blobs"))
    code = P.Code("sort.py")
    assert code.text == "\ndef f(x):\n    return x", "its lines keep their numbers"
    assert hexes(code.select("def")) == hexes(listing().select("def"))
    assert hexes(code.with_code("def g(): pass").select("def")) == hexes(code.select("def"))
    with pytest.raises(ValueError, match="no file 'sorted.py'.*code_string="):
        P.Code("sorted.py")


def test_the_card_goes_about_the_lines_and_not_their_ink(tool):
    assert listing("ace\nace").height == listing("jpg\nLbd").height == listing("a\nb", background_config={"buff": .3}).height
    small, wide = listing("a"), listing("a", background_config={"buff": (.6, .3), "stroke_color": "maroon"})
    assert wide.width == pytest.approx(small.width + .6) and wide.height == pytest.approx(small.height)
    window = listing("a", background="window")
    assert window.height > small.height and len(window.background.submobjects[0]) == 3, "a bar with three buttons"
    bare = listing(ONE, background=None, add_line_numbers=False)
    assert list(bare) == [bare.code_lines] and bare.background is None and bare.line_numbers is None


def test_a_line_and_words_are_named_by_what_an_author_sees(tool):
    code = listing(line_numbers_from=41)
    assert code.line(43).text == "    return PI * r**2" and len(code.line(41, 43)) == 3
    assert len(code.select("area")) == 8 and code.select("area", 2)[0] is code.line(45)[6]
    with pytest.raises(ValueError, match="the lines of this Code are 41 to 45"):
        code.line(3)
    with pytest.raises(ValueError, match="'volume' is not in this Code"):
        code.select("volume")


def test_focus_dims_the_other_lines_and_gives_the_light_back(tool):
    code = listing()
    code.focus(3)
    assert [float(line[0].fill_opacity) for line in code.code_lines if len(line)] == [.3, .3, 1, .3]
    assert float(code.line_numbers[0][0].fill_opacity) == .3
    code.focus()
    assert {float(g.fill_opacity) for line in code.code_lines for g in line} == {1.0}


def test_a_band_lies_over_whole_lines_across_the_card(tool):
    flat = listing()
    turned, with_it = listing(), listing().band(3, 4)
    for m in (turned, with_it):
        m.scale(.8, about_point=P.ORIGIN).shift(2 * P.RIGHT).rotate(.3, about_point=P.ORIGIN)
    assert np.allclose(turned.band(3, 4).get_vertices(), with_it.get_vertices())
    band = flat.band(1)
    assert band.width == pytest.approx(flat.width - .12) and band.get_top()[1] < flat.get_top()[1]
    assert band.get_bottom()[1] == pytest.approx(flat.band(2).get_top()[1]) and flat.band(1, 5).height == pytest.approx(5 * band.height)


# -- what is refused ---------------------------------------------------------------------------
@pytest.mark.parametrize("make, says", [
    (lambda: P.Code("x = 1\ny = 2"), "a program given as a string is code_string="),
    (lambda: P.Code(), "Code is of a file"),
    (lambda: P.Code("a.py", code_string="x", language="python"), "not of both"),
    (lambda: P.Code(code_string="x = 1"), 'needs language=, "python" say'),
    (lambda: P.Code(code_string="x", language="pyton"), "near it are python"),
    (lambda: listing("x", formatter_style="monokay"), "near it are monokai"),
    (lambda: listing("x", background="round"), '"rectangle", "window" or None'),
    (lambda: listing("  \n"), "there is no program in code_string"),
    (lambda: P.Code(file_name="a.py"), "Code takes no file_name=: write code_file"),
    (lambda: listing("x", style="vim"), "write formatter_style"),
    (lambda: listing("x", insert_line_no=False), "write add_line_numbers"),
    (lambda: listing("x", paragraph_config={"alignment": "center"}), "the lines of a program begin at the left"),
    (lambda: listing("x").code, "write `code_lines`"),
    (lambda: listing("x").background_mobject, "write background"),
])
def test_what_it_does_not_take_is_said_with_what_to_write(tool, make, says):
    with pytest.raises((ValueError, TypeError, AttributeError), match=says):
        make()


# -- another program --------------------------------------------------------------------------
def test_another_program_has_its_settings_its_size_and_its_place(tool):
    code = listing(font_size=20, background="window", formatter_style="nord").scale(1.5).shift(P.UP + P.LEFT)
    other = code.with_code(TWO)
    assert np.allclose(other.background.get_corner(P.UL), code.background.get_corner(P.UL))
    assert other.code_lines.font_size == pytest.approx(30) and hexes(other.select("def")) == hexes(code.select("def"))
    assert other.text == TWO and code.text == ONE
    bare = listing(background=None)
    assert np.allclose(bare.with_code(ONE + "\n\nx").line(1).get_center(), bare.line(1).get_center())
    assert code.with_code("x", language="c", add_line_numbers=False).line_numbers is None


@pytest.fixture
def played(monkeypatch):
    """The pairs of each morph a scene is built with, as (what is at its start, what at its end, its share of the play)."""
    from palladion.morph.morphing import Morphing

    out, real = [], Morphing._set_up

    def said(end):
        h = getattr(end.handle, "handle", end.handle)
        letter = getattr(h, "item", None)
        what = type(h).__name__ if letter is None else h._typeset_from.encode()[slice(*letter.source)].decode()
        return None if end.faded or type(end.handle).__name__ == "_FadedCopy" else what

    def set_up(self):
        made = real(self)
        out.append([(said(p.source), said(p.target), p.source.when) for p in made])
        return made

    monkeypatch.setattr(Morphing, "_set_up", set_up)
    return out


def morph(kind, a, b, played):
    scene = P.Scene(fps=10)
    scene.add(a)
    scene.play(kind(a, b))
    scene.to_wire()
    return played[-1]


@pytest.mark.parametrize("kind", [ReplacementTransform, Transform])
def test_what_stays_moves_and_what_goes_and_comes_fades_where_it_stands(tool, kind, played):
    got = morph(kind, listing("a = 1\nb = 2"), listing("b = 2\nc()"), played)
    stay = [(x, y) for x, y, _ in got if x is not None and y is not None]
    assert stay == [("RoundedRectangle", "RoundedRectangle"), ("1", "1"), ("2", "2"), ("b", "b"), ("=", "="), ("2", "2")]
    assert [x for x, y, _ in got if y is None] == ["a", "=", "1"] and [y for x, y, _ in got if x is None] == ["c", "(", ")"]
    out, move, come = ({w for x, y, w in got if pick(x, y)} for pick in (
        lambda x, y: y is None, lambda x, y: x and y, lambda x, y: x is None))
    assert [len(s) for s in (out, move, come)] == [1, 1, 1]
    assert max(out)[1] < max(come)[0] and max(out)[0] < max(move)[0] < max(come)[0]


def test_a_listing_with_a_card_and_one_without_fade_what_only_one_has(tool, played):
    bare = listing("a", background=None, add_line_numbers=False)
    got = morph(ReplacementTransform, bare, listing("a", background="window"), played)
    assert got[0][:2] == (None, "RoundedRectangle") and ("a", "a") in [p[:2] for p in got] and (None, "1") in [p[:2] for p in got]


def test_a_transform_after_a_transform_starts_from_what_is_shown(tool, played):
    scene = P.Scene(fps=10)
    a = listing("a = 1\nb = 2")
    b, c = a.with_code("b = 2"), a.with_code("b = 2\nd = 4")
    scene.add(a)
    scene.play(P.Transform(a, b))
    scene.play(P.Transform(a, c))
    scene.play(P.FadeOut(a))
    assert len(scene.to_wire()) > 0
    stay = [x for x, y, _ in played[-1] if x is not None and y is not None]
    assert sorted(stay)[1:] == ["2", "=", "Result", "b"] or len(stay) == 5, "the card, the number 1 and b = 2"


@pytest.mark.parametrize("name, ask", [
    ("with_code", lambda c: c.with_code("x")), ("line", lambda c: c.line(1)), ("select", lambda c: c.select("def")),
    ("band", lambda c: c.band(1)), ("focus", lambda c: c.focus(1)), ("focus", lambda c: c.animate.focus(1)),
])
def test_after_a_transform_it_is_asked_by_the_name_of_the_one_it_became(tool, name, ask):
    scene = P.Scene(fps=10)
    code = listing()
    scene.add(group := P.VGroup(code))
    scene.play(P.Transform(group, P.VGroup(code.with_code(TWO))))
    with pytest.raises(NotImplementedError, match=rf"^{name}.*Name that one: b = code.with_code\(two\).*b\.{name}\("):
        ask(code)


def test_one_line_that_shows_another_leaves_the_others_its_own(tool):
    scene = P.Scene(fps=10)
    code = listing()
    scene.add(code)
    scene.play(P.Transform(code.line(1), P.Text("def")))
    assert code.focus(2).line(2) is code.code_lines[1] and len(code.select("return")) == 6


def test_a_third_program_takes_the_place_of_the_second(tool):
    """Of the letters the third has not, some were drawn by the first change: they fade as it drew them."""
    scene = P.Scene(fps=10)
    code = listing("a = 1\nb = 2\nc = 3")
    scene.add(code)
    scene.play(P.Transform(code, code.with_code("a = 11\nbb = 2")))
    scene.play(code.animate.shift(P.UP))
    scene.play(P.Transform(code, listing("a")))
    scene.play(P.Transform(code, listing("a = 1\nb = 2\nc = 3")))
    assert len(scene.to_wire()) > 0


def test_a_listing_in_an_area_is_made_smaller_and_keeps_its_lines(tool):
    code = listing("x = '" + "a" * 60 + "'")
    lines = code.text
    whole = code.width
    code.scale(.5)
    assert code.width == pytest.approx(whole / 2) and code.text == lines
