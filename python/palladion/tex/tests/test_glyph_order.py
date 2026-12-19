"""The order an equation hands out its glyphs in: TeX's output order (C3 V6), as
`Structure.order` gives it; keys, parts and selections stay on the typesetter's items
(AD9). The parity test against Manim's order is in `test_glyph_order_parity.py`."""

from __future__ import annotations

import pytest

from palladion.core import Glyph
from palladion.mobject import using_measure_provider
from palladion.tex import MathTex, SingleStringMathTex
from palladion.tex.structure import Item, RecordedStructure, Structure, SyntaxNode
from palladion.theme import BLUE, RED, Color


def tree(*nodes) -> tuple[SyntaxNode, ...]:
    """Nodes as `(parent, kind)` or `(parent, kind, start, end)`; ranges default to (0, 0)."""
    return tuple(SyntaxNode(n[0], *(n[2:4] if len(n) > 2 else (0, 0)), n[1]) for n in nodes)


def item(node, ink, source=None, rule=False) -> Item:
    return Item(source=source, node=node, ink=ink, rule=rule)


def fraction() -> Structure:
    """`\\frac{a}{b}` as the typesetter emits it: numerator, denominator, then the bar."""
    syntax = tree((None, "ScopeRoot", 0, 11), (0, "ItemCmd", 0, 11), (1, "ClauseArgument", 5, 8),
                  (1, "ClauseArgument", 8, 11))
    return Structure((item(2, (0.16, 0.67, 0.62, 1.12), (6, 7)), item(3, (0.22, -0.70, 0.59, 0.01), (9, 10)),
                      item(1, (0.12, 0.23, 0.65, 0.27), (0, 11), rule=True)), syntax)


def test_a_fraction_reads_numerator_bar_denominator() -> None:
    st = fraction()
    assert st.order == (0, 2, 1)
    assert [it.source for it in st.items] == [(6, 7), (9, 10), (0, 11)]  # the items keep the typesetter's order


def test_columns_go_left_to_right_and_top_to_bottom_inside_one() -> None:
    syntax = tree((None, "ScopeRoot"), (0, "Char"), (0, "Char"), (0, "Char"))
    right, low, high = (item(1, (2.0, 0.0, 2.5, 0.5)), item(2, (0.1, -1.0, 0.6, -0.5)),
                        item(3, (0.0, 0.5, 0.5, 1.0)))
    assert Structure((right, low, high), syntax).order == (2, 1, 0)


def test_a_child_subtree_is_one_unit() -> None:
    # \widehat{xy}: the accent overlaps only y, but its argument is one piece: the accent
    # comes before x, not between x and y.
    syntax = tree((None, "ScopeRoot"), (0, "ItemCmd"), (1, "ClauseArgument"), (2, "Char"), (2, "Char"))
    x, y, accent = item(3, (0.0, 0.0, 0.5, 0.5)), item(4, (0.6, 0.0, 1.1, 0.5)), item(1, (0.55, 0.6, 1.1, 0.8))
    assert Structure((x, y, accent), syntax).order == (2, 0, 1)


def test_ink_that_only_touches_does_not_make_a_column() -> None:
    # \sqrt{x}: the radical sign meets the bar at its corner; the bar and x are a column.
    syntax = tree((None, "ScopeRoot"), (0, "ItemCmd"), (1, "ClauseArgument"), (2, "Char"))
    sign, bar, x = (item(1, (0.0, -0.2, 1.0, 0.8)), item(1, (0.95, 0.77, 2.0, 0.81), rule=True),
                    item(3, (1.05, 0.0, 1.9, 0.44)))
    assert Structure((x, bar, sign), syntax).order == (2, 1, 0)


def test_top_to_bottom_goes_by_the_middle_of_the_ink() -> None:
    # \stackrel{?}{=}: the ? above the = comes first, whichever the typesetter emits first.
    syntax = tree((None, "ScopeRoot"), (0, "ItemCmd"), (1, "ClauseArgument"), (1, "ClauseArgument"))
    eq, q = item(3, (0.06, 0.13, 0.72, 0.37)), item(2, (0.25, 0.62, 0.53, 1.07))
    assert Structure((eq, q), syntax).order == (1, 0)
    assert Structure((q, eq), syntax).order == (0, 1)


