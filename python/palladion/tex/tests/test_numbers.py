"""`DecimalNumber`, `Integer` and `Variable` with a constant value (C3 V6 M2): one glyph
node per character placed as Manim places it, `set_value` before the timeline, and
Manim's public methods. Where Manim's numbers are checked: `test_number_goldens.py`."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion
from palladion.core import Glyph
from palladion.tex import DecimalNumber, Integer, MathTex, Tex, Variable
from palladion.text import Text
from palladion.theme import BLUE, DOWN, LEFT, ORIGIN, PI, RED, RIGHT, UL, UP, WHITE


def texts(d) -> list[str]:
    return [p.tex_string for p in d]


def test_a_constant_is_a_glyph_node_per_character(fake) -> None:
    d = DecimalNumber(-1234.567, include_sign=True, show_ellipsis=True, unit=r"\text{kg}")
    assert texts(d) == ["-", "1", ",", "2", "3", "4", ".", "5", "7", r"\dots", r"\text{kg}"]
    assert d.node.source == r"{-}{1}{,}{2}{3}{4}{.}{5}{7}{\dots}{\text{kg}}"
    assert all(isinstance(c, Glyph) for c in d.node.children) and len(d.node.children) == len(d._glyphs)
    assert d.unit_sign is d[-1] and d.get_value() == -1234.567
    assert DecimalNumber(3).unit_sign is None and texts(DecimalNumber(3)) == ["3", ".", "0", "0"]


def test_characters_are_arranged_as_manim_arranges_ink(fake) -> None:
    """Bottoms aligned, `digit_buff_per_font_unit · font_size` apart, a separator lowered by
    half its height, a minus's top at half the next digit's height, the whole centred
    before those moves."""
    d = DecimalNumber(-1234.5, font_size=48)
    buff = 0.001 * 48
    lefts = [p.get_left()[0] for p in d]
    rights = [p.get_right()[0] for p in d]
    assert np.allclose(np.array(lefts[1:]) - np.array(rights[:-1]), buff, atol=1e-12)
    digits = [p for p in d if p.tex_string.isdigit()]
    assert len({round(p.get_bottom()[1], 12) for p in digits}) == 1
    base = digits[0].get_bottom()[1]
    comma = d[2]
    assert comma.get_bottom()[1] == pytest.approx(base - comma.height / 2, abs=1e-12)
    assert d[0].get_top()[1] == pytest.approx(base + d[1].height / 2, abs=1e-12)
    assert lefts[0] == pytest.approx(-rights[-1], abs=1e-12)  # centred across


def test_a_solid_member_does_not_turn_a_numbers_font_size_along_z(fake) -> None:
    number = DecimalNumber(1, font_size=48)
    number.add(palladion.Box(.01, .01, 8).move_to(number))
    assert number.font_size == pytest.approx(48)


def test_set_value_keeps_the_edge_and_the_frame(fake) -> None:
    for edge in (LEFT, RIGHT, UL, DOWN):
        d = DecimalNumber(7.5, edge_to_fix=edge).scale(1.5).shift(2 * UP + LEFT)
        point = d.get_critical_point(edge)
        d.set_value(-12345.678)
        assert d.get_critical_point(edge) == pytest.approx(point, abs=1e-12)
        assert d.font_size == pytest.approx(72)
        assert texts(d) == ["-", "1", "2", ",", "3", "4", "5", ".", "6", "8"]


def test_a_number_keeps_its_turn_across_values(fake) -> None:
    """A named difference: Manim rebuilds the number upright; here it stays turned,
    with the edge's point fixed in its own coordinates."""
    d = DecimalNumber(12.5).rotate(math.pi / 2)
    left = d[0].get_bottom()  # the left edge, turned to the bottom
    d.set_value(4567.25)
    assert d.width < d.height  # still upright text turned
    assert d[0].get_bottom()[1] == pytest.approx(left[1], abs=1e-12)
    assert d.node.angle == pytest.approx(math.pi / 2)


