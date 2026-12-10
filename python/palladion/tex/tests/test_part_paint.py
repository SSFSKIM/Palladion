"""What a part or a selection of an equation, and a character of a number, report as
their paint (C3 V6). Each expectation is measured on the pinned Manim CE 0.20.1.

Manim's part is a `VGroup` with no points of its own, made after the equation's
constructor paints its glyphs, so its own record starts as an empty `VMobject`'s
(white, fill opacity 0, stroke width 4) and the constructor's colour never reaches it;
paint set later on the whole equation reaches it as a member of the family, as does
paint set on the part itself. A selection here is such a record too, whether it was
made before or after the equation's glyphs were declared or the paint was set. A
number's character is a `MathTex` of its own that the number's `init_colors` paints,
so it reports the number's paint."""

from __future__ import annotations

from palladion.mobject import VMobject
from palladion.tex import DecimalNumber, Integer, MathTex
from palladion.theme import BLUE, GREEN, RED, WHITE


def paint(m) -> tuple:
    return (m.get_color(), m.get_fill_color(), float(m.get_fill_opacity()), float(m.get_stroke_width()))


EMPTY = (WHITE, WHITE, 0.0, 4.0)  # an empty VMobject's record


def test_the_constructors_paint_does_not_reach_a_part(fake) -> None:
    eq = MathTex("x", "y", color=RED)
    assert paint(eq[0]) == EMPTY
    assert not eq.glyphs_declared and fake.asked == []  # a paint read declares nothing
    assert paint(eq[0][0]) == (RED, RED, 1.0, 0.0)  # its glyph is painted


def test_paint_on_the_whole_equation_reaches_its_parts(fake) -> None:
    eq = MathTex("x", "y")
    eq.set_color(BLUE)
    assert not eq.glyphs_declared and fake.asked == []  # whole-equation paint stays lazy
    assert paint(eq[0]) == (BLUE, BLUE, 0.0, 4.0) and paint(eq[1]) == (BLUE, BLUE, 0.0, 4.0)
    eq[0].set_stroke(width=3)
    assert paint(eq[0]) == (BLUE, BLUE, 0.0, 3.0)


def test_paint_on_a_part_stays_on_it(fake) -> None:
    eq = MathTex("x", "y")
    eq[0].set_color(GREEN)
    assert paint(eq[0]) == (GREEN, GREEN, 0.0, 4.0)
    assert paint(eq[1]) == EMPTY
    assert paint(eq)[:2] == (WHITE, WHITE)


def test_opacity_on_the_whole_equation_reaches_its_parts(fake) -> None:
    eq = MathTex("x", "y", color=RED)
    eq.set_opacity(0.5)
    assert paint(eq[0]) == (WHITE, WHITE, 0.5, 4.0)
    assert paint(eq)[:3] == (RED, RED, 0.5)
    eq.fade(0.5)  # each member fades its own opacity
    assert float(eq[0].get_fill_opacity()) == 0.25


def test_paint_reaches_parts_after_their_glyphs_are_declared(fake) -> None:
    eq = MathTex("x", "y")
    _ = list(eq[0])
    assert eq.glyphs_declared
    eq.set_color(BLUE)
    assert paint(eq[0]) == (BLUE, BLUE, 0.0, 4.0) and paint(eq[0][0])[:2] == (BLUE, BLUE)


def test_a_selection_hears_the_whole_equations_paint_whenever_it_was_made(fake) -> None:
    eq = MathTex("x + y", color=RED)
    before = eq.select_tex("x")
    eq.set_color(BLUE)
    after = eq.select_tex("y")
    assert paint(before) == paint(after) == (BLUE, BLUE, 0.0, 4.0)
    _ = list(before)
    eq.set_opacity(0.5)
    late = eq.select_term("y")
    assert [float(s.get_fill_opacity()) for s in (before, after, late)] == [0.5, 0.5, 0.5]
    isolated = MathTex("x+y", substrings_to_isolate=["x"], color=RED).get_part_by_tex("x")
    assert paint(isolated) == EMPTY


def test_matching_a_parts_style_copies_its_record(fake) -> None:
    eq = MathTex("x", "y", color=RED)
    other = VMobject().match_style(eq[0])
    assert paint(other) == EMPTY
    assert paint(VMobject().match_color(eq[0]))[:2] == (WHITE, WHITE)
    assert paint(eq[0][0:1]) == EMPTY  # a slice of a part is a new group