def test_pieces_drawn_over_one_another_keep_the_typesetters_order() -> None:
    # Where ink lies over ink, geometry cannot tell TeX's order; the typesetter emits it.
    # \sqrt[3]{x}: the index over the sign's hook, which reaches higher, emitted first.
    syntax = tree((None, "ScopeRoot"), (0, "ItemCmd"), (1, "ClauseArgument"), (2, "Char"))
    sign, three = item(1, (0.14, -0.19, 0.92, 0.81)), item(3, (0.32, 0.40, 0.58, 0.74))
    assert Structure((three, sign), syntax).order == (0, 1)
    # x \not= y: the slash and the equals sign share a middle, and the = starts further
    # left; TeX sets the slash first, and so does the typesetter. x and y are neighbours.
    syntax = tree((None, "ScopeRoot"), (0, "Char"), (0, "ItemCmd"), (0, "Char"), (0, "Char"))
    x, slash, eq, y = (item(1, (0.03, -0.01, 0.6, 0.43)), item(2, (0.99, -0.22, 1.49, 0.72)),
                       item(3, (0.91, 0.13, 1.57, 0.37)), item(4, (1.93, -0.19, 2.4, 0.43)))
    assert Structure((x, slash, eq, y), syntax).order == (0, 1, 2, 3)
    assert Structure((x, eq, slash, y), syntax).order == (0, 1, 2, 3)
    # pieces drawn over one another go by their joint ink among the column's other pieces:
    # a bar above them comes first
    syntax = tree((None, "ScopeRoot"), (0, "Char"), (0, "Char"), (0, "Char"))
    bar, low, high = (item(1, (0.0, 1.2, 1.0, 1.3), rule=True), item(2, (0.1, -0.2, 0.9, 0.8)),
                      item(3, (0.2, 0.1, 0.8, 0.5)))
    assert Structure((low, high, bar), syntax).order == (2, 0, 1)


def matrix(order: list[int]) -> Structure:
    """`\\begin{pmatrix} a & b \\\\ c & d \\end{pmatrix}`'s items, emitted in `order` of
    (left paren, a, b, c, d, right paren)."""
    syntax = tree((None, "ScopeRoot"), (0, "ItemEnv"), (1, "ItemBegin"), (1, "ItemText"), (1, "TokenAmpersand"),
                  (1, "ItemText"), (1, "ItemNewLine"), (1, "ItemText"), (1, "TokenAmpersand"), (1, "ItemText"),
                  (1, "ItemEnd"))
    made = [item(1, (0.2, -0.9, 0.7, 1.4)), item(3, (0.8, 0.6, 1.2, 1.1)), item(5, (2.4, 0.6, 2.7, 1.3)),
            item(7, (0.8, -0.6, 1.2, -0.1)), item(9, (2.3, -0.6, 2.8, 0.1)), item(1, (2.8, -0.9, 3.3, 1.4))]
    return Structure(tuple(made[k] for k in order), syntax)


def test_an_environment_of_cells_keeps_source_order_row_by_row() -> None:
    by_columns = [0, 1, 3, 2, 4, 5]  # as the typesetter emits a matrix
    assert [by_columns[k] for k in matrix(by_columns).order] == [0, 1, 2, 3, 4, 5]
    backwards = [5, 4, 3, 2, 1, 0]
    assert [backwards[k] for k in matrix(backwards).order] == [0, 1, 2, 3, 4, 5]


def test_the_rows_of_the_equation_itself_keep_source_order() -> None:
    # `ab \\ c` (Manim sets a MathTex in align*): c sits under a, yet the first row comes first.
    syntax = tree((None, "ScopeRoot"), (0, "Char"), (0, "Char"), (0, "ItemNewLine"), (0, "Char"))
    a, b, c = item(1, (0.0, 0.0, 0.5, 0.5)), item(2, (0.6, 0.0, 1.1, 0.5)), item(4, (0.0, -1.0, 0.5, -0.5))
    assert Structure((c, b, a), syntax).order == (2, 1, 0)