def test_set_value_rebuilds_the_glyphs_under_the_same_node(fake) -> None:
    d = DecimalNumber(1.5)
    node, old = d.node, list(d._glyphs)
    d.set_value(1234.25)
    assert d.node is node and node.source == "{1}{,}{2}{3}{4}{.}{2}{5}"
    assert [c for c in node.children] == [g.node for g in d._glyphs] and not any(g.node.parent for g in old)
    d._hand_over()  # the declared glyphs are its node's children, all of them


def test_paint_follows_the_number_not_the_index(fake) -> None:
    """As in Manim 0.20.1 (measured): a colour or opacity set on the number carries over
    a new value; one set on a character does not (`init_colors` repaints the family)."""
    d = DecimalNumber(12.5)
    d.set_color(RED)
    d.set_value(3.25)
    assert all(p.get_fill_color() == RED for p in d)
    e = DecimalNumber(12.5)
    e[0].set_color(BLUE)
    e.set_value(34.5)
    assert all(p.get_fill_color() == WHITE for p in e)
    f = DecimalNumber(12.5, color=RED).set_opacity(0.5)
    f.set_value(7)
    assert all(p.get_fill_color() == RED and p.get_fill_opacity() == 0.5 for p in f)


def test_what_was_added_is_dropped_by_set_value_as_in_manim(fake) -> None:
    d = DecimalNumber(1.5)
    extra = MathTex("x")
    d.add(extra)
    assert d.submobjects[-1] is extra
    d.set_value(2.5)
    assert extra not in d.submobjects and len(d.submobjects) == 4


def _tick():
    from palladion.mobject import VMobject
    return VMobject().set_points_as_corners([(0, 2, 0), (1, 2, 0)])


def test_set_value_is_the_numbers_own_rebuild_wherever_it_is(fake) -> None:
    from palladion.mobject import InWorld, VGroup
    from palladion.theme import ORIGIN
    bare = Integer(12)
    grouped = Integer(12)
    VGroup(grouped, MathTex("x")).shift(2 * RIGHT + UP).scale(1.5)
    world = Integer(12)
    InWorld(world).scale(2, about_point=ORIGIN).shift(RIGHT)
    for d in (bare, grouped, world):
        left = d.get_left()
        d.set_value(345)
        assert texts(d) == ["3", "4", "5"] and np.allclose(d.get_left(), left)


def test_set_value_drops_an_added_mobject_where_it_was_drawn(fake) -> None:
    from palladion.mobject import InWorld, VGroup
    from palladion.theme import ORIGIN
    for place in (lambda d: d, lambda d: VGroup(d).shift(UP).rotate(0.3),
                  lambda d: InWorld(d).scale(2, about_point=ORIGIN).shift(RIGHT)):
        d = Integer(12)
        tick = _tick()
        d.add(tick)
        place(d)
        drawn = tick.points.copy()
        d.set_value(34)
        assert all(m is not tick for m in d.submobjects) and np.allclose(tick.points, drawn)


def test_a_digit_is_not_removed_by_anyone_else(fake) -> None:
    d = Integer(12)
    with pytest.raises(ValueError, match="its own"):
        d.remove(d[0])
    with pytest.raises(ValueError, match="its own"):
        d.submobjects = list(d)[1:]
    assert texts(d) == ["1", "2"]
    d.set_value(7)
    assert texts(d) == ["7"]


def _state(d) -> tuple:
    return (d.get_value(), d.node.source, [p.tex_string for p in d._parts], [id(c) for c in d.node.children],
            d.get_left().tolist())


def test_a_refused_set_value_leaves_the_number_as_it_was(fake) -> None:
    from palladion.mobject import InWorld
    d = Integer(12).shift(3 * RIGHT)
    part = d[0]
    world = InWorld(d, part)
    before = _state(d)
    with pytest.raises(ValueError, match="take it out of the InWorld first"):
        d.set_value(345)
    assert _state(d) == before and part.resolved
    world.remove(part)
    d.set_value(345)
    assert texts(d) == ["3", "4", "5"]


def test_a_glyph_another_owner_holds_is_not_moved_by_set_value(fake) -> None:
    from palladion.mobject import InWorld
    d = Integer(12).shift(3 * RIGHT)
    g = d[0][0]
    world = InWorld(d, g)
    x, before = g.get_center()[0], _state(d)
    with pytest.raises(ValueError, match="take it out of the InWorld first"):
        d.set_value(345)
    assert _state(d) == before and g.node.parent is d.node and g.get_center()[0] == x
    world.remove(g)
    d.set_value(345)
    assert texts(d) == ["3", "4", "5"]


