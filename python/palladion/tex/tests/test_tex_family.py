"""Manim's `tex` family on selections (C3 V6 M1): names kept, each acting on a selection by
TeX substring; the constructor forms `tex_to_color_map`, `substrings_to_isolate` and
`{{ }}`."""

from __future__ import annotations

import pytest

from palladion.mobject import using_measure_provider
from palladion.tex import MathTex, TexSelection
from palladion.tex.source import prepare_tex_strings, split_double_braces
from palladion.tex.structure import Item, RecordedStructure, Structure
from palladion.theme import BLUE, RED, WHITE, Color


def colours(collection) -> list:
    return [g.get_fill_color() for g in collection]


def test_get_part_by_tex_is_the_first_occurrence_holding_glyphs(fake) -> None:
    eq = MathTex(r"\max x + x")
    assert eq.get_part_by_tex("y") is None and not eq.glyphs_declared  # Manim's None, asked of nothing
    part = eq.get_part_by_tex("x")  # the "x" of \max holds no item of its own
    assert isinstance(part, TexSelection) and [g.item.source for g in part] == [(5, 6)]


@pytest.mark.parametrize("args, isolate, expected", [
    # Measured on the pinned release (colours per glyph per part), but for the second
    # case, where Manim finds no key and colours nothing: here every occurrence.
    (("a", "=", "ab"), None, [[RED], [WHITE], [WHITE, WHITE]]),
    (("x^2 + x",), None, [[RED, WHITE, WHITE, RED]]),
    (("x^2 + x",), ["x"], [[RED, WHITE, WHITE, RED]]),
    (("a", "=", "ab"), ["a"], [[RED], [WHITE], [RED, WHITE]]),
], ids=["equal-argument", "no-key", "isolated", "argument-and-isolated"])
def test_set_color_by_tex_acts_on_manims_keys_else_on_occurrences(fake, args, isolate, expected) -> None:
    eq = MathTex(*args, substrings_to_isolate=isolate)
    eq.set_color_by_tex(args[0][0], RED)
    assert [colours(p) for p in eq] == [[Color(c) for c in part] for part in expected]
    eq.set_color(BLUE)  # a later colour of the whole reaches every glyph, as in Manim
    assert all(c == Color(BLUE) for p in eq for c in colours(p))


def test_get_part_by_tex_is_manims_group_where_a_key_matches(fake) -> None:
    eq = MathTex("a", "=", "ab")
    assert eq.get_part_by_tex("a") is eq[0]
    iso = MathTex("x^2 + x", substrings_to_isolate=["x"])
    assert [g.item.source for g in iso.get_part_by_tex("x")] == [(0, 1)]
    assert [g.item.source for g in iso.get_part_by_tex("2")] == [(2, 3)]  # Manim: None, no key


def test_an_empty_string_to_isolate_is_refused(fake) -> None:
    # The pinned release never returns from either constructor.
    with pytest.raises(ValueError, match="non-empty"):
        MathTex("a+b", substrings_to_isolate=[""])
    with pytest.raises(ValueError, match="non-empty"):
        MathTex("a+b", tex_to_color_map={"": RED})


def test_set_color_by_tex_of_an_absent_string_changes_nothing(fake) -> None:
    eq = MathTex("a+b")
    assert eq.set_color_by_tex("z", RED) is eq and not eq.glyphs_declared


def test_set_opacity_by_tex_with_the_remaining_opacity(fake) -> None:
    eq = MathTex("a", "+", "b")
    eq.set_opacity_by_tex("b", opacity=0.8, remaining_opacity=0.2)
    assert [g.get_fill_opacity() for p in eq for g in p] == [0.2, 0.2, 0.8]


def test_tex_to_color_map_colours_at_construction(fake) -> None:
    eq = MathTex("a^2 + b^2 = c^2", tex_to_color_map={"a": RED, "c": BLUE})
    assert len(eq) == 1  # isolating makes no part, as in Manim 0.20.1
    assert eq.substrings_to_isolate == ["a", "c"] and eq.tex_to_color_map == {"a": RED, "c": BLUE}
    assert colours(eq[0]) == [Color(RED), Color(WHITE), Color(WHITE), Color(WHITE), Color(WHITE), Color(WHITE),
                              Color(BLUE), Color(WHITE)]
    iso = MathTex("x^2 + x", substrings_to_isolate=["x"])
    assert iso.substrings_to_isolate == ["x"] and not iso.glyphs_declared


@pytest.mark.parametrize("given, parts", [
    # Manim's own cases (its docstring and the pinned release, measured).
    (["{{ a^2 }} + {{ b^2 }} = {{ c^2 }}"], [" a^2 ", " + ", " b^2 ", " = ", " c^2 "]),
    ([r"\frac{1}{a+b\sqrt{2}}"], [r"\frac{1}{a+b\sqrt{2}}"]),
    ([r"\frac{{{n}}}{k}"], [r"\frac{{{n}}}{k}"]),  # `{{` after non-space opens nothing
    (["a^{{2}}"], ["a^{{2}}"]),
    (["{{ a^{b^{c}} }}"], [" a^{b^{c}} "]),
    ([r"x \\}} y"], [r"x \\}} y"]),
    (["a", 2, "{{ b }}c"], ["a", "2", " b ", "c"]),
])
def test_double_braces_split_parts_as_manim(given, parts) -> None:
    assert prepare_tex_strings(given) == parts


def test_double_brace_parts_are_parts(fake) -> None:
    eq = MathTex("{{ a }} + {{ b }}")
    assert [p.tex_string for p in eq] == [" a ", " + ", " b "] and eq.tex_string == " a   +   b "
    assert split_double_braces("{{ a }}") == ["", " a ", ""]


def test_index_of_part_and_sort_alphabetically(fake) -> None:
    eq = MathTex("c", "a", "b")
    b = eq[2]
    assert eq.index_of_part(b) == 2
    with pytest.raises(ValueError):
        eq.index_of_part(MathTex("b")[0])
    eq.sort_alphabetically()
    assert [p.tex_string for p in eq] == ["a", "b", "c"] and eq.index_of_part(b) == 1


def test_organize_left_to_right_orders_parts_by_their_centres() -> None:
    # A composed structure that sets the second argument left of the first.
    st = Structure((Item(source=(0, 1), node=None, ink=(2.0, 0.0, 2.5, 0.5)),
                    Item(source=(2, 3), node=None, ink=(0.0, 0.0, 0.5, 0.5))))
    with using_measure_provider(RecordedStructure({"p q": st})):
        eq = MathTex("p", "q", organize_left_to_right=True)
        assert [p.tex_string for p in eq] == ["q", "p"]


def test_a_gradient_across_an_equation_grades_its_glyphs(fake) -> None:
    eq = MathTex("a+b")
    eq.set_color_by_gradient(RED, BLUE)
    first, last = eq.declare_glyphs()[0], eq.declare_glyphs()[-1]
    assert first.get_fill_color() == Color(RED) and last.get_fill_color() == Color(BLUE)