def test_every_item_has_a_place() -> None:
    # An item with no node, or a node the tree does not have, is a piece of the root; an
    # item with no ink stands at its origin.
    syntax = tree((None, "ScopeRoot"), (0, "Char"), (0, "Char"))
    x, y = item(1, (0.0, 0.0, 0.5, 0.5)), item(2, (1.0, 0.0, 1.5, 0.5))
    slash = item(None, (1.05, -0.25, 1.45, 0.75), rule=True)  # over y, centred on it
    stray = item(99, (2.0, 0.0, 2.5, 0.5))
    blank = Item(source=None, node=1, ink=None, origin=(0.75, 0.0))
    st = Structure((stray, slash, blank, y, x), syntax)
    assert st.order == (4, 2, 1, 3, 0)  # the slash is drawn over y: the typesetter's order
    assert Structure((stray, slash, blank, y, x), syntax).order == st.order
    assert Structure((x,), ()).order == (0,) and Structure((), ()).order == ()


def test_the_keys_stay_on_the_typesetters_order() -> None:
    # Two items share a range (a pair of delimiters); the typesetter emits the right one
    # first, so it holds ordinal 0 wherever it is handed out (AD9).
    src = r"\left( x \right)"
    syntax = tree((None, "ScopeRoot", 0, 16), (0, "ItemLR", 0, 16), (1, "Char", 7, 8))
    right, left, x = (item(1, (1.0, -0.3, 1.3, 0.8), (0, 16)), item(1, (0.0, -0.3, 0.3, 0.8), (0, 16)),
                      item(2, (0.4, 0.0, 0.9, 0.5), (7, 8)))
    st = Structure((right, left, x), syntax)
    assert st.order == (1, 2, 0)
    assert st.keys() == [(0, 16, 0), (0, 16, 1), (7, 8, 0)]
    with using_measure_provider(RecordedStructure({src: st})):
        eq = SingleStringMathTex(src)
        assert [(g.index, (*g.node.source_range, g.node.ordinal)) for g in eq.declare_glyphs()] == [
            (1, (0, 16, 1)), (2, (7, 8, 0)), (0, (0, 16, 0))]


def test_an_equation_hands_out_its_glyphs_in_the_order() -> None:
    src = r"\frac{a}{b}"
    with using_measure_provider(RecordedStructure({src: fraction()})):
        single = SingleStringMathTex(src)
        assert [g.item.source for g in single.declare_glyphs()] == [(6, 7), (0, 11), (9, 10)]
        assert single.submobjects == single.declare_glyphs()
        assert [(*c.source_range, c.ordinal) for c in single.node.children if isinstance(c, Glyph)] == [
            (6, 7, 0), (0, 11, 0), (9, 10, 0)]  # the nodes under the equation's, as painted
        eq = MathTex(src)
        assert [g.item.source for g in eq[0]] == [(6, 7), (0, 11), (9, 10)]
        assert eq[0][1].item.rule
        assert [g.item.source for g in eq.select_tex("b}")] == [(9, 10)]
        assert [g.item.source for g in eq.select_term(r"\frac{a}{b}")] == [(6, 7), (0, 11), (9, 10)]
        assert [(*c.source_range, c.ordinal) for c in eq.node.children if isinstance(c, Glyph)] == [
            (6, 7, 0), (0, 11, 0), (9, 10, 0)]


# The scripts of one nucleus (the second exception): read as one node, the
# nucleus then one column of its scripts, superscripts above subscripts.