def test_a_provider_failing_inside_set_value_leaves_the_number_as_it_was(fake, monkeypatch) -> None:
    from palladion.mobject import VMobject
    d = Integer(12)
    tick = VMobject().set_points_as_corners([(0, 2, 0), (1, 2, 0)])
    d.add(tick)
    before, drawn = _state(d), tick.points.copy()

    def down(request):
        raise RuntimeError("provider down")

    monkeypatch.setattr(fake, "structure", down)
    with pytest.raises(RuntimeError, match="provider down"):
        d.set_value(34)
    assert _state(d) == before and any(m is tick for m in d.submobjects) and np.allclose(tick.points, drawn)
    monkeypatch.undo()
    d.set_value(34)
    assert texts(d) == ["3", "4"] and all(m is not tick for m in d.submobjects)


def test_integer_and_the_value_methods(fake) -> None:
    i = Integer(2.5)
    assert texts(i) == ["2"] and i.get_value() == 2 and isinstance(i.get_value(), int)
    i.increment_value(1.5)
    assert texts(i) == ["4"] and i.get_value() == 4
    d = DecimalNumber(0.35, num_decimal_places=1)
    assert texts(d) == ["0", ".", "3"] and d._get_num_string(-0.005) == "0.0"
    d.increment_value()
    assert texts(d) == ["1", ".", "4"]
    d.font_size = 24
    assert d.font_size == pytest.approx(24)


def test_what_is_not_available_says_so(fake) -> None:
    with pytest.raises(ValueError, match="finite"):
        DecimalNumber(float("nan"))
    with pytest.raises(NotImplementedError, match="complex"):
        DecimalNumber(1 + 2j)
    with pytest.raises(ValueError, match="at most 15"):
        DecimalNumber(1e14, num_decimal_places=2)
    with pytest.raises(NotImplementedError, match="mob_class=Tex.*font="):
        DecimalNumber(1, mob_class=Tex)
    with pytest.raises(NotImplementedError, match="include_background_rectangle"):
        DecimalNumber(1, include_background_rectangle=True).set_value(2)
    with pytest.raises(ValueError, match="value_range"):
        DecimalNumber(1, value_range=(3, 2))
    assert DecimalNumber(5, value_range=(0, 10)).value_range == (0, 10)
    assert texts(DecimalNumber(12345678, value_range=(0, 10), num_decimal_places=0)) == list("12,345,678")


def test_variable_is_label_equals_value(fake) -> None:
    """Its value follows its tracker (test_following_number.py checks the digits at every
    value), its left edge where Manim's constructor and updater keep it."""
    from .test_following_number import drawn, resolve

    v = Variable(3.14159, "x", num_decimal_places=3)
    assert v.value.value_tracker is v.tracker
    assert "".join(t for t, _, _ in drawn(v.value)) == "3.142"
    assert v.submobjects == [v.label, v.value]
    eq = v.label.submobjects[-1]
    assert isinstance(eq, MathTex) and eq.tex_string == "="
    assert resolve(v.value.get_left()[0]) == pytest.approx(v.label.get_right()[0] + 0.25, abs=1e-12)
    w = Variable(7.6, MathTex("n"), var_type=Integer)
    assert "".join(t for t, _, _ in drawn(w.value)) == "8"
    with pytest.raises(TypeError, match="var_type"):
        Variable(1, "x", var_type=MathTex)


def test_the_names_are_in_the_vocabulary() -> None:
    for name in ("DecimalNumber", "Integer", "Variable"):
        assert name in palladion.__all__ and getattr(palladion, name) is globals()[name]


def test_a_number_on_the_library(tool) -> None:
    """The library sets each character of a constant's source as its own item(s), and
    the glyphs land bottom-aligned whatever the library's own placement."""
    d = DecimalNumber(-98765.4321, num_decimal_places=3, show_ellipsis=True, unit=r"^\circ")
    assert texts(d)[:3] == ["-", "9", "8"] and len(d[-2]) == 3  # \dots is three items
    bottoms = {round(p.get_bottom()[1], 9) for p in d if p.tex_string.isdigit() or p.tex_string == "."}
    assert len(bottoms) == 1
    assert d[-1].get_top()[1] == pytest.approx(max(p.get_top()[1] for p in d), abs=1e-12)  # the raised unit


