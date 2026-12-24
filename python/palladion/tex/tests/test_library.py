"""Parts and selections on the typesetting library's own structure (C3 V6 M1, AD9), through
its tool, as the K3.f library reports it: a script attached to its nucleus, the pieces
a command adds carrying its range, each character of a text run its own.

Few tests here assert the library's raw tree or item counts: those that do are named
so in their docstrings."""

from __future__ import annotations

import pytest

from palladion.mobject.typeset import TypesetRequest
from palladion.tex import BulletedList, MathTex, Tex
from palladion.theme import RED, WHITE, Color


def texts(eq, collection) -> list[str]:
    src = eq.node.source.encode()
    return [src[a:b].decode() if (a, b) != (None, None) else "" for a, b in
            ((g.item.source or (None, None)) for g in collection)]


def test_the_tools_structure_keys_every_item_of_the_source(tool) -> None:
    src = r"\sqrt{x}+y_1"
    st = tool.structure(TypesetRequest("math", src))
    keys = st.keys()
    assert len(set(keys)) == len(keys) == len(st.items) > 0
    assert all(k[0] <= k[1] <= len(src.encode()) for k in keys if k[0] != 0xFFFFFFFF)
    inks = [it.ink for it in st.items if it.ink is not None]
    union = (min(b[0] for b in inks), min(b[1] for b in inks), max(b[2] for b in inks), max(b[3] for b in inks))
    assert st.ink == pytest.approx(union, abs=1e-6)
    assert tool.structure(TypesetRequest("math", "{}")).ink == (0.0, 0.0, 0.0, 0.0)  # draws nothing


def test_an_equation_reads_the_same_before_and_after_its_glyphs_are_declared(tool) -> None:
    eq = MathTex(r"\int_0^1 f(x)\,dx", "=", r"\frac{1}{2}")
    centre, width, top = eq.get_center(), eq.width, eq.get_top()
    _ = list(eq[0])
    assert eq.glyphs_declared
    assert eq.get_center() == pytest.approx(centre, abs=1e-6) and eq.width == pytest.approx(width, abs=1e-6)
    assert eq.get_top() == pytest.approx(top, abs=1e-6)


def test_parts_on_the_library(tool) -> None:
    """Asserts item counts of the library (stable under its announced change)."""
    assert [len(p) for p in MathTex("a^2", "+", "b^2")] == [2, 1, 2]
    # Manim 0.20.1 gives [1, 2] here: TeX ships the bar after the second part's marker.
    frac = MathTex(r"\frac{a", r"}{b}")
    assert [texts(frac, p) for p in frac] == [["a", r"\frac{a }{b}"], ["b"]]


def test_measured_cases_on_the_library(tool) -> None:
    # The pinned release: an empty equation has no parts and no size; a bullet is 0.105604
    # wide and white, whatever the list's colour and size.
    assert len(MathTex("")) == 0 and MathTex("{{}}").width == 0
    # A part seam is a token boundary (Manim compiles each of these to parts [1, 1]).
    pi = MathTex(r"\pi", "x", arg_separator="")
    assert [len(p) for p in pi] == [1, 1] and pi.node.source == r"\pi x"
    # A Tex keeps the author's string; the marker between the parts ends the control word.
    for eq, markers in ((Tex(r"$\pi", "x$"), (0, 4, 6)), (Tex(r"$\pi$", "$x$"), (0, 5, 8))):
        assert [len(p) for p in eq] == [1, 1] and eq.node.source == eq.tex_string
        assert eq.node.markers == markers
    quad = MathTex("a", "b", arg_separator=r"\quad")  # the boundary follows the separator
    assert [len(p) for p in quad] == [1, 1] and quad.node.source == r"a\quad b"
    assert MathTex(r"\sin", "x", arg_separator="h ").node.source == r"\sinh x"
    bullet = BulletedList("One", "Two", color=RED, height=2)[0][0]
    assert bullet.width == pytest.approx(0.105604, abs=1e-5) and bullet.get_fill_color() == Color(WHITE)


def test_a_term_is_found_whatever_wraps_it(tool) -> None:
    for src in ("a x^2 + 1", "ax^2+1", "x^2"):
        eq = MathTex(src)
        assert texts(eq, eq.select_term("x^2")) == ["x", "2"], src
        assert texts(eq, eq.select_term("x")) == ["x"], src
    frac = MathTex(r"1 + \frac{a}{b}")
    assert sorted(texts(frac, frac.select_term(r"\frac{a}{b}"))) == sorted(["a", "b", r"\frac{a}{b}"])