def attached(base_first: str, second: str) -> tuple[SyntaxNode, ...]:
    """The library's nesting of `x<base_first><second>` as `(x<base_first>)<second>`:
    0 root, 1 outer attach, 2 its clause, 3 inner attach, 4 inner clause, 5 nucleus,
    6 first marker, 7 first script, 8 second marker, 9 second script."""
    marker = {"_": "TokenUnderscore", "^": "TokenCaret"}
    return tree((None, "ScopeRoot"), (0, "ItemAttachComponent"), (1, "ClauseArgument"), (2, "ItemAttachComponent"),
                (3, "ClauseArgument"), (4, "ItemText"), (3, marker[base_first]), (3, "TokenWord"),
                (1, marker[second]), (1, "TokenWord"))


def test_scripts_written_subscript_first_follow_their_nucleus_as_one_column() -> None:
    syntax = attached("_", "^")
    x, two, i = (item(5, (0.03, -0.01, 0.53, 0.44)), item(9, (0.62, 0.41, 0.93, 0.88)),
                 item(7, (0.61, -0.25, 0.82, 0.22)))
    st = Structure((x, two, i), syntax)
    assert st.order == (0, 1, 2)  # x, 2, i, though 2 and i overlap and the tree makes (x_i) one unit
    assert st.syntax == syntax


def test_staggered_side_limits_are_one_column_after_the_sign() -> None:
    # \int_a^b: the subscript tucks under the slanted sign, the superscript stands right of it.
    syntax = attached("_", "^")
    sign, b, a = (item(5, (0.06, -0.86, 0.94, 1.36)), item(9, (1.05, 1.11, 1.33, 1.60)),
                  item(7, (0.60, -0.92, 0.96, -0.60)))
    assert Structure((sign, a, b), syntax).order == (0, 2, 1)


def test_limits_above_and_below_stay_one_column_top_to_bottom() -> None:
    # \int\limits_a^b: the limits clear the sign's ink above and below.
    syntax = attached("_", "^")
    sign, b, a = (item(5, (0.06, -0.86, 0.94, 1.36)), item(9, (0.59, 1.56, 0.88, 2.05)),
                  item(7, (0.10, -1.47, 0.46, -1.15)))
    assert Structure((sign, b, a), syntax).order == (1, 0, 2)


def test_a_prime_after_a_subscript_is_a_superscript() -> None:
    # x_0': the prime is the outer attach's own token, after the subscript.
    syntax = tree((None, "ScopeRoot"), (0, "ItemAttachComponent"), (1, "ClauseArgument"), (2, "ItemAttachComponent"),
                  (3, "ClauseArgument"), (4, "ItemText"), (3, "TokenUnderscore"), (3, "TokenWord"),
                  (1, "TokenApostrophe"))
    x, prime, zero = (item(5, (0.03, -0.01, 0.53, 0.44)), item(8, (0.62, 0.48, 0.81, 0.80)),
                      item(7, (0.61, -0.26, 0.93, 0.22)))
    assert Structure((x, prime, zero), syntax).order == (0, 1, 2)


def test_an_empty_nucleus_puts_its_scripts_first() -> None:
    # {}_a^b X: the column of scripts, then what follows.
    syntax = attached("_", "^") + (SyntaxNode(0, 0, 0, "ItemText"),)
    b, a, big_x = (item(9, (0.05, 0.41, 0.33, 0.90)), item(7, (0.04, -0.25, 0.40, 0.06)),
                   item(10, (0.51, 0.0, 1.34, 0.68)))
    syntax = tuple(n if k != 5 else SyntaxNode(4, 0, 0, "ItemCurly") for k, n in enumerate(syntax))
    assert Structure((big_x, a, b), syntax).order == (2, 1, 0)