def test_a_numbers_characters_report_its_paint(fake) -> None:
    assert paint(DecimalNumber(1.5)[0]) == (WHITE, WHITE, 1.0, 0.0)
    d = DecimalNumber(1.5, color=RED)
    assert paint(d[0]) == (RED, RED, 1.0, 0.0)
    d.set_opacity(0.5)
    assert float(d[0].get_fill_opacity()) == 0.5
    e = DecimalNumber(1.5)
    e[0].set_color(GREEN)
    assert paint(e[0])[0] == GREEN and paint(e[1])[0] == WHITE and paint(e)[0] == WHITE
    f = DecimalNumber(1.5, color=RED, unit=r"\text{kg}")
    f.set_value(2.5)
    assert paint(f[0]) == (RED, RED, 1.0, 0.0) and paint(f.unit_sign)[0] == RED


def test_a_copys_paint_never_reaches_the_original(fake) -> None:
    original = MathTex("x", "y")
    duplicate = original.copy()
    duplicate.set_color(RED)
    assert paint(original[0]) == EMPTY
    assert paint(duplicate[0]) == (RED, RED, 0.0, 4.0)
    original.set_color(BLUE)
    assert paint(duplicate[1])[0] == RED and paint(original[1])[0] == BLUE
    d = DecimalNumber(1.5)
    c = d.copy()
    c.set_color(BLUE)
    assert paint(d[0]) == (WHITE, WHITE, 1.0, 0.0)
    assert paint(c[0])[0] == BLUE


def test_a_selection_copied_with_its_equation_paints_the_copys_glyphs(fake) -> None:
    from palladion.mobject import VGroup
    eq = MathTex("x + y")
    held = eq.select_tex("x")
    eq2, sel2 = VGroup(eq, held).copy()
    assert sel2._equation is eq2
    eq2.set_color(BLUE)
    assert paint(sel2[0])[:2] == (BLUE, BLUE)  # what is drawn is the copy's
    assert paint(held) == EMPTY and paint(held[0])[:2] == (WHITE, WHITE)  # nothing reaches the original


def test_the_registry_drops_dead_selections_without_a_paint(fake) -> None:
    import gc
    d = Integer(12)
    for v in range(30):
        d.set_value(v + 10)
        d.select_tex(str(v + 10)[0])
    gc.collect()
    assert len(d._registry().refs) == len(d._parts) == 2
    d.set_color(BLUE)
    assert paint(d[0])[0] == BLUE


def test_two_whole_paints_reach_an_unread_part_in_order(fake) -> None:
    eq = MathTex("x", "y")
    eq.set_color(RED)
    eq.set_color(BLUE)
    assert paint(eq[1])[:2] == (BLUE, BLUE)
    assert paint(VMobject().match_style(eq[0]))[:2] == (BLUE, BLUE)


def test_many_whole_paints_then_a_new_value(fake) -> None:
    d = Integer(12)
    for i in range(400):
        d.set_color(BLUE if i % 2 else RED)
    d.set_value(34)
    assert paint(d[0])[0] == BLUE


def test_fade_to_paints_the_equation_once_and_declares_nothing(fake) -> None:
    """Manim CE 0.20.1: `MathTex("ab").fade_to(BLUE, 0.5)` blends each glyph and leaves
    the parent's colour (it has no points to blend)."""
    eq = MathTex("x")
    eq.fade_to(RED, 0.5)
    assert fake.asked == [] and not eq.glyphs_declared
    assert eq.get_color() == WHITE != eq[0][0].get_color()


def test_a_style_set_after_declaring_keeps_the_parts_paint(fake) -> None:
    eq = MathTex("x", "y")
    eq.set_color(RED)
    eq.declare_glyphs()
    eq.set_style(stroke_width=2)
    assert paint(eq[0])[:2] == (RED, RED)


def test_a_paint_takes_its_values_when_set(fake) -> None:
    import numpy as np
    eq = MathTex("x", "y")
    a = np.array([0.2])
    eq.set_fill(opacity=a)
    a[0] = 0.8
    assert float(eq[1].get_fill_opacity()) == 0.2