def test_a_selection_by_tex_means_the_same_term_after_the_source_before_it_is_edited(tool) -> None:
    def script(source: str):
        eq = MathTex(source)
        return eq, eq.get_part_by_tex("x^2")

    eq1, sel1 = script("a + x^2 = 1")
    eq2, sel2 = script(r"b + \frac{c}{2} + a + x^2 = 1")
    assert texts(eq1, sel1) == texts(eq2, sel2) == ["x", "2"]
    assert [g.item.glyph for g in sel1] == [g.item.glyph for g in sel2]
    assert [g.node.source_range for g in sel1] != [g.node.source_range for g in sel2]  # keys moved; the term did not


def test_a_scripted_term_after_a_run_is_a_node(tool) -> None:
    eq = MathTex("a+x_i^2")
    assert sorted(texts(eq, eq.select_term("x_i^2"))) == ["2", "i", "x"]


def test_pmod_pieces_are_reached_by_tex(tool) -> None:
    eq = MathTex(r"x \pmod{n}")
    sel = eq.select_tex(r"\pmod{n}")
    assert len(sel) == len(eq._structure.items) - 1  # every item but x


def test_not_slash_is_reached_by_tex(tool) -> None:
    eq = MathTex(r"\not= x")
    assert len(eq.select_tex(r"\not=")) == 2


def test_a_word_of_a_text_run_is_selected(tool) -> None:
    t = Tex("Hello world")
    assert len(t.select_tex("world")) == 5


def test_unknown_items_ligatures_and_extensibles_on_the_library(tool) -> None:
    """Asserts item counts of the library (as K3.f gives them, measured on its tool)."""
    two = MathTex(r"x \pmod{a} + y \pmod{b}")  # no node but the root holds both uses
    unknown = [g for g in two[0] if g.item.source is None]
    assert len(unknown) == 10 and not any(g is h for h in two.select_tex(r"\pmod{a}") for g in unknown)
    script = MathTex(r"\mathscr{A}", "+x")  # an unknown item, in the part of the glyph before it
    assert [len(p) for p in script] == [1, 2] and script[0][0].item.source is None
    assert list(script.get_part_by_tex(r"\mathscr{A}"))[0] is script[0][0]  # through its part
    office = Tex("office")  # one item over its three characters: taken only whole
    assert texts(office, office.select_tex("ffi")) == ["ffi"]
    with pytest.raises(ValueError, match="'ff' cuts the glyph 'ffi'.*isolate 'ff' at construction"):
        office.select_tex("ff").submobjects  # a span cutting a ligature is refused, not a partial selection
    arrow = MathTex(r"\overrightarrow{AB}")
    assert len(arrow[0]) == 3 and len(arrow.select_tex("A")) == 1 and len(arrow.select_tex(r"\overrightarrow{AB}")) == 3  # an assembly is one item carrying its command's range (40 pieces before the library merged them)
    typst = MathTex("typst:x")  # the source is TeX, whatever it starts with
    assert "".join(texts(typst, typst.select_tex("typst:x"))) == "typst:x" and len(typst[0]) == 7
    assert sorted(g.item.source for g in typst[0]) == [(i, i + 1) for i in range(7)]  # each its own byte


def test_an_item_with_a_node_and_no_range_on_the_library(tool) -> None:
    """Asserts item counts of the library (as K3.f gives them, measured on its tool)."""
    eq = MathTex(r"\newcommand{\ov}[1]{\overline{#1}} a", r"+ b\ov{c}")
    bar = next(g for g in eq.declare_glyphs() if g.item.rule)  # built by the macro: its node, no range
    assert bar.item.source is None and bar.item.node is not None
    # in the part of the glyph before it; a part's glyphs go in TeX's order, the bar above its letter first
    assert [texts(eq, p) for p in eq] == [["a"], ["+", "b", "", "c"]]
    assert (bar.node.source_range, bar.node.ordinal) == ((0xFFFFFFFF, 0xFFFFFFFF), 0)
    assert any(g is bar for g in eq.select_term(eq.node.source))
    assert not any(g is bar for g in eq.select_tex(eq.node.source))
    boxed = MathTex(r"\newcommand{\bx}[1]{\boxed{#1}}\bx{x}")
    frame = next(g for g in boxed.declare_glyphs() if g.item.rule)
    assert frame.item.source is None
    assert any(g is frame for g in boxed.select_term(boxed.node.source))
    assert not any(g is frame for g in boxed.select_tex(boxed.node.source))


def test_a_part_that_begins_with_a_script_on_the_library(tool) -> None:
    # Manim 0.20.1 attaches each script to the empty group between parts: part centres
    # -0.299, 0.065, 0.370, the ^i after the _W. Here both stack on the nucleus.
    eq = MathTex("x", "_W", "^i", arg_separator="")
    assert [len(p) for p in eq] == [1, 1, 1]
    (x,), (w,), (i,) = (list(p) for p in eq)
    right = x.get_right()[0]
    assert all(0 <= g.get_left()[0] - right < 0.1 for g in (w, i))
    assert max(w.get_left()[0], i.get_left()[0]) < min(w.get_right()[0], i.get_right()[0])