def test_a_constant_expression_is_folded_to_its_number(fake) -> None:
    from palladion.expr import const
    i = Integer(const(1.5))
    assert i.get_value() == 2 and not isinstance(i.number, palladion.expr.Expr)
    j = Integer(const(2.0) * 3)
    assert j.get_value() == 6 and isinstance(j.get_value(), int)
    j.increment_value(const(1.0))
    assert j.number == 7.0 and not isinstance(j.number, palladion.expr.Expr)
    d = DecimalNumber(1)
    d.set_value(const(2.5) * 3)
    assert d.get_value() == 7.5 and texts(d) == ["7", ".", "5", "0"]


def test_many_decimal_places_on_a_constant(fake) -> None:
    assert "".join(texts(DecimalNumber(0.5, num_decimal_places=10))) == "0.5000000000"
    from .test_following_number import drawn

    v = Variable(0.25, "x", num_decimal_places=10)
    assert "".join(t for t, _, _ in drawn(v.value)) == "0.2500000000"
    assert v.value._follow.fmt.int_slots == 5  # the default range gives way to the places


def test_a_selection_follows_the_value(fake) -> None:
    d = Integer(12)
    s = d.select_tex("2")
    t = d.select_term("1")
    d.set_value(21)
    assert [g.item.source for g in s] == [g.item.source for g in d[0]]  # the 2 of "21"
    assert [g.item.source for g in t] == [g.item.source for g in d[1]]
    d.set_value(33)
    assert len(s) == 0 and len(t) == 0  # nothing of "33" matches
    part = d[0]
    d.set_value(45)
    with pytest.raises(ValueError, match="33.*45|45.*33"):
        list(part)


def test_every_read_of_a_selection_agrees_after_set_value(fake) -> None:
    """`len`, `submobjects` and a list taken from `submobjects` before the change all hold
    what the selection selects in the new value."""
    d = Integer(12)
    s = d.select_tex("1")
    members = s.submobjects
    assert len(s) == len(s.submobjects) == len(members) == 1
    d.set_value(34)
    assert len(s) == 0 and s.submobjects == [] and members == []
    d.set_value(31)
    assert list(s) == s.submobjects == members == [d[1][0]]


def test_an_old_parts_issued_list_keeps_what_it_held(fake) -> None:
    """A part of the old value cannot select again: reading it raises, and a list taken
    from its `submobjects` before the change, a plain list the part can no longer fill,
    keeps the old glyph, which nothing can hand over."""
    d = Integer(12)
    part = d[0]
    members, old = part.submobjects, part.submobjects[0]
    d.set_value(34)
    with pytest.raises(ValueError, match="12.*34|34.*12"):
        part.submobjects
    assert members == [old]


def test_a_number_out_of_a_layout_stays_where_the_layout_and_the_author_put_it(fake) -> None:
    """A number is never centred on its ink (its glyphs are where Manim's constructor puts
    them): the waiver survives a layout's uncentring."""
    from palladion.layout import Flex

    d = Integer(12)
    np.testing.assert_allclose(d.get_center(), [0, 0, 0], atol=1e-12)
    f = Flex(d)
    d.shift(RIGHT)
    f.remove(d)
    np.testing.assert_allclose(d.get_center(), [1, 0, 0], atol=1e-12)
    assert not d._centring_pending()


def test_set_value_after_a_digit_is_turned_keeps_the_edge_of_its_box_corners(fake) -> None:
    """Recorded, not decided: `set_value` keeps `edge_to_fix` read off the family in the
    number's own coordinates, where a digit turned off a quarter turn gives its box's
    corners (not its outline, as Manim's does). The turned-extent refusal tests the map to
    the scene, not to the number, so this read is not refused; a change here is deliberate."""
    d = Integer(12)
    d[0].rotate(PI / 4, about_point=ORIGIN)
    corners = np.vstack([a for a, _ in d[0][0]._local_groups()])
    left = corners[:, 0].min()
    d.set_value(3)
    assert d._own_box()[0] == pytest.approx(left, abs=1e-12)


