"""The order an equation hands out its glyphs in: TeX's output order (C3 V6), as
`Structure.order` gives it; keys, parts and selections stay on the typesetter's items
(AD9). The parity test against Manim's order is in `test_glyph_order_parity.py`."""

from __future__ import annotations

from palladion.core import Glyph
from palladion.mobject import using_measure_provider
from palladion.tex import MathTex, SingleStringMathTex
from palladion.tex.structure import Item, RecordedStructure, Structure, SyntaxNode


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
    # \sqrt[3]{x}: the index tucked over the sign's hook comes first, though the sign
    # reaches higher.
    syntax = tree((None, "ScopeRoot"), (0, "ItemCmd"), (1, "ClauseArgument"), (2, "Char"))
    sign, three = item(1, (0.14, -0.19, 0.92, 0.81)), item(3, (0.32, 0.40, 0.58, 0.74))
    assert Structure((sign, three), syntax).order == (1, 0)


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
    assert st.order == (4, 2, 3, 1, 0)  # y and its slash tie in the middle: the left edge first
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