# A text run that opens like a Typst list item or heading was typeset as one until K3.f, which
# escapes the marker: each character one item with its own range, regular face, scale 1. Each
# case's `before` is what the tool gave before K3.f: `\text{1. One}` numbers a list (items "1" and "." with
# no range, glyphs 82 and 88); `\text{- a}` draws a generated bullet (glyph 199, no range, no
# node) for "-"; `\text{+ a}` numbers a list; `\text{= a}` is a heading, "a" alone in the bold
# face at 1.4 times its size; `\text{== a}` at 1.2 times; `\text{=== a}` bold at size.
def literal(t, tail: str) -> None:
    """`t` typesets its literal characters: one item per character that is not a space
    (`$` delimiters aside), each with a source range, in a regular face, and the items
    after the marker as tall as `tail` typeset alone."""
    items = [g.item for g in t.declare_glyphs()]
    chars = [c for s in t.tex_strings for c in s if not c.isspace() and c != "$"]
    assert len(items) == len(chars), [it.source for it in items]
    assert all(it.source is not None for it in items)
    assert all("Bold" not in (it.font or "") for it in items), [it.font for it in items]
    alone = [g.item for g in Tex(tail).declare_glyphs()]
    heights = [it.ink[3] - it.ink[1] for it in items[-len(alone):]]
    assert heights == pytest.approx([it.ink[3] - it.ink[1] for it in alone], abs=1e-9)


@pytest.mark.parametrize("opening, tail, before", [
    ("1. One", "One", "`\\text{1. One}` numbers a list: '1' and '.' carry no range"),
    ("- a", "a", "`\\text{- a}` draws a generated bullet (glyph 199, no range, no node) for '-'"),
    ("+ a", "a", "`\\text{+ a}` numbers a list: two generated items for '+'"),
    ("= a", "a", "`\\text{= a}` is a heading: 'a' alone, bold, at 1.4 times"),
    ("== a", "a", "`\\text{== a}` is a heading: 'a' alone, bold, at 1.2 times"),
    ("=== a", "a", "`\\text{=== a}` is a heading: 'a' alone, bold, at size"),
], ids=["numbered", "bullet", "plus", "heading-1", "heading-2", "heading-3"])
def test_a_run_opening_with_a_marker_is_literal(tool, opening, tail, before) -> None:
    literal(Tex(opening), tail)


@pytest.mark.parametrize("make, tail, before", [
    (lambda: Tex("A", "- B"), "B", "`\\text{A}\\text{- B}`: the second run opens a bullet list (glyph 199)"),
    (lambda: Tex(r"$x$", "= B"), "B", "lowers to `x\\text{= B}`: 'B' alone, bold, at 1.4 times"),
    (lambda: Tex(r"$x$- B"), "B", "lowers to `x\\text{- B}`: a generated bullet for '-'"),
    (lambda: Tex("A\n- B"), "B", "`\\text{A\\n- B}`: the line after the newline is a bullet list item"),
], ids=["second-argument", "after-math-heading", "after-math-bullet", "after-newline"])
def test_a_marker_where_a_run_starts_mid_line_is_literal(tool, make, tail, before) -> None:
    literal(make(), tail)


@pytest.mark.parametrize("text, tail", [("1) a", "a"), ("* a", "a"), ("-a", "-a")])
def test_openings_that_are_not_markers_are_literal(tool, text, tail) -> None:
    literal(Tex(text), tail)


# More Typst markup a text run's characters meet (the library owner's sweep; fixed by K3.f with
# the markers). `before` is what the tool gave before K3.f.
@pytest.mark.parametrize("text, tail, before", [
    ("a<b", "b", "`\\text{a<b}` does not compile: `<b` opens a label"),
    ("<a> b", "b", "`\\text{<a> b}` sets only `b`: `<a>` is a label"),
    ("a...", ".", "`\\text{a...}` sets two items: `...` is one ellipsis glyph (280)"),
    ("a-?b", "b", "`\\text{a-?b}` sets two items: `-?` is a soft hyphen and draws nothing"),
], ids=["label-unspaced", "label", "ellipsis", "soft-hyphen"])
def test_typst_markup_in_a_run_is_literal(tool, text, tail, before) -> None:
    literal(Tex(text), tail)


def test_a_spaced_less_than_in_a_run_is_literal(tool) -> None:
    """`\\text{a < b}` sets its three characters, each with its own range (before K3.f the
    `<` and `b` carried the whole run's range, not a generated item)."""
    literal(Tex("a < b"), "b")