def test_a_refused_set_value_leaves_an_issued_list_as_it_was(fake) -> None:
    """The change of the tree refuses after a selection held beside the number selected
    in the new value: the list taken from it holds the restored value's members."""
    from palladion.geometry import Square
    from palladion.mobject import InWorld

    d = Integer(12)
    s = d.select_tex("2")
    items = s.submobjects
    d.add(Square())
    InWorld(d, s).rotate(PI / 3, axis=RIGHT, about_point=ORIGIN)
    with pytest.raises(ValueError, match="picture plane"):  # the Square, dropped through the turned owner
        d.set_value(34)
    assert d.get_value() == 12 and [p.tex_string for p in d[:2]] == ["1", "2"]
    assert len(items) == 1 and items == [d[1][0]] and len(s) == 1


def test_variable_touches_no_label_when_its_value_is_refused(fake) -> None:
    label = MathTex("x")
    with pytest.raises(NotImplementedError, match="complex"):
        Variable(1 + 2j, label)
    assert label.submobjects == [label[0]] and len(label.submobjects) == 1


def test_an_inkless_unit_takes_no_place(fake) -> None:
    """As in Manim (measured): `unit=""` gives a `unit_sign` with no size and the digits
    where they are without a unit."""
    plain = DecimalNumber(1.5)
    d = DecimalNumber(1.5, unit="")
    assert d.unit_sign is d[-1] and len(d.unit_sign) == 0
    assert [p.get_left()[0] for p in d[:-1]] == pytest.approx([p.get_left()[0] for p in plain], abs=1e-12)
    assert d.get_right()[0] == pytest.approx(plain.get_right()[0], abs=1e-12)
    d.set_value(23.25)
    assert d.get_left()[0] == pytest.approx(plain.get_left()[0], abs=1e-12)


def test_an_inkless_spacing_unit_on_the_library(tool) -> None:
    plain = DecimalNumber(1.5)
    d = DecimalNumber(1.5, unit=r"\,")
    assert len(d.unit_sign) == 0 and d.get_right()[0] == pytest.approx(plain.get_right()[0], abs=1e-12)


def test_set_value_keeps_the_edge_of_the_whole_family(fake) -> None:
    """As in Manim (measured): a label added four units left of a number is dropped by
    `set_value`, and the new digits start where the label's left edge was."""
    i = Integer(12)
    label = MathTex("n").next_to(i, LEFT, buff=4)
    i.add(label)
    left = i.get_left()[0]
    i.set_value(345)
    assert label not in i.submobjects
    assert i.get_left()[0] == pytest.approx(left, abs=1e-12)


def test_a_group_holding_an_old_character_is_refused_before_anything_changes(fake) -> None:
    """Manim (measured) drops `d.add(VGroup(d[0]))`'s group on `set_value(34)`; here a
    group holding a character is refused first (nothing else holds what set_value
    replaces), and once it holds none the group is dropped as in Manim."""
    from palladion.mobject import VGroup
    d = Integer(12)
    left = d.get_left()[0]
    holder = VGroup(d[0])
    d.add(holder)
    with pytest.raises(ValueError, match="take it out of the VGroup first"):
        d.set_value(34)
    assert [q.tex_string for q in d._parts] == ["1", "2"] and any(m is holder for m in d.submobjects)
    holder.remove(d[0])
    d.set_value(34)
    assert texts(d) == ["3", "4"] and len(d.submobjects) == 2
    assert d.get_left()[0] == pytest.approx(left, abs=1e-12)


def test_what_can_fail_fails_before_the_tree_changes(fake) -> None:
    e = Integer(12)
    before = _state_without_reads(e)
    e.include_background_rectangle = True
    with pytest.raises(NotImplementedError, match="include_background_rectangle"):
        e.set_value(345)
    assert _state_without_reads(e) == before
    assert e.get_value() == 12 and e.node.source == "{1}{2}"


