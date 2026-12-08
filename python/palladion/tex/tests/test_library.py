"""Parts and selections on the typesetting library's own structure (C3 V6 M1, AD9), through
its tool; and the library's known defects, each a test expected to fail today with
its witness, written against the structure as the library's fix will give it.

Few tests here assert the library's raw tree or item counts, since its tree is about
to change (scripts re-attached to their nucleus, items with no range given their
ancestor's, extensible assemblies as one item): those that do are named so in
their docstrings."""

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
    for eq in (MathTex(r"\pi", "x", arg_separator=""), Tex(r"$\pi", "x$"), Tex(r"$\pi$", "$x$")):
        assert [len(p) for p in eq] == [1, 1] and eq.node.source == r"\pi x"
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


@pytest.mark.xfail(strict=False, reason="K3: a second script takes the whole preceding run as its base: in "
                   "`a+x_i^2` the `^2` attaches to ClauseArgument [0, 5) `a+x_i`, so no node is `x_i^2`")
def test_defect_a_scripted_term_after_a_run_is_a_node(tool) -> None:
    eq = MathTex("a+x_i^2")
    assert sorted(texts(eq, eq.select_term("x_i^2"))) == ["2", "i", "x"]


@pytest.mark.xfail(strict=False, reason="K3: `\\pmod`'s parentheses and letters carry no source range and no syntax "
                   "node (items 1-4 and 6 of `x \\pmod{n}`: s0 = s1 = None, node None)")
def test_defect_pmod_pieces_are_reached_by_tex(tool) -> None:
    eq = MathTex(r"x \pmod{n}")
    sel = eq.select_tex(r"\pmod{n}")
    assert len(sel) == len(eq._structure.items) - 1  # every item but x


@pytest.mark.xfail(strict=False, reason="K3: `\\not`'s slash carries no source range and no syntax node (item 1 of "
                   "`\\not= x`: rule, s0 = s1 = None)")
def test_defect_not_slash_is_reached_by_tex(tool) -> None:
    eq = MathTex(r"\not= x")
    assert len(eq.select_tex(r"\not=")) == 2


@pytest.mark.xfail(strict=False, reason="K3: the glyphs of a text run of several words all carry the run's range "
                   "(`\\text{Hello world}`: ten items at [6, 17), the ItemText), so no word of it is selected")
def test_defect_a_word_of_a_text_run_is_selected(tool) -> None:
    t = Tex("Hello world")
    assert len(t.select_tex("world")) == 5