def test_display_limits_of_one_nucleus_are_one_column_of_all_its_scripts() -> None:
    # \sum''_a in display: both primes are superscripts set above the sign, and the
    # nested attaches put the second prime outside the unit holding the first; read as
    # one nucleus the primes go left to right above the sign, the subscript below.
    syntax = tree((None, "ScopeRoot"), (0, "ItemAttachComponent"), (1, "ClauseArgument"), (2, "ItemAttachComponent"),
                  (3, "ClauseArgument"), (4, "ItemAttachComponent"), (5, "ClauseArgument"), (6, "ItemCmd"),
                  (5, "TokenApostrophe"), (3, "TokenApostrophe"), (1, "TokenUnderscore"), (1, "TokenWord"))
    sign, first, second, a = (item(7, (0.06, -0.45, 1.39, 0.95)), item(8, (0.54, 1.15, 0.73, 1.47)),
                              item(9, (0.77, 1.15, 0.96, 1.47)), item(11, (0.55, -1.06, 0.91, -0.74)))
    assert Structure((sign, first, second, a), syntax).order == (1, 2, 0, 3)


def test_a_piece_overlapping_two_columns_joins_them() -> None:
    # p and q only touch; r, starting right of both, overlaps each by more than a quarter
    # of its width: the three are one column, top to bottom.
    syntax = tree((None, "ScopeRoot"), (0, "Char"), (0, "Char"), (0, "Char"))
    p, q, r = item(1, (0.0, 0.0, 1.0, 1.0)), item(2, (0.85, -0.5, 2.0, 0.5)), item(3, (0.88, 0.5, 1.3, 1.5))
    assert Structure((p, q, r), syntax).order == (2, 0, 1)


def test_ranks_are_the_inverse_of_the_order_and_kept() -> None:
    st = fraction()
    assert st.rank == (0, 2, 1) and st.rank is st.rank
    assert st.in_order([2, 1, 0]) == [0, 2, 1]


def stacked_scripts() -> Structure:
    """`x_i^2` with the scripts stacked: the order is x, 2, i."""
    return Structure((item(5, (0.03, -0.01, 0.53, 0.44), (0, 1)), item(9, (0.62, 0.41, 0.93, 0.88), (4, 5)),
                      item(7, (0.61, -0.25, 0.82, 0.22), (2, 3))), attached("_", "^"))


def test_an_equation_of_parts_hands_out_its_parts_in_order_each_in_the_order() -> None:
    # MathTex("x", "_i", "^2", arg_separator=""): Manim's family, which Write and a
    # gradient walk, is its parts in order, each part's glyphs in TeX's order.
    with using_measure_provider(RecordedStructure({"x_i^2": stacked_scripts()})):
        eq = MathTex("x", "_i", "^2", arg_separator="")
        seq = [(0, 1), (2, 3), (4, 5)]
        assert [g.item.source for g in eq.declare_glyphs()] == seq
        assert [g.item.source for g in eq.family_members_with_points()] == seq
        assert [c.source_range for c in eq.node.children if isinstance(c, Glyph)] == seq
        eq.set_submobject_colors_by_gradient(RED, BLUE)
        colours = [tuple(c.node.fill_color[:3]) for c in eq.declare_glyphs()]
        assert colours[0] == pytest.approx(tuple(Color(RED)[:3]))
        assert colours[2] == pytest.approx(tuple(Color(BLUE)[:3]))
        assert [g.item.source for g in SingleStringMathTex("x_i^2").declare_glyphs()] == [(0, 1), (4, 5), (2, 3)]


def test_the_sequence_follows_the_parts_in_their_current_order() -> None:
    # Reordering the parts (organize_left_to_right, sort, invert) reorders the family;
    # declare_glyphs, the family walk and the node children follow it, each part's
    # glyphs in TeX's order (Manim's family walks its parts in their current order).
    with using_measure_provider(RecordedStructure({"x_i^2": stacked_scripts()})):
        eq = MathTex("x", "_i", "^2", arg_separator="")
        eq.invert()
        seq = [(4, 5), (2, 3), (0, 1)]
        assert [g.item.source for g in eq.declare_glyphs()] == seq
        assert [g.item.source for g in eq.family_members_with_points()] == seq
        assert [c.source_range for c in eq.node.children if isinstance(c, Glyph)] == seq
        by_x = MathTex("x", "_i", "^2", arg_separator="")
        by_x.sort(submob_func=lambda m: -m.get_center()[1])  # highest part first
        assert [g.item.source for g in by_x.declare_glyphs()] == [(4, 5), (0, 1), (2, 3)]
        assert by_x.declare_glyphs() == by_x.family_members_with_points()