def test_new_characters_take_a_colour_that_follows_a_value(fake) -> None:
    from palladion.expr import Expr, time
    d = Integer(12)
    d.set_color((time(), 0, 0))
    d.set_value(345)
    d[0]  # declares its glyphs
    assert all(isinstance(g.node.base("fill_color")[0], Expr) for g in d._glyphs) and len(d._glyphs) == 3


def _state_without_reads(d) -> tuple:
    return (d.get_value(), d.node.source, [p.tex_string for p in d._parts], [id(c) for c in d.node.children])


def test_any_other_holder_of_an_old_part_or_glyph_is_refused_first(fake) -> None:
    from palladion.mobject import InWorld, VGroup
    d = Integer(12, unit="")  # its unit part holds no glyph
    w = InWorld(d, d.unit_sign)
    with pytest.raises(ValueError, match="part 2 .* is held by the InWorld"):
        d.set_value(345)
    w.remove(d.unit_sign)
    d.set_value(345)
    assert np.isfinite(w.get_center()).all()
    n = Integer(12)
    outer = MathTex("x")
    outer.add(n, VGroup(n[0][0]))
    with pytest.raises(ValueError, match=r"Integer '\{1\}\{2\}': <TexGlyph 0 '1' of Integer> is held by the VGroup"):
        n.set_value(345)
    assert n.get_value() == 12


def test_a_selection_held_elsewhere_follows_the_value(fake) -> None:
    from palladion.mobject import InWorld
    d = Integer(12)
    s, p = d.select_tex("2"), d[0]
    w = InWorld(d, s, p)
    finder, revision = s._find, s._revision
    with pytest.raises(ValueError, match="held by the InWorld"):
        d.set_value(22)
    assert s._find is finder and s._revision == revision and len(s) == 1 and s.resolved
    w.remove(p, s)
    d.set_value(31)
    assert len(s) == 0 and s.resolved


def test_a_refusal_of_the_tree_change_itself_puts_the_number_back(fake) -> None:
    import math as m
    from palladion.mobject import InWorld, VMobject
    from palladion.theme import ORIGIN
    d = Integer(12)
    tick = VMobject().set_points_as_corners([(0, 2, 0), (1, 2, 0)])
    d.add(tick)
    InWorld(d).rotate(m.pi / 3, axis=RIGHT, about_point=ORIGIN)  # what was added cannot leave in the plane
    before, drawn = _state_without_reads(d), tick.points.copy()
    with pytest.raises(ValueError, match="picture plane"):
        d.set_value(34)
    assert _state_without_reads(d) == before and any(x is tick for x in d.submobjects)
    assert np.allclose(tick.points, drawn)


def test_a_selection_resolved_in_a_refused_change_resolves_again(fake) -> None:
    import math as m
    from palladion.mobject import InWorld, VMobject
    from palladion.theme import ORIGIN
    d = Integer(12)
    s = d.select_tex("2")
    d.add(VMobject().set_points_as_corners([(0, 2, 0), (1, 2, 0)]))
    w = InWorld(d, s)
    w.rotate(m.pi / 3, axis=RIGHT, about_point=ORIGIN)
    with pytest.raises(ValueError, match="picture plane"):
        d.set_value(34)  # the settlement resolves s against "34" before the refusal
    w.rotate(-m.pi / 3, axis=RIGHT, about_point=ORIGIN)
    d.set_value(21)  # no read of s in between
    assert len(s) == 1 and len(d[0]) == 1


def test_a_glyph_is_handed_over_by_its_index(fake) -> None:
    class NoScan(list):
        def __iter__(self):
            raise AssertionError("the hand-over scanned the equation's glyphs")

    d = Integer(12)
    g = d[1][0]
    d._glyphs = NoScan(d._glyphs)
    g._hand_over()


def test_a_scene_holding_an_old_glyph_refuses_it_at_hand_over(fake) -> None:
    from palladion.timeline import Scene
    d = Integer(12)
    scene = Scene()
    scene.add(d, d[0][0])  # the scene's own list: the number cannot see it
    d.set_value(345)
    with pytest.raises(ValueError, match=r"<TexGlyph 0 '1' of Integer> was replaced when its Integer's value was set"):
        scene.to_wire()
    e = Integer(12)
    other = Scene()
    other.add(e, e[1])
    e.set_value(345)
    with pytest.raises(ValueError, match=r"part 1 .* was replaced when its value was set \(set_value"):
        other.to_wire()


