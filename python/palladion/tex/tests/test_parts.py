"""Parts and selections of an equation (C3 AD2, AD9, AD10; V6 M1): collections of glyph
nodes found from the structure, declared only where used, resolved when first needed,
reading and moving in the scene's coordinates."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.animation import FadeIn
from palladion.core import Glyph, Group
from palladion.expr import time
from palladion.mobject import VGroup, VMobject, point, set_measure_provider, using_measure_provider
from palladion.layout.containers import Flex
from palladion.mobject.embed import InWorld
from palladion.mobject.owner import Owner
from palladion.tex import MathTex, SingleStringMathTex, TexGlyph, Title
from palladion.tex.structure import Item, RecordedStructure, Structure, SyntaxNode
from palladion.theme import BLUE, DOWN, LEFT, MED_SMALL_BUFF, ORIGIN, PI, RED, RIGHT, UP, WHITE, Color
from palladion.timeline import Scene, Sequential
from palladion.timeline.animation import Animation


def glyph_nodes(eq) -> list:
    return [c for c in eq.node.children if isinstance(c, Glyph)]


def sources(collection) -> list:
    return [g.item.source for g in collection]


def test_a_whole_equation_never_asks_for_structure(fake) -> None:
    eq = MathTex("a^2", "+", "b^2", color=RED)
    eq.set_color(BLUE).shift(UP).scale(2).rotate(PI / 2)  # a quarter turn: its extent is still the ink box's
    assert eq.width > 0 and len(eq) == 3
    _ = eq[1]  # a part that is never used
    s = Scene()
    s.add(eq)
    s.timeline = Sequential(FadeIn(eq))
    s.to_wire()
    assert fake.asked == [] and not eq.glyphs_declared and glyph_nodes(eq) == []


def test_a_used_part_declares_a_glyph_node_for_every_item(fake) -> None:
    eq = MathTex("a^2", "+", "b^2", color=RED)
    part = eq[2]
    assert not eq.glyphs_declared
    assert sources(part) == [(6, 7), (8, 9)]
    nodes = glyph_nodes(eq)
    structure = fake.of(eq.node.source)
    assert eq.glyphs_declared and len(nodes) == len(structure.items) == 5
    assert sorted((*n.source_range, n.ordinal) for n in nodes) == sorted(structure.keys())
    assert eq.submobjects == [eq[0], eq[1], eq[2]] and [len(p) for p in eq] == [2, 1, 2]
    # Each glyph takes the paint the equation has when they are declared.
    assert all(n.fill_color == pytest.approx(Color(RED)) and n.fill_opacity == 1.0 and n.stroke_width == 0.0
               for n in nodes)


def test_an_item_spanning_parts_belongs_to_the_part_holding_its_start() -> None:
    # MathTex(r"\frac{a", r"}{b}"), joined r"\frac{a }{b}": a at 6, b at 10 and the
    # fraction bar over the whole \frac. Manim 0.20.1 puts the bar in the second part
    # (shipped after its group marker); here it goes with the part holding its start.
    rule = Item(source=(0, 12), node=1, ink=(0.0, 0.2, 1.0, 0.24), rule=True)
    a = Item(source=(6, 7), node=2, ink=(0.3, 0.5, 0.7, 1.0), origin=(0.3, 0.5))
    b = Item(source=(10, 11), node=3, ink=(0.3, -0.6, 0.7, -0.1), origin=(0.3, -0.6))
    st = Structure((a, rule, b), (SyntaxNode(None, 0, 12, "ScopeRoot"), SyntaxNode(0, 0, 12, "ItemCmd"),
                                  SyntaxNode(1, 6, 7, "Char"), SyntaxNode(1, 10, 11, "Char")))
    with using_measure_provider(RecordedStructure({r"\frac{a }{b}": st})):
        eq = MathTex(r"\frac{a", r"}{b}")
        assert [sources(p) for p in eq] == [[(6, 7), (0, 12)], [(10, 11)]]


def test_an_item_with_no_range_goes_with_the_item_before_it() -> None:
    x = Item(source=(0, 1), node=1, ink=(0.0, 0.0, 0.5, 0.5))
    pieces = [Item(source=None, node=None, ink=(0.6 + k, 0.0, 0.9 + k, 0.5)) for k in range(3)]
    n = Item(source=(8, 9), node=2, ink=(4.0, 0.0, 4.5, 0.5))
    st = Structure((x, *pieces, n), (SyntaxNode(None, 0, 10, "ScopeRoot"), SyntaxNode(0, 0, 1, "Char"),
                                     SyntaxNode(0, 8, 9, "Char")))
    with using_measure_provider(RecordedStructure({r"x \pmod{n}": st})):
        eq = MathTex("x", r"\pmod{n}")
        assert [sources(p) for p in eq] == [[(0, 1), None, None, None], [(8, 9)]]
        keys = sorted((*g.source_range, g.ordinal) for g in glyph_nodes(eq))
        assert keys[-3:] == [(Glyph.UNKNOWN, Glyph.UNKNOWN, k) for k in range(3)]


def test_a_tex_selection_takes_the_items_inside_each_occurrence(fake) -> None:
    eq = MathTex("x^2 + 2x + x")
    assert sources(eq.select_tex("x")) == [(0, 1), (7, 8), (11, 12)]
    assert sources(eq.select_tex("x", occurrence=2)) == [(7, 8)]
    assert sources(eq.select_tex("2x")) == [(6, 7), (7, 8)]
    assert sources(eq.select_tex("x^2")) == [(0, 1), (2, 3)]
    with pytest.raises(ValueError, match="does not occur"):
        eq.select_tex("y")
    with pytest.raises(ValueError, match="3 time"):
        eq.select_tex("x", occurrence=4)


def test_a_term_selection_takes_the_items_under_its_syntax_node() -> None:
    # r"a + {b c}^2", with the wrapper chain the library writes (a script's base wrapped
    # as ClauseArgument > ItemCurly) and node ranges holding trailing spaces.
    src = "a + {b c}^2"
    syntax = (SyntaxNode(None, 0, 11, "ScopeRoot"), SyntaxNode(0, 0, 2, "Char"), SyntaxNode(0, 2, 4, "Char"),
              SyntaxNode(0, 4, 11, "ItemAttachComponent"), SyntaxNode(3, 4, 9, "ClauseArgument"),
              SyntaxNode(4, 4, 9, "ItemCurly"), SyntaxNode(5, 5, 7, "Char"), SyntaxNode(5, 7, 8, "Char"),
              SyntaxNode(3, 9, 10, "TokenCaret"), SyntaxNode(3, 10, 11, "TokenWord"), SyntaxNode(9, 10, 11, "Char"))
    items = tuple(Item(source=(syntax[k].start, syntax[k].end), node=k, ink=(k, 0.0, k + 0.5, 0.5))
                  for k in (1, 2, 6, 7, 10))
    with using_measure_provider(RecordedStructure({src: Structure(items, syntax)})):
        eq = MathTex(src)
        assert sources(eq.select_term("bc")) == [(5, 7), (7, 8)]  # the braced group, by its content
        assert sources(eq.select_term("{b c}^2")) == [(5, 7), (7, 8), (10, 11)]
        assert sources(eq.select_term("b")) == [(5, 7)]
        with pytest.raises(LookupError, match="select_tex"):
            list(eq.select_term("+b"))


def test_a_selection_resolves_at_the_hand_over_when_nothing_needs_it_before(fakes) -> None:
    previous = set_measure_provider(None)
    try:
        eq = MathTex("a+b=c", key="eq")
        sel = eq.select_tex("b")  # no provider yet: nothing is asked
        s = Scene()
        s.add(eq)
        s.timeline = Sequential(Animation(sel))  # a stand-in for a per-glyph animation (V5)
        assert not sel.resolved and not eq.glyphs_declared
        set_measure_provider(fakes())
        s.to_wire()
        assert sel.resolved and eq.glyphs_declared and sources(sel) == [(2, 3)]
        assert all(g.node.parent is eq.node for g in sel)
    finally:
        set_measure_provider(previous)


def _corners(item: Item, em: float) -> np.ndarray:
    x0, y0, x1, y1 = (v * em for v in item.ink)
    return np.array([[x0, y0, 0.0], [x1, y0, 0.0], [x1, y1, 0.0], [x0, y1, 0.0]])


def _rot(a: float) -> np.ndarray:
    return np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]])


def test_a_part_reads_and_moves_where_the_author_sees_it(fake) -> None:
    # Manim's arithmetic on the glyphs' points, done here on their ink boxes' corners.
    eq = MathTex("a", "+", "b^2")
    em = eq.node.style.font_size
    st = fake.of(eq.node.source)
    pts = [_corners(it, em) for it in st.items]
    allp = np.concatenate(pts)
    centre = (allp.min(axis=0) + allp.max(axis=0)) / 2
    pts = [p - centre for p in pts]

    def box_centre(ps):
        a = np.concatenate(ps)
        return (a.min(axis=0) + a.max(axis=0)) / 2

    turned = MathTex("a", "+", "b^2").rotate(PI / 3)  # off a quarter turn: a read of the glyphs is refused
    with pytest.raises(NotImplementedError, match="not by a quarter turn"):
        turned[2].get_center()
    eq.scale(2).rotate(PI / 2).shift(3 * RIGHT)
    pts = [(2 * p) @ _rot(PI / 2).T + 3 * RIGHT for p in pts]
    b = eq[2]
    assert np.allclose(b.get_center(), box_centre(pts[2:]))
    assert np.allclose(b.get_corner(UP + LEFT), np.concatenate(pts[2:]).min(axis=0) * [1, 0, 0]
                       + np.concatenate(pts[2:]).max(axis=0) * [0, 1, 0])
    b.shift(UP)
    pts[2:] = [p + UP for p in pts[2:]]
    c = box_centre(pts[2:])
    b.scale(0.5)
    pts[2:] = [(p - c) * 0.5 + c for p in pts[2:]]
    b.rotate(PI / 2)
    c = box_centre(pts[2:])
    pts[2:] = [(p - c) @ _rot(PI / 2).T + c for p in pts[2:]]
    assert np.allclose(b.get_center(), box_centre(pts[2:]))
    assert np.allclose(b.width, np.ptp(np.concatenate(pts[2:])[:, 0]))
    assert np.allclose(eq.get_center(), box_centre(pts))  # the equation reads its glyphs as they now are
    eq.shift(DOWN)
    assert np.allclose(eq[0].get_center(), box_centre(pts[:1]) + DOWN)


def test_a_part_of_an_equation_moved_by_an_expression_reads_as_one(fake) -> None:
    x = time()
    eq = MathTex("a", "b")
    eq.shift(point([x, 0, 0]))
    before = eq[1].get_center()
    eq[1].shift(UP).scale(2)
    after = eq[1].get_center()
    assert not isinstance(before[0], float) and float(after[1] - before[1]) == pytest.approx(1.0)


def test_a_mobject_added_to_an_equation_stays_where_it_is(fake) -> None:
    eq = MathTex("a+b").scale(2).rotate(PI / 2).shift(RIGHT)
    tick = VMobject().set_points_as_corners([(0, 3, 0), (1, 3, 0)])
    drawn = tick.points.copy()
    top = eq.get_top()[1]
    eq.add(tick)
    assert tick.node.parent is eq.node
    assert np.allclose(tick.points, drawn)  # read in scene coordinates, where it was drawn
    assert top < 3 and eq.get_top()[1] == pytest.approx(3)  # the equation reads what it now draws
    eq.shift(UP)
    eq.remove(tick)
    assert tick.node.parent is None and np.allclose(tick.points, drawn + UP)


def test_a_structure_that_draws_nothing_has_a_zero_ink_box() -> None:
    assert Structure(()).ink == Structure((Item((0, 1), 1, None),)).ink == (0.0, 0.0, 0.0, 0.0)
    flat = Item((0, 1), 1, (2.0, 1.0, 2.0, 1.0))  # a box of zero area still takes part
    assert Structure((flat, Item((1, 2), 2, (0.0, 0.0, 1.0, 0.5)))).ink == (0.0, 0.0, 2.0, 1.0)


def test_an_added_mobject_and_the_own_glyphs_keep_their_rules_through_a_pickle(fake) -> None:
    import pickle

    eq = MathTex("a+b")
    tick = VMobject().set_points_as_corners([(0, 3, 0), (1, 3, 0)])
    eq.add(tick)
    eq.declare_glyphs()
    eq.shift(UP)
    drawn = tick.points.copy()
    loaded = pickle.loads(pickle.dumps(eq))
    tick2 = loaded.submobjects[-1]
    assert type(tick2) is VMobject and tick2.node.parent is loaded.node and np.allclose(tick2.points, drawn)
    plus = loaded.select_tex("+").submobjects[0]
    assert loaded.get_top()[1] == pytest.approx(4) and loaded.get_num_points() == eq.get_num_points()
    loaded.remove(tick2)
    assert tick2.node.parent is None and np.allclose(tick2.points, drawn)  # where it was drawn
    with pytest.raises(ValueError, match="all of its glyphs or none"):
        loaded[0].remove(plus)
    assert plus.node.parent is loaded.node


def test_an_equation_keeps_all_of_its_glyphs_and_parts(fake) -> None:
    eq = MathTex("a+b")
    plus = eq.select_tex("+").submobjects[0]
    with pytest.raises(ValueError, match="all of its glyphs or none.*set_opacity.*VGroup of the parts wanted"):
        eq[0].remove(plus)  # leaving through its part
    assert plus.node.parent is eq.node and any(g is plus for g in eq[0])
    children = list(eq.node.children)
    with pytest.raises(ValueError, match="all of its glyphs or none"):
        eq.submobjects = []  # leaving by assignment
    assert eq.node.children == children and len(eq.submobjects) == 1
    lazy = MathTex("a", "b", "c")
    with pytest.raises(ValueError, match="is its own.*all of its glyphs or none"):
        lazy.remove(lazy[0])  # refused at the call, before anything is declared
    assert not lazy.glyphs_declared and len(lazy) == 3
    single = SingleStringMathTex("xy").shift(5 * RIGHT)
    glyph = single[0]
    at = glyph.get_center()
    with pytest.raises(ValueError, match="is its own"):
        single.remove(glyph)
    assert glyph.node.parent is single.node and np.allclose(glyph.get_center(), at)


def test_an_edit_to_one_equation_changes_no_node_outside_it(fake) -> None:
    def build(b_source: str):
        s = Scene()
        a = MathTex("p", "+q", key="a")
        b = MathTex(b_source, key="b")
        a[1].set_color(RED)
        b.select_tex("y").set_color(RED)
        s.add(a, b)
        s.to_wire()
        return s, a

    def shape(node) -> list:
        return [(type(n).__name__, n.key, getattr(n, "source_range", None), getattr(n, "ordinal", None),
                 tuple(c.type_name for c in n.children)) for n in [node, *node.children]]

    (s1, a1), (s2, a2) = build("x+y"), build("z+x+y")
    assert shape(a1.node) == shape(a2.node)
    assert [(c.type_name, c.key) for c in s1.root.children] == [(c.type_name, c.key) for c in s2.root.children]


def test_glyph_handles_are_vmobjects_a_vgroup_takes(fake) -> None:
    eq = MathTex("a+b")
    g = eq.select_tex("b").submobjects[0]
    assert isinstance(g, TexGlyph) and len(VGroup(g, eq[0])) == 2


def test_declared_glyphs_reach_the_build(fake, pld_ir) -> None:
    s = Scene(fps=30)
    whole = MathTex("c=d", key="whole")
    eq = MathTex("a", "+b", key="eq")
    eq[1].set_color(RED)
    s.add(whole, eq)
    p = pld_ir.build(s)
    # Until K9.b binds typeset items to glyph nodes the build refuses an unbound glyph,
    # naming that stage; then it builds.
    assert p.returncode == 0 or ("SCHEMA_MEMBER_UNIMPLEMENTED" in p.stderr and "K9.b" in p.stderr), p.stderr
    s2 = Scene(fps=30)
    s2.add(MathTex("c=d", key="whole"))
    p2 = pld_ir.build(s2, "whole")
    assert p2.returncode == 0, p2.stderr


@pytest.mark.xfail(strict=False, reason="waits for a row of the coverage table (palladion.compat.table) for slicing "
                   "a part by glyph index: MANIM_IDIOM, naming selection by TeX (`select_tex`)")
def test_slicing_a_part_by_glyph_index_names_selection_by_tex(fake) -> None:
    from palladion.ir.diagnostics import DiagnosticError

    eq = MathTex("a^2 + b^2")
    with pytest.raises(DiagnosticError) as e:
        eq[0][3:5]
    assert e.value.code == "MANIM_IDIOM" and "select_tex" in str(e.value)


def test_member_operations_before_any_part_is_used_act_on_the_parts(fake) -> None:
    eq = MathTex("a", "b").arrange(DOWN)
    assert eq[1].get_top()[1] < eq[0].get_bottom()[1]  # stacked, not side by side
    inv = MathTex("a", "b", "c")
    first, last = inv[0], inv[2]
    inv2 = MathTex("a", "b", "c")
    inv2.invert()
    assert [p.tex_string for p in inv2] == ["c", "b", "a"] and len(inv2.submobjects) == 3
    assert first is inv[0] and last is inv[2]
    sh = MathTex("a", "b", "c")
    sh.shuffle()
    assert sorted(p.tex_string for p in sh) == ["a", "b", "c"]
    lazy = MathTex("a", "b").shift(UP).set_color(RED)  # a whole-equation edit declares nothing
    assert not lazy.glyphs_declared


def test_a_part_or_glyph_of_another_equation_is_refused_as_given(fake) -> None:
    donor, recipient = MathTex("x", "y"), MathTex("a")
    for give in (recipient.add, recipient.add_to_back, lambda m: recipient.insert(0, m),
                 lambda m: setattr(recipient, "submobjects", [m])):
        with pytest.raises(TypeError, match=r"another equation.*VGroup\(recipient, donor\[0\]\)"):
            give(donor[0])
    assert not donor.glyphs_declared and not donor[0].resolved and not recipient.glyphs_declared
    single = SingleStringMathTex("z")
    glyph = single[0]
    with pytest.raises(TypeError, match="another equation"):
        recipient.add(glyph)
    assert glyph.node.parent is single.node


def test_a_foreign_member_is_converted_once_whatever_holds_it(fake) -> None:
    eq = MathTex("a+b").scale(2).shift(RIGHT)
    tick = VMobject().set_points_as_corners([(0, 3, 0), (1, 3, 0)])
    drawn = tick.points.copy()
    eq.add(VGroup(tick))
    eq.add(tick)  # held twice by the equation: still converted once
    assert np.allclose(tick.points, drawn)
    late = VMobject().set_points_as_corners([(0, -3, 0), (1, -3, 0)])
    late_drawn = late.points.copy()
    group = VGroup()
    eq.add(group)
    group.add(late)  # enters through a group already attached
    assert eq.get_bottom()[1] == pytest.approx(-3)
    assert np.allclose(late.points, late_drawn)


def test_a_failed_attachment_changes_nothing() -> None:
    previous = set_measure_provider(None)
    try:
        eq = MathTex("a+b")
        tick = VMobject().set_points_as_corners([(0, 3, 0), (1, 3, 0)])
        drawn = tick.points.copy()
        with pytest.raises(RuntimeError, match="provider"):
            eq.add(tick)  # converting into the equation's frame needs its ink box: no provider
        assert tick.node.parent is None and np.allclose(tick.points, drawn)
        assert not any(m is tick for m in eq._submobjects) and eq._foreign() == []
    finally:
        set_measure_provider(previous)


def test_slices_of_an_equation_are_vgroups(fake) -> None:
    eq = MathTex("a", "b", "c")
    assert isinstance(eq[:2], VGroup) and len(VGroup(eq[:2])) == 1 and list(eq[:2]) == [eq[0], eq[1]]


def test_a_selection_refuses_a_source_changed_behind_its_handle(fake) -> None:
    eq = MathTex("x+y")
    y = eq.select_tex("y")  # resolved only when first needed
    x = eq.get_part_by_tex("x")
    eq.node.source = "z+x+y"
    with pytest.raises(ValueError, match="changed behind its handle"):
        list(y)
    with pytest.raises(ValueError, match="changed behind its handle"):
        x.get_center()


def test_a_part_or_selection_holds_only_its_equations_glyphs(fake) -> None:
    eq = MathTex("a", "+b").scale(2).shift(RIGHT)
    path = VMobject().set_points_as_corners([(5, 0, 0), (6, 0, 0)])
    for collection in (eq[0], eq.select_tex("b")):
        for add in (collection.add, collection.add_to_back, lambda m: collection.insert(0, m)):
            with pytest.raises(TypeError, match=r"VGroup\(part, mobject\)"):
                add(path)
    with pytest.raises(TypeError, match="only glyphs of its equation"):
        eq[1].add(MathTex("c").select_tex("c")[0])
    assert path.node.parent is None and len(eq[0]) == 1
    eq[1].add(eq.select_tex("a")[0])  # a glyph of its own equation is a glyph it may hold
    together = VGroup(eq[0], path)  # the form the message names
    assert together.get_right()[0] == pytest.approx(6)


def test_match_style_of_an_equation_with_one_paint_declares_nothing(fake) -> None:
    """Matched at the declared match's levels (parts, then glyphs): whether a source part
    holds glyphs is asked of the structure, and neither equation declares."""
    source, target = MathTex("a", "b", color=RED), MathTex("x", "y")
    target.match_style(source)
    assert not source.glyphs_declared and not target.glyphs_declared
    assert target.node.fill_color == pytest.approx(Color(RED))
    previous = set_measure_provider(None)
    try:
        part_source = MathTex("c", "d", color=BLUE)
        target.match_style(part_source[0], family=False)  # reads the part's own style only: no provider asked
        assert not part_source.glyphs_declared and not target.glyphs_declared
    finally:
        set_measure_provider(previous)


def test_match_style_of_parts_painted_apart_is_matched_part_by_part(fake) -> None:
    source, target = MathTex("a", "b"), MathTex("x", "y")
    source[1].set_color(RED)
    target.match_style(source)
    assert [g.get_fill_color() for g in target[0]] == [Color(WHITE)]
    assert [g.get_fill_color() for g in target[1]] == [Color(RED)]


def test_parts_glyphs_and_added_mobjects_read_in_scene_coordinates_inside_an_owner(fake) -> None:
    eq = MathTex("a", "+b")
    tick = VMobject().set_points_as_corners([(0, 2, 0), (1, 2, 0)])
    eq.add(tick)
    b, glyph = eq[1], eq.select_tex("b")[0]
    before = (b.get_center(), glyph.get_center(), tick.points.copy(), eq.get_center())
    world = InWorld(eq).scale(2, about_point=ORIGIN).shift(RIGHT)  # a rigid owner above the equation

    def moved(p):
        return 2 * np.asarray(p, dtype=float) + RIGHT

    assert np.allclose(b.get_center(), moved(before[0])) and np.allclose(glyph.get_center(), moved(before[1]))
    assert np.allclose(tick.points, moved(before[2])) and np.allclose(eq.get_center(), moved(before[3]))
    b.shift(UP)  # an edit through a member is in scene coordinates too
    assert np.allclose(b.get_center(), moved(before[0]) + UP)
    assert np.allclose(VGroup(eq).shift(LEFT).get_center(), world.get_center())
    title = Title("A title")
    bottom = title.select_tex("A title").get_bottom()[1]
    VGroup(title).scale(0.5, about_point=ORIGIN)  # a Title's underline, held by the title
    assert np.allclose(title.underline.points[:, 1], 0.5 * (bottom - MED_SMALL_BUFF))


def test_a_collection_holding_an_equation_and_its_part_moves_the_part_once(fake) -> None:
    eq = MathTex("a", "+b")
    a0, b0 = eq[0].get_center(), eq[1].get_center()
    VGroup(eq, eq[0]).shift(RIGHT)
    assert np.allclose(eq[0].get_center(), a0 + RIGHT) and np.allclose(eq[1].get_center(), b0 + RIGHT)



def test_a_mobject_moving_between_an_owner_and_an_equation_in_it_stays_where_it_is(fake) -> None:
    eq = MathTex("a+b")
    path = VMobject().set_points_as_corners([(0, 3, 0), (1, 3, 0)])
    InWorld(eq, path).scale(2, about_point=ORIGIN).shift(RIGHT)
    drawn = path.points.copy()
    eq.add(path)
    assert path.node.parent is eq.node and np.allclose(path.points, drawn)
    eq.remove(path)  # back to the InWorld, which draws it through its own transform
    assert np.allclose(path.points, drawn)
    # One edit from the old owner's coordinates to the new: a turned equation under a
    # stretched owner moves into an equation there with no shear on the way.
    # Where it is drawn is read off a path it holds: the kernel refuses to read a typeset
    # turned by less than a quarter turn (its extent is its glyphs' outlines).
    base, turned = MathTex("a"), MathTex("d")
    turned.add(VMobject().set_points_as_corners([(0, 0, 0), (1, 0.5, 0)]))
    turned.rotate(PI / 4, about_point=ORIGIN)
    InWorld(base, turned).stretch(2, 0, about_point=ORIGIN)
    marker = turned.submobjects[-1]
    drawn = marker.points.copy()
    base.add(turned)
    assert np.allclose(marker.points, drawn)


def test_an_attachment_that_fails_leaves_the_tree_as_it_was(fake, monkeypatch) -> None:
    from palladion.glyphs import typeset

    outer = MathTex("a+b").stretch(2, 0)
    inner = MathTex("c")
    inner.add(VMobject().set_points_as_corners([(0, 3, 0), (1, 3, 0)]))  # converting it re-enters inner's sync
    flat = MathTex("d")
    flat.node.scale = 0., 1., 1.  # nothing says how it would stand in another equation
    with pytest.raises(ValueError, match="nothing to draw"):
        outer.add(inner, flat)
    assert outer.node.children == [] and inner.node.parent is None and flat.node.parent is None
    outer.add(turned := MathTex("d").rotate(PI / 4))  # a turn in a stretched one is a lean
    assert turned.node.parent is outer.node and turned.node.skew[0] != 0


def _tick(y: float = 3):
    return VMobject().set_points_as_corners([(0, y, 0), (1, y, 0)])


TICK = np.array([[0, 3, 0], [1 / 3, 3, 0], [2 / 3, 3, 0], [1, 3, 0]], dtype=float)


def test_a_mobject_entering_through_a_held_group_is_converted_as_it_enters(fake) -> None:
    eq = MathTex("a+b").scale(2).shift(RIGHT)
    group = VGroup()
    eq.add(group)
    path = _tick()
    group.add(path)
    assert np.allclose(path.points, TICK)  # its first direct read, the equation unread
    path.shift(UP)
    assert np.allclose(path.points, TICK + UP)
    group.remove(path)
    assert path.node.parent is None and np.allclose(path.points, TICK + UP)  # given back where it was drawn
    other = MathTex("c")
    other_group = VGroup()
    other.add(other_group)
    world_path = _tick()
    InWorld(other, world_path).scale(2, about_point=ORIGIN).shift(RIGHT)  # an owner that does not convert
    drawn = world_path.points.copy()
    other_group.add(world_path)  # from the InWorld into the equation, in one settlement
    assert world_path.node.parent is other.node and np.allclose(world_path.points, drawn)


def test_a_mobject_leaving_an_inner_equation_for_the_outer_stays_where_it_is(fake) -> None:
    outer, inner, path = MathTex("a+b").scale(2).shift(RIGHT), MathTex("c"), _tick()
    inner.add(path)
    outer.add(inner, path)
    assert path.node.parent is inner.node
    inner.remove(path)
    assert path.node.parent is outer.node and np.allclose(path.points, TICK)
    s = Scene()
    s.add(outer)
    s.to_wire()
    assert np.allclose(path.points, TICK)


@pytest.mark.parametrize("direction", ["inner to outer", "outer to inner"])
def test_a_mobject_moving_between_equations_is_converted_once(fake, direction) -> None:
    # The kernel asks the outer equation first: either the one it leaves or the one it enters.
    outer, inner, path = MathTex("a+b").scale(2).shift(RIGHT), MathTex("c").scale(3), _tick()
    outer.add(inner)
    if direction == "inner to outer":
        inner.add(path)
        outer.add(path)
        inner.remove(path)
        assert path.node.parent is outer.node
    else:
        outer.add(path)
        inner.add(path)
        assert path.node.parent is inner.node
    assert np.allclose(path.points, TICK)


def test_a_grouping_owner_added_to_a_moved_equation_reads_where_it_was_drawn(fake) -> None:
    class Grouping(Owner):  # as Axes: its node holds no transform
        RIGID = False

    eq = MathTex("a+b").scale(2).shift(3 * RIGHT)
    tick = _tick()
    eq.add(Grouping(Group(), tick))
    assert np.allclose(tick.points, TICK)
    assert eq.get_top()[1] == pytest.approx(3) and eq.get_left()[0] == pytest.approx(0)


def test_a_conversion_out_of_the_picture_plane_is_refused_without_a_trace(fake) -> None:
    eq = MathTex("a+b")
    InWorld(eq).rotate(PI / 2, axis=RIGHT, about_point=ORIGIN)  # turned out of the picture plane
    line = _tick()
    with pytest.raises(ValueError, match="picture plane.*VGroup"):
        eq.add(line)
    assert line.node.parent is None and np.allclose(line.points, TICK)
    assert not any(m is line for m in eq._submobjects) and tuple(eq.node.translation) == (0.0, 0.0, 0.0)


def test_nothing_foreign_is_added_into_a_glyph(fake) -> None:
    eq = MathTex("a", "b").scale(2).shift(RIGHT)
    path = _tick()
    glyph = eq[0][0]
    for add in (glyph.add, glyph.add_to_back, lambda m: glyph.insert(0, m)):
        with pytest.raises(TypeError, match=r"holds nothing.*VGroup\(part, mobject\)"):
            add(path)
    assert path.node.parent is None and glyph.submobjects == [] and np.allclose(path.points, TICK)
    single = SingleStringMathTex("x")
    with pytest.raises(TypeError, match="holds nothing"):
        single[0].add(path)


def test_an_equation_added_to_an_equation_stays_where_it_is(fake) -> None:
    # The kernel's truth test of the entering equation declares its glyphs as it enters.
    for inner in (SingleStringMathTex("b"), MathTex("b", "c")):
        outer = MathTex("a").scale(2).shift(RIGHT)
        inner.shift(3 * UP)
        at = inner.get_center()
        outer.add(inner)
        assert inner.node.parent is outer.node and np.allclose(inner.get_center(), at)


def test_an_assignment_keeps_its_own_parts_and_glyphs(fake) -> None:
    eq = MathTex("a", r"\text{}", "b")  # the middle part has no glyph: no node would show it gone
    assert len(eq[1]) == 0
    with pytest.raises(ValueError, match="is its own.*VGroup of the parts wanted"):
        eq.submobjects = [eq[0], eq[2]]
    fresh = MathTex("a", "b")
    with pytest.raises(ValueError, match="is its own"):
        fresh.submobjects = []
    assert not fresh.glyphs_declared and not fresh[0].resolved  # refused before anything is declared
    with pytest.raises(ValueError, match="its glyphs are its own"):
        SingleStringMathTex("xy").submobjects = []
    eq.submobjects = [eq[2], eq[1], eq[0]]  # reordering keeps them all
    assert [p.tex_string for p in eq] == ["b", r"\text{}", "a"]
    assert [p.tex_string for p in MathTex("b", "a", organize_left_to_right=True)] == ["b", "a"]


def test_a_move_between_owners_sharing_one_reads_only_below_it(fake) -> None:
    x = time()
    eq, line = MathTex("a"), _tick()
    world = InWorld(eq, line)
    world.shift(point([x, 0, 0]))  # cancels between the two sides: no expression enters the line
    eq.add(line)
    eq.remove(line)
    world.remove(line)
    assert float(line.get_center()[0]) == pytest.approx(0.5)
    line.add_line_to(np.array([2.0, 3.0, 0.0]))  # still a constant path
    outer, inner, path = MathTex("a"), MathTex("b"), _tick()
    inner.add(path)
    outer.add(inner, path)
    Flex(outer)  # placed by a layout: the slot is not read for a move inside it
    inner.remove(path)
    assert path.node.parent is outer.node


def test_a_refused_add_during_declaration_leaves_the_parts_lazy(fake) -> None:
    eq, path = MathTex("a", "b"), _tick()
    world = InWorld(eq).rotate(PI / 2, axis=RIGHT, about_point=ORIGIN)
    with pytest.raises(ValueError, match="picture plane"):
        eq.add(eq.select_tex("a"), path)  # declares the glyphs, then refuses the path
    assert not eq.glyphs_declared and not eq[0].resolved and not eq[1].resolved
    assert "_part_items" not in eq[0].__dict__ and path.node.parent is None
    s = Scene()
    s.add(world)
    s.to_wire()


def test_a_refused_add_leaves_the_equation_uncentred(fake) -> None:
    eq, line = MathTex("a"), _tick()
    Flex(InWorld(eq))
    with pytest.raises(ValueError, match="slots of a layout.*to the equation before the equation goes into"):
        eq.add(line)  # the layout has not placed the world: where the line goes is unknown
    assert tuple(eq.node.translation) == (0.0, 0.0, 0.0) and line.node.parent is None



def test_a_move_through_a_layouts_slots_is_refused(fake) -> None:
    eq, path = MathTex("a"), _tick()
    flex = Flex(eq, path, gap=3)
    with pytest.raises(ValueError, match="slots of a layout.*before the equation goes into the layout"):
        eq.add(path)  # from its own slot into the equation's
    assert path.node.parent is flex.node and np.allclose(path._points, TICK)
    assert tuple(eq.node.translation) == (0.0, 0.0, 0.0) and not eq.glyphs_declared
    held_eq, line = MathTex("b"), _tick()
    Flex(InWorld(held_eq, line))  # both in one slot, under the transform they share
    held_eq.add(line)
    assert line.node.parent is held_eq.node
    placed, tick = MathTex("c"), _tick()
    placed.add(tick)
    Flex(placed)
    before = tick._points.copy()
    with pytest.raises(ValueError, match="slots of a layout.*remove it from the equation before the equation goes"):
        placed.remove(tick)  # the advice names the removal, not an add that was already made
    assert tick.node.parent is placed.node and np.array_equal(tick._points, before)


def test_the_plane_test_reads_only_what_couples_the_plane_with_z(fake) -> None:
    eq, line = MathTex("a"), _tick()
    InWorld(eq).rotate(PI / 2, axis=RIGHT, about_point=ORIGIN).scale(2e8, about_point=ORIGIN)
    with pytest.raises(ValueError, match="picture plane"):
        eq.add(line)  # turned out of the plane, however small its inverse
    assert line.node.parent is None and np.allclose(line.points, TICK)
    wide, flat = MathTex("a").stretch(2e9, 0, about_point=ORIGIN), _tick()
    wide.add(flat)  # an in-plane scale is used as computed
    assert np.allclose(flat.points[:, 0], TICK[:, 0]) and np.ptp(flat._points[:, 0]) > 0
    lifted, path = MathTex("a").shift([2e9, 0, 1]), _tick()
    with pytest.raises(ValueError, match="picture plane"):
        lifted.add(path)  # a real z offset, however large the in-plane one
    assert path.node.parent is None and np.allclose(path.points, TICK)
    for turn_first in (False, True):
        x = time()
        flipped, path = MathTex("a"), _tick()
        world = InWorld(flipped)
        if turn_first:
            world.rotate(PI, axis=RIGHT, about_point=ORIGIN)
        world.shift(point([0, x, 0]))
        if not turn_first:
            world.rotate(PI, axis=RIGHT, about_point=ORIGIN)
        flipped.add(path)  # a flip keeps the plane: no stray term of x in z
        assert path.node.parent is flipped.node and not np.any(path._points[:, 2])
    x = time()
    raised, path = MathTex("a"), _tick()
    InWorld(raised).shift(point([0, 0, x]))
    with pytest.raises(ValueError, match="picture plane"):
        raised.add(path)  # a real shift along z
    # Reads of one property on two nodes print alike and are not one term.
    a, b = VMobject().node.read_world(14), VMobject().node.read_world(14)
    apart, path = MathTex("a"), _tick()
    InWorld(apart).shift(point([0, 0, a - b]))
    with pytest.raises(ValueError, match="picture plane"):
        apart.add(path)


def test_glyphs_share_the_source_they_were_typeset_from(fake) -> None:
    from palladion.tex import Tex
    glyphs = Tex("ab cd").declare_glyphs()
    assert all(g._typeset_from is glyphs[0]._typeset_from for g in glyphs)
    r = glyphs[0].item.source
    src = glyphs[0]._equation.node.source
    assert repr(glyphs[0]) == f"<TexGlyph 0 {src.encode()[r[0]:r[1]].decode()!r} of Tex>"


def test_an_in_place_edit_of_an_equations_members_is_an_assignment(fake) -> None:
    """The kernel's bound list: `append`, `remove` and item assignment on
    `eq.submobjects` go through the setter, so the equation converts what enters and
    leaves and refuses dropping its own parts, as an assignment does."""
    eq = MathTex("a", "b").shift(RIGHT)
    path = VMobject().set_points_as_corners([(0, 3, 0), (1, 3, 0)])
    drawn = path.points.copy()
    eq.submobjects.append(path)
    assert path.node.parent is eq.node and np.allclose(path.points, drawn)
    other = VMobject().set_points_as_corners([(0, -3, 0), (1, -3, 0)])
    eq.submobjects[-1] = other
    assert other.node.parent is eq.node and path.node.parent is None and np.allclose(path.points, drawn)
    eq.submobjects.remove(other)
    assert other.node.parent is None and eq.submobjects == list(eq._parts)
    parts = list(eq.submobjects)
    with pytest.raises(ValueError, match="its own"):
        eq.submobjects[0] = path
    assert eq.submobjects == parts and path.node.parent is None


def test_a_member_at_the_back_of_an_equation_is_drawn_beneath_its_glyphs(fake) -> None:
    """An equation's ink is its glyph nodes, its members, so the kernel's refusal for a
    typeset whose glyphs are one node does not apply: a member at the back and Manim's
    background rectangle go in before the glyphs, and stay where they were drawn."""
    from palladion.geometry import BackgroundRectangle

    eq = MathTex("a", "+b").scale(2).shift(RIGHT + UP)
    box = [eq.get_critical_point(d) for d in (LEFT, RIGHT, DOWN, UP)]
    assert eq.add_to_back() is eq and not eq.glyphs_declared  # Manim's: adding none changes nothing
    path = VMobject().set_points_as_corners([(5, 0, 0), (6, 0, 0)])
    drawn = path.points.copy()
    eq.add_to_back(path)
    assert eq.glyphs_declared and eq.submobjects[0] is path and np.allclose(path.points, drawn)
    eq.remove(path)
    assert eq.add_background_rectangle() is eq
    rect = eq.background_rectangle
    assert isinstance(rect, BackgroundRectangle) and eq.submobjects[0] is rect
    assert np.allclose([rect.get_critical_point(d) for d in (LEFT, RIGHT, DOWN, UP)], box)
    drawn_in = list(eq.node.children)  # an owner's members are its node's children, in draw order
    assert drawn_in.index(rect.node) < min(drawn_in.index(g.node) for g in eq.declare_glyphs())


def test_a_background_of_a_member_of_an_equation_is_placed_once(fake) -> None:
    # The equation converts what enters through its members; the kernel does not again.
    from palladion.geometry import Square

    eq = MathTex("a", "b")
    sq = Square().shift(4 * RIGHT)
    eq.add(sq)
    eq.shift(2 * RIGHT)
    centre, width = sq.get_center(), sq.width
    sq.add_background_rectangle()
    rect = sq.background_rectangle
    assert np.allclose(rect.get_center(), centre) and rect.width == pytest.approx(width)


def test_matching_the_style_of_an_equation_member_by_member_sees_its_glyphs(fake) -> None:
    from palladion.geometry import Square

    src = MathTex("a", "b")
    src.add(Square(color=RED, fill_opacity=1))
    dst = MathTex("x", "y", "z")
    dst.match_style(src)
    assert [g.get_fill_color() for g in dst.declare_glyphs()] == [Color(WHITE), Color(WHITE), Color(RED)]


def test_a_background_of_an_equation_turned_off_a_quarter_turn_is_refused(fake) -> None:
    for declared in (False, True):
        eq = MathTex("/").rotate(PI / 4, about_point=ORIGIN)
        if declared:
            eq.declare_glyphs()
        with pytest.raises(NotImplementedError, match="not by a quarter turn"):
            eq.add_background_rectangle()
        assert not hasattr(eq, "background_rectangle")


def test_a_background_under_a_rigid_owner_inside_an_equation_is_put_back_by_the_kernel(fake) -> None:
    # The InWorld received it, not the equation: the equation's hook converted nothing.
    from palladion.geometry import Square

    eq = MathTex("a")
    sq = Square()
    eq.add(InWorld(sq))
    eq.shift(2 * RIGHT)
    centre = sq.get_center()
    sq.add_background_rectangle()
    assert np.allclose(sq.background_rectangle.get_center(), centre)


# -- one rule for a turned glyph: an extent read that would reduce a glyph's ink box turned
# off a quarter turn is refused, with the kernel's message, lazy or declared -------------------
def _refusal(read) -> str:
    with pytest.raises(NotImplementedError, match="not by a quarter turn") as e:
        read()
    return str(e.value)


def test_a_turned_equation_refuses_the_same_reads_lazy_and_declared(fake) -> None:
    from palladion.geometry import Dot, SurroundingRectangle

    lazy = MathTex("O").rotate(PI / 4, about_point=ORIGIN)
    message = _refusal(lambda: lazy.width)
    assert not lazy.glyphs_declared and "MathTex 'O'" in message
    eq = MathTex("O").rotate(PI / 4, about_point=ORIGIN)
    eq.submobjects  # declares the glyphs
    assert eq.glyphs_declared
    for read in (lambda: eq.width, eq.get_center, lambda: eq.next_to(Dot(), RIGHT),
                 lambda: SurroundingRectangle(eq), lambda: eq[0].width, lambda: eq[0][0].get_center()):
        assert _refusal(read) == message


def test_a_quarter_turn_a_flip_and_a_turn_out_of_the_plane_answer(fake) -> None:
    for turn in (lambda m: m.rotate(PI / 2, about_point=ORIGIN), lambda m: m.flip(about_point=ORIGIN),
                 lambda m: m.rotate(0.3, axis=RIGHT, about_point=ORIGIN)):
        lazy, eq = turn(MathTex("a", "b")), turn(MathTex("a", "b"))
        eq.declare_glyphs()
        np.testing.assert_allclose(eq.get_critical_point(UP + RIGHT), lazy.get_critical_point(UP + RIGHT),
                                   atol=1e-12)
        assert eq[0].width > 0


def test_one_turned_glyph_refuses_the_reads_that_reduce_it(fake) -> None:
    eq = MathTex("a", "b")
    eq[0][0].rotate(PI / 4, about_point=ORIGIN)
    message = _refusal(lambda: eq.width)
    assert message.startswith(f"MathTex {eq.node.source!r} is turned")
    assert _refusal(lambda: eq[0].width) == message
    assert eq[1].width > 0 and eq.select_tex("b").get_center() is not None


def test_edits_that_read_no_extent_still_work_after_a_turn(fake) -> None:
    from palladion.theme import BLUE

    for declared in (False, True):
        eq = MathTex("a", "b").rotate(PI / 4, about_point=ORIGIN)
        if declared:
            eq.declare_glyphs()
            eq[0][0].rotate(0.3, about_point=ORIGIN)
            eq[1].shift(UP).set_fill(BLUE)
        eq.rotate(0.3, about_point=RIGHT).shift(LEFT).set_color(RED)
        s = Scene()
        s.add(eq)
        s.to_wire()
    # a default pivot is the centre, an extent read: refused, naming the rewrite
    assert "about_point" in _refusal(lambda: eq[0].rotate(0.3))


def test_a_gradient_through_a_group_reaches_an_equations_glyphs(fake) -> None:
    from palladion.geometry import Square

    sq = Square()
    eq = MathTex("abc")
    VGroup(sq, eq).set_color_by_gradient("#FC6255", "#58C4DD")
    colours = [Color(m.node.fill_color).hex for m in (sq, *eq.declare_glyphs())]
    assert colours[0] == "#FC6255" and colours[-1] == "#58C4DD" and len(set(colours)) == 4


@pytest.mark.parametrize("member", [lambda eq: eq[0][0], lambda eq: eq[0], lambda eq: VGroup(eq[0][0])],
                         ids=["a glyph", "a part", "a group holding a glyph"])
def test_a_copy_of_a_part_or_glyph_sits_where_it_is(fake, member) -> None:
    eq = MathTex("abc")
    InWorld(eq).shift(2 * RIGHT)
    eq.shift(RIGHT)
    m = member(eq)
    assert m.copy().get_center() == pytest.approx(m.get_center())