def test_a_replaced_structure_does_not_carry_the_caches() -> None:
    import dataclasses

    st = fraction()
    assert st.rank == (0, 2, 1)
    swapped = dataclasses.replace(st, items=(st.items[2], st.items[1], st.items[0]))
    assert swapped.order == (2, 0, 1) and swapped.rank == (1, 2, 0)  # recomputed, not copied
    assert [swapped.items[i].rule for i in swapped.order] == [False, True, False]


def test_a_long_flat_run_compares_each_piece_with_few_others(monkeypatch) -> None:
    from palladion.glyphs import structure  # where the order is computed

    calls = []
    real = structure._stacked
    monkeypatch.setattr(structure, "_stacked", lambda a, b: calls.append(1) or real(a, b))
    n = 2000  # each piece touches the next, so the sweep compares neighbours only
    syntax = tree((None, "ScopeRoot"), *[(0, "Char")] * n)
    items = tuple(item(k + 1, (0.5 * k, 0.0, 0.5 * k + 0.5, 0.5)) for k in range(n))
    assert Structure(items, syntax).order == tuple(range(n))
    assert 0 < len(calls) <= 2 * n  # every pair would be n(n-1)/2


def test_an_authors_edit_of_the_parts_wins_over_texs_order() -> None:
    # TeX's order is the order an equation is built with; after an author reorders a
    # part's members or adds a glyph to another part, the sequence is the family's, as
    # Manim's. Measured on the pinned release for MathTex("ab", "c"): after
    # eq[1].add(eq[0][0]) its family walks b, c, a; after invert(recursive=True), c, b, a.
    src = "ab c"
    syntax = tree((None, "ScopeRoot", 0, 4), (0, "Char", 0, 1), (0, "Char", 1, 2), (0, "Char", 3, 4))
    st = Structure((item(1, (0.0, 0.0, 0.4, 0.5), (0, 1)), item(2, (0.5, 0.0, 0.9, 0.5), (1, 2)),
                    item(3, (1.2, 0.0, 1.6, 0.5), (3, 4))), syntax)
    for change, expected in [(lambda eq: eq[1].add(eq[0][0]), ["b", "c", "a"]),
                             (lambda eq: eq.invert(recursive=True), ["c", "b", "a"])]:
        with using_measure_provider(RecordedStructure({src: st})):
            eq = MathTex("ab", "c")
            change(eq)
            text = lambda r: src[r[0]:r[1]]
            assert [text(g.item.source) for g in eq.declare_glyphs()] == expected
            assert [text(g.item.source) for g in eq.family_members_with_points()] == expected
            assert [text(c.source_range) for c in eq.node.children if isinstance(c, Glyph)] == expected


def test_a_selection_keeps_its_items_and_their_order_through_a_pickle_and_a_copy() -> None:
    import pickle

    src = r"\frac{a}{b}"
    expected = [(6, 7), (0, 11), (9, 10)]  # numerator, bar, denominator
    with using_measure_provider(RecordedStructure({src: fraction()})):
        eq = MathTex(src)
        lazy, resolved = eq.select_term(src), eq.select_tex(src)
        assert [g.item.source for g in resolved] == expected
        eq2, lazy2, resolved2 = pickle.loads(pickle.dumps((eq, lazy, resolved)))
        assert [g.item.source for g in lazy2] == expected and [g.item.source for g in resolved2] == expected
        assert all(g._equation is eq2 for g in lazy2) and eq2._structure.order == (0, 2, 1)
        assert [g.item.source for g in eq2.declare_glyphs()] == expected
        copied = eq.copy()
        assert [g.item.source for g in copied[0]] == expected
        assert [g.item.source for g in copied.declare_glyphs()] == expected
        fresh = pickle.loads(pickle.dumps(MathTex(src)))  # never declared: asks again on load
        assert [g.item.source for g in fresh[0]] == expected