def test_a_failed_set_value_leaves_the_value(fake) -> None:
    d = Integer(12)
    with pytest.raises(ValueError, match="at most 15"):
        d.set_value(1e20)
    assert d.get_value() == 12 and texts(d) == ["1", "2"]


def test_the_value_is_a_real_number_or_a_numeric_expression(fake) -> None:
    from palladion.expr import const
    with pytest.raises(TypeError, match="boolean"):
        DecimalNumber(const(1) < const(0))
    with pytest.raises(TypeError, match="str"):
        DecimalNumber("2")
    d = DecimalNumber(1)
    with pytest.raises(TypeError, match="str"):
        d.set_value("2")
    assert d.get_value() == 1
    import numpy as np
    assert texts(DecimalNumber(np.int64(3), num_decimal_places=0)) == ["3"]
    assert texts(DecimalNumber(np.float32(0.5), num_decimal_places=1)) == ["0", ".", "5"]
    assert texts(Integer(True)) == ["1"]


def test_a_range_is_checked_without_slot_arithmetic(fake) -> None:
    assert DecimalNumber(1, value_range=(0, 1e308)).get_value() == 1
    for bad in ((3, 2), (0, float("inf")), (float("nan"), 1)):
        with pytest.raises(ValueError, match="value_range"):
            DecimalNumber(1, value_range=bad)


def test_a_range_is_kept_as_the_validated_pair(fake) -> None:
    from palladion.expr import time
    d = DecimalNumber(1, value_range=iter((0, 10)))
    assert d.value_range == (0.0, 10.0)
    f = DecimalNumber(time(), value_range=iter((0, 10)))  # the following path reads the pair
    assert f.value_range == (0.0, 10.0) and f._follow.fmt.int_slots == 2 and not f._follow.fmt.negatives


def test_resolved_follows_the_value(fake) -> None:
    d = Integer(12)
    s = d.select_tex("2")
    assert len(s) == 1 and s.resolved
    d.set_value(21)
    assert s.resolved  # set_value selects again at once, so a list taken from it follows
    assert len(s) == 1 and list(s) == [d[0][0]]


@pytest.mark.parametrize("which", ["the number", "a part", "a glyph", "a selection"])
def test_a_value_set_after_the_timeline_took_the_number_is_refused_by_what_is_built(fake, which) -> None:
    """The new value would show from the first frame: the number refuses first, naming the
    changes on the timeline, whether the timeline took it or only a part, glyph or
    selection."""
    from palladion.timeline import Scene, Sequential

    d = Integer(12)
    held = {"the number": d, "a part": d[0], "a glyph": d[0][0], "a selection": d.select_tex("2")}[which]
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(held.animate.set_color(RED))
    for edit in (lambda: d.set_value(34), lambda: d.increment_value(1)):
        with pytest.raises(NotImplementedError, match="after the timeline took .*ChangeDecimalToValue"):
            edit()
    assert d.get_value() == 12 and [p.tex_string for p in d[:2]] == ["1", "2"]
    s.to_wire()


def test_a_value_set_through_a_view(fake) -> None:
    """A change of the value on the timeline is ChangeDecimalToValue: a value set through
    a view (`.animate`, whose Manim form morphs glyph shapes, `.live`, `at_start`) is
    refused naming it, and the number is as it was."""
    d = Integer(12)
    for view in (d.animate, d.live):
        with pytest.raises(NotImplementedError, match=r"Integer showing 12: `set_value` through a view.*"
                                                      r"ChangeDecimalToValue"):
            view.set_value(34)
    with pytest.raises(NotImplementedError, match="ChangeDecimalToValue"):
        d.animate.increment_value(1)
    assert d.get_value() == 12 and d.value_tracker is None