def test_a_selection_made_after_a_theme_change_starts_from_the_equations_record(fake) -> None:
    from palladion.theme import Theme, set_theme
    eq = MathTex("x + y")
    previous = set_theme(Theme(color=RED, stroke_width=2.0))
    try:
        late = eq.select_tex("x")
    finally:
        set_theme(previous)
    assert paint(late) == EMPTY


def test_a_copy_starts_with_its_own_selections_only(fake) -> None:
    eq = MathTex("x", "y")
    held = eq.select_tex("x")
    c = eq.copy()
    assert set(c._registry().refs) == {id(p) for p in c._parts} and id(held) in eq._registry().refs
    c.set_color(BLUE)  # the copy's parts hear the copy, the original's selections do not
    assert paint(c[0])[0] == BLUE and paint(eq[0]) == EMPTY and paint(held) == EMPTY


def test_an_equation_with_a_held_selection_pickles(fake) -> None:
    import pickle
    eq = MathTex("x", "y")
    held = eq.select_tex("x")
    term = eq.select_term("y")
    loaded, tex2, term2 = pickle.loads(pickle.dumps((eq, held, term)))
    assert set(loaded._registry().refs) == {id(p) for p in loaded._parts}  # its own, none of the original's
    loaded.set_color(BLUE)
    assert paint(loaded[1])[0] == BLUE and paint(eq[1]) == EMPTY and paint(held) == EMPTY
    assert tex2._equation is loaded and len(tex2) == len(held) == 1 and len(term2) == len(term) == 1
    d = Integer(12)
    d.select_tex("2")
    d2 = pickle.loads(pickle.dumps(d))
    d2.set_value(34)
    assert d2.get_value() == 34 and d.get_value() == 12


def test_an_unpickled_equation_reads_what_was_added_to_it(fake) -> None:
    """The read; the departures and the cycle with an owner are the next two tests."""
    import math
    import pickle
    from palladion.theme import RIGHT
    parent = MathTex("a+b")
    parent.add(MathTex("x").shift(RIGHT))
    loaded = pickle.loads(pickle.dumps(parent))
    bare = MathTex("a+b")
    for eq in (parent, loaded, bare):
        eq.stretch(2, 0)
        eq.rotate(math.pi / 2)  # a quarter turn: a typeset's extent is read only so far
    assert math.isclose(loaded.height, parent.height, rel_tol=1e-9) and parent.height > bare.height + 0.5


def test_an_unpickled_number_finds_what_leaves_it(fake) -> None:
    """The kernel's held record survives a pickle: a mobject set_value drops is converted
    as it leaves, and a part's glyph removed from it is refused."""
    import pickle
    from palladion.theme import RIGHT
    d = Integer(12)
    d.add(VMobject().set_points_as_corners([(3, 0, 0), (4, 0, 0)]))
    d.shift(RIGHT)
    loaded = pickle.loads(pickle.dumps(d))
    tick = loaded.submobjects[-1]
    drawn = tick.get_center().copy()
    loaded.set_value(34)
    assert all(m is not tick for m in loaded.submobjects)
    assert abs(tick.get_center()[0] - drawn[0]) < 1e-9
    again = pickle.loads(pickle.dumps(Integer(12)))
    import pytest
    with pytest.raises((ValueError, TypeError)):
        again[0].remove(again[0][0])


def test_a_number_held_in_a_cycle_with_an_owner_pickles(fake) -> None:
    import pickle
    from palladion.mobject import InWorld
    d = Integer(12)
    world = InWorld(d)
    loaded = pickle.loads(pickle.dumps(d))
    assert loaded.get_value() == 12 and len(loaded) == 2
    part, number = pickle.loads(pickle.dumps((d[0], d)))
    assert part._equation is number and number.get_value() == 12
    number.set_value(7)
    assert number.get_value() == 7 and world is not None


def test_preparing_an_animation_of_an_equation_paints_none_of_its_selections(fake) -> None:
    """`.animate` records on a view: the real equation's record of what a selection made
    later starts from is the author's base paint, whether or not the animation is used."""
    for eq in (MathTex("x + y"), Integer(12)):
        tex = "x" if isinstance(eq, MathTex) else "1"
        before = eq.select_tex(tex)
        eq.animate.set_color(RED).set_opacity(0.5)
        assert paint(eq.select_tex(tex)) == paint(before) == EMPTY