@pytest.mark.parametrize("make, logo, letters", [
    (lambda: Tex(r"\LaTeX"), slice(None), "LATEX"), (lambda: Tex(r"$\LaTeX$"), slice(None), "LATEX"),
    (lambda: MathTex(r"\LaTeX"), slice(None), "LATEX"), (lambda: Tex(r"\TeX{} is"), slice(3), "TEX"),
    (lambda: Tex(r"in $x$ and \LaTeX\ too"), slice(-8, -3), "LATEX"),
])
def test_latex_and_tex_are_drawn_as_their_logos(tool, make, logo, letters) -> None:
    """The A raised and small, the E lowered, all closer than a word's letters: before, a paragraph
    refused the command and mathematics set the letters of "LATEX" on one line."""
    eq = make()
    drawn = [g.item for g in eq.declare_glyphs() if g.item.ink is not None][logo]
    assert "".join(eq.node.source.encode()[a:b].decode()[-1] for a, b in (i.source for i in drawn)) == letters
    bottom, top = ({c: i.ink[k] for c, i in zip(letters, drawn, strict=True)} for k in (1, 3))
    assert bottom["E"] < bottom["T"] - .1 and bottom["X"] == pytest.approx(bottom["T"], abs=.02)
    assert drawn[-2].ink[0] < drawn[-3].ink[2], "the E goes under the T's arm"
    if letters == "LATEX":
        assert bottom["A"] > bottom["T"] + .1 and top["A"] == pytest.approx(top["T"], abs=.02)


def test_a_logo_is_found_by_its_name_and_a_longer_command_is_left_alone(tool) -> None:
    t = Tex(r"written in \LaTeX, not \TeX")
    assert [len(t.select_tex(name)) for name in (r"\LaTeX", r"\TeX")] == [5, 3]
    assert t.tex_string == r"written in \LaTeX, not \TeX"
    assert MathTex(r"\LaTeX", engine="tex").tex_string == r"\LaTeX", "LaTeX itself knows its name"
    with pytest.raises(Exception, match="LaTeXe"):
        Tex(r"\LaTeXe").width


def test_a_logo_is_found_among_the_words_it_stands_in(tool) -> None:
    t = Tex(r"The \LaTeX{} way, $x + \TeX$, and ", r"\TeX")
    found = {r"The \LaTeX": 8, r"\LaTeX{} way": 8, r"x + \TeX": 5, r"$x + \TeX$, and": 9, r"\TeX": 3}
    assert {tex: len(t.get_part_by_tex(tex)) for tex in found} == found
    assert t.get_part_by_tex(r"\TeX") is t[1] and t.get_part_by_tex(r"The \TeX") is None
    assert [len(p) for p in t] == [21, 3] and t[1].get_tex_string() == r"\TeX"
    m = MathTex(r"\LaTeX", "=", r"\TeX", substrings_to_isolate=[r"\TeX"])
    assert [len(p) for p in m] == [5, 1, 3]
    red = Tex(r"on \LaTeX here", tex_to_color_map={r"\LaTeX": RED})
    assert [g.get_color() == Color(RED) for g in red[0]] == [False] * 2 + [True] * 5 + [False] * 4


@pytest.mark.parametrize("make, before", [
    (lambda: MathTex(r"x = \text{by \LaTeX, not $y$ but \TeX}"), 4), (lambda: Tex(r"\textbf{by \LaTeX}"), 2),
    (lambda: Tex(r"$x \text{ by \LaTeX}$"), 3), (lambda: Tex(r"\textit{a {b} \LaTeX}"), 2),
    (lambda: Tex("in $x", r"+ \LaTeX$"), 4)])
def test_a_logo_is_drawn_in_words_within_mathematics_and_the_other_way_about(tool, make, before) -> None:
    eq = make()
    glyphs = [g.item for g in eq.declare_glyphs() if g.item.ink is not None][before:before + 5]
    top = [i.ink[3] for i in glyphs]
    assert top[1] == pytest.approx(top[0], abs=.03) and glyphs[1].ink[1] > glyphs[0].ink[1] + .1, "the A raised"
    assert glyphs[3].ink[1] < glyphs[2].ink[1] - .1, "the E lowered"


def test_what_cannot_be_set_beside_a_logo_is_said_with_its_name(tool) -> None:
    """The message showed what the logo is spelled as."""
    from palladion.tex.source import Source, as_written

    for tex in (r"$$\LaTeX$$", r"\underline{by \TeX}"):  # display mathematics and \underline are not set in a paragraph
        with pytest.raises(ValueError) as said:
            Tex(tex).select_tex(tex)[0]
        assert repr(tex) in str(said.value) and "raisebox" not in str(said.value)
    for tex in (r"\LaTeX.", r"$x \TeX$ and \LaTeX, \TeX", r"\LaTeX now"):
        assert as_written(Source([tex], "", paragraph=True).source) == tex