def test_a_number_whose_value_was_set_goes_on_the_timeline(fake) -> None:
    """The parts of the old value are no longer the number's selections, held or not: an
    animation of the number walks only what it shows now. A part of the old value read
    directly still says it was replaced."""
    from palladion.timeline import Scene, Sequential

    d = Integer(12)
    old = d[0]
    d.set_value(34)
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(d.animate.shift(RIGHT), d[0].animate.set_color(RED))
    s.to_wire()
    assert all(sel is not old for sel in d._taken_with())
    with pytest.raises(ValueError, match="replaced"):
        old.submobjects


def test_an_old_part_kept_as_an_attribute_does_not_stop_an_animation_of_the_number(fake) -> None:
    """A view of the number copies its attributes: a part of the old value among them has
    no member to read, and says it was replaced only when it is used."""
    d = Integer(12)
    d.first = d[0]
    len(d.first)
    d.set_value(34)
    d.animate.shift(RIGHT)
    with pytest.raises(ValueError, match="replaced"):
        len(d.first)


@pytest.mark.parametrize("through", ["a copy", "unpickled"])
def test_a_list_taken_from_a_selection_copied_beside_its_number_follows_the_value(fake, through) -> None:
    import pickle
    from palladion.mobject import VGroup

    d = Integer(12)
    s = d.select_tex("1")
    assert len(s) == 1
    pair = VGroup(d, s)
    d2, s2 = (pair.copy() if through == "a copy" else pickle.loads(pickle.dumps(pair))).submobjects
    members = s2.submobjects
    d2.set_value(31)
    assert members == [d2[1][0]] and s2.submobjects == members
    d2.set_value(45)
    assert members == []


def test_a_value_that_would_drop_a_member_the_timeline_took_is_refused(fake) -> None:
    from palladion.geometry import Square
    from palladion.timeline import Scene, Sequential

    d = Integer(12)
    sq = Square()
    d.add(sq)
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(sq.animate.set_color(RED))
    with pytest.raises(ValueError, match="drops what was added.*Square"):
        d.set_value(34)
    assert d.get_value() == 12 and sq.node.parent is d.node
    s.to_wire()


def test_a_value_that_would_drop_an_equation_whose_part_the_timeline_took_is_refused(fake) -> None:
    from palladion.timeline import Scene, Sequential
    from palladion.timeline.animation import Animation

    d = Integer(12)
    label = MathTex("x", "y")
    d.add(label)
    s = Scene(fps=30)
    s.add(d)
    s.timeline = Sequential(Animation(label[0]))  # the part alone, the label still one path
    assert not label.glyphs_declared
    with pytest.raises(ValueError, match="drops what was added"):
        d.set_value(34)
    assert d.get_value() == 12 and label.node.parent is d.node


def test_a_refused_set_value_reports_its_own_reason_beside_a_query_never_read(fake) -> None:
    from palladion.geometry import Square
    from palladion.mobject import InWorld

    d = Integer(12)
    unused = d.select_term("missing")
    d.add(Square())
    InWorld(d).rotate(PI / 3, axis=RIGHT, about_point=ORIGIN)
    with pytest.raises(ValueError, match="picture plane"):
        d.set_value(34)
    assert d.get_value() == 12 and not unused.resolved


def test_reading_the_members_of_a_view_of_a_part_registers_no_selection(fake) -> None:
    """A view (`.live`, `.animate`) is not a selection of the number: paint set on the
    number afterwards reaches the number's own selections only."""
    d = Integer(12)
    before = len(d._registry().refs)
    assert len(d[0].live.submobjects) == 1
    assert len(d._registry().refs) == before
    d.set_color(RED)
    assert d[0][0].get_fill_color() == d[1][0].get_fill_color()


def test_a_plain_percent_sign_is_a_unit(tool) -> None:
    """In TeX it begins a comment: a number that changes stopped with an error about its parts."""
    from palladion.plot.numbers import decimal_number

    one, two = ([x for g in DecimalNumber(1.5, unit=u) for x in (g.get_left()[0], g.width)] for u in ("%", r"\%"))
    assert one == pytest.approx(two)
    v = palladion.ValueTracker(1.5)
    assert DecimalNumber(v.value, unit="%").width == pytest.approx(DecimalNumber(v.value, unit=r"\%").width)
    assert decimal_number(50, 0, unit=" %").width == pytest.approx(decimal_number(50, 0, unit=r" \%").width)  # an axis's; it was left out
