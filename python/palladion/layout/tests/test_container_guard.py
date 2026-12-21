"""The container guard and its control (C3 AD3; V8 M2).

While a container is open (inside `with Flex(...) as row:`), a read of a bound it
places raises `UNFINISHED_LAYOUT_READ` at the author's line. Once it is finished (the
block ends, or the constructor returns when it is built without `with`), the same read
asks the layout measurement for the whole layout tree and returns numbers.
"""

from __future__ import annotations

import inspect

import numpy as np
import pytest

from palladion import expr as X
from palladion.ir.diagnostics import DiagnosticError
from palladion.layout import Flex, Grid
from palladion.layout.measure import (FlexLayout, GridLayout, LayoutNode, LayoutRequest, RecordedLayout,
                                      layout_request)
from palladion.mobject import (InWorld, Mobject, RecordedBoxes, TypesetRequest, VMobject, set_measure_provider,
                               using_measure_provider)
from palladion.theme.constants import DOWN, ORIGIN, RIGHT, UP
from palladion.tex import MathTex
from palladion.text import Text


def rect(w: float, h: float, key: str | None = None) -> VMobject:
    """A w x h rectangle centred on the origin: its box is (w, h) with its origin at the centre."""
    x, y = w / 2, h / 2
    return VMobject(key=key).set_points_as_corners([(-x, -y, 0), (x, -y, 0), (x, y, 0), (-x, y, 0), (-x, -y, 0)])


ROW = LayoutRequest((
    LayoutNode(None, container=FlexLayout(gap=0.5)),
    LayoutNode(0, box=(2.0, 1.0, 1.0, 0.5)),
    LayoutNode(0, box=(1.0, 1.0, 0.5, 0.5)),
))
# A row of a 2 x 1 and a 1 x 1 box, gap 0.5: 3.5 wide, centred on the row's origin.
ROW_BOXES = [(-1.75, -0.5, 1.75, 0.5, 0.0, 0.0, -0.5),
             (-1.75, -0.5, 0.25, 0.5, -0.75, 0.0, -0.5),
             (0.75, -0.5, 1.75, 0.5, 1.25, 0.0, -0.5)]


@pytest.fixture
def layouts():
    with using_measure_provider(RecordedLayout({ROW: ROW_BOXES})) as p:
        yield p


def _raises_here(fn, *args):
    """`fn(*args)` raises UNFINISHED_LAYOUT_READ at the caller's line (the line that
    calls this helper stands for the author's)."""
    line = inspect.currentframe().f_back.f_lineno
    with pytest.raises(DiagnosticError) as info:
        fn(*args)
    e = info.value
    assert e.code == "UNFINISHED_LAYOUT_READ", str(e)
    assert e.file == __file__ and e.line == line, (e.file, e.line, line)
    message = str(e)
    assert "with" in message and ".live" in message and "always.next_to" in message, message
    return message


# -- the guard ---------------------------------------------------------------------------

def test_an_items_bound_read_while_its_container_is_open_raises_at_the_authors_line(layouts) -> None:
    a, b = rect(2, 1, "a"), rect(1, 1, "b")
    with Flex(gap=0.5, key="row") as row:
        row.add(a, b)
        message = _raises_here(lambda: a.get_center())
        assert "'a'" in message and "Flex 'row'" in message
        _raises_here(lambda: b.width)
        _raises_here(lambda: rect(1, 1).next_to(a, DOWN))
        line = inspect.currentframe().f_lineno + 2
        with pytest.raises(DiagnosticError) as info:
            a.get_left()
        assert (info.value.code, info.value.line) == ("UNFINISHED_LAYOUT_READ", line)
        a.shift(UP)  # a vector maps through the container's node alone: no bound is read
        a.shift(DOWN)
    assert np.allclose(a.get_center(), (-0.75, 0, 0))


def test_the_containers_own_extent_read_while_it_is_open_raises(layouts) -> None:
    with Flex(gap=0.5, key="row") as row:
        row.add(rect(2, 1), rect(1, 1))
        message = _raises_here(lambda: row.get_center())
        assert "Flex 'row'" in message
        _raises_here(lambda: row.width)
        row.shift(RIGHT)  # moving the container reads nothing
    assert row.width == pytest.approx(3.5) and np.allclose(row.get_center(), RIGHT)


def test_an_item_of_a_nested_container_raises_while_the_outer_one_is_open() -> None:
    a, b, c = rect(1, 1, "a"), rect(1, 1, "b"), rect(1, 1, "c")
    with Grid(columns=2, key="grid") as grid:
        inner = Flex(a, b, key="inner")  # finished itself, but placed by the open grid
        grid.add(inner, c)
        message = _raises_here(lambda: a.get_center())
        assert "Grid 'grid'" in message
        _raises_here(lambda: inner.get_center())
        with Flex(key="deep") as deep:
            grid.add(deep)
            deep.add(rect(1, 1, "d"))
            _raises_here(lambda: deep.submobjects[0].get_top())


def test_an_open_container_anywhere_in_the_tree_holds_every_read_of_it() -> None:
    """The whole tree is measured at once, so a container still open below the one read
    (or beside the item read) holds the read, and the provider is not asked."""
    c = rect(1, 1, "c")
    provider = RecordedLayout()
    with using_measure_provider(provider):
        outer = Flex(c, key="outer")
        with Flex(key="inner") as inner:
            outer.add(inner)
            inner.add(rect(1, 1))
            message = _raises_here(lambda: outer.get_center())
            assert "Flex 'inner'" in message and "Flex 'outer'" in message
            assert "Flex 'inner'" in _raises_here(lambda: c.get_center())
            assert provider.asked == []
        request = layout_request(outer)
        provider.record(request, [(-1, -0.5, 1, 0.5, 0, 0, -0.5), (-1, -0.5, 0, 0.5, -0.5, 0, -0.5),
                                  (0, -0.5, 1, 0.5, 0.5, 0, -0.5), (-0.5, -0.5, 0.5, 0.5, 0, 0, -0.5)])
        assert np.allclose(c.get_center(), (-0.5, 0, 0)) and provider.asked == [request]


def test_a_with_block_re_entered_on_the_same_container_stays_open_until_the_outer_one_ends(layouts) -> None:
    a, b = rect(2, 1), rect(1, 1)
    row = Flex(a, b, gap=0.5)
    with row:
        with row:
            pass
        _raises_here(lambda: a.get_center())
    assert np.allclose(a.get_center(), (-0.75, 0, 0))


@pytest.mark.parametrize("provider", [None, RecordedLayout()], ids=["no provider", "no ink recorded"])
@pytest.mark.parametrize("make", [lambda: MathTex("a+b", key="eq"), lambda: Text("ab", key="eq")],
                         ids=["MathTex", "Text"])
def test_a_typeset_item_read_while_its_container_is_open_raises_before_its_ink_is_asked(provider, make) -> None:
    previous = set_measure_provider(provider)
    try:
        eq = make()
        with Flex(key="row") as row:
            row.add(eq, rect(1, 1))
            assert "'eq'" in _raises_here(lambda: eq.get_center())
            _raises_here(lambda: eq.width)
    finally:
        set_measure_provider(previous)


def test_a_container_built_without_with_is_finished_when_the_call_returns(layouts) -> None:
    a, b = rect(2, 1), rect(1, 1)
    row = Flex(a, b, gap=0.5)
    assert np.allclose(a.get_center(), (-0.75, 0, 0)) and np.allclose(row.get_center(), ORIGIN)


# -- the control -------------------------------------------------------------------------

def test_the_request_describes_the_tree_in_units(layouts) -> None:
    a, b = rect(2, 1), rect(1, 1)
    a.shift(3 * RIGHT)  # a path's box is the bounds of its control points: the same box
    with Flex(gap=0.5) as row:
        row.add(a, b)
    expected = LayoutRequest((ROW.nodes[0], LayoutNode(0, box=(2.0, 1.0, -2.0, 0.5)), ROW.nodes[2]))
    assert layout_request(row) == expected and hash(layout_request(row)) == hash(expected)


def test_a_finished_read_returns_the_recorded_numbers_through_the_shifted_container(layouts) -> None:
    a, b = rect(2, 1, "a"), rect(1, 1, "b")
    with Flex(gap=0.5) as row:
        row.add(a, b)
    row.shift(2 * RIGHT + UP)
    assert np.allclose(a.get_center(), (1.25, 1, 0))
    assert np.allclose(b.get_right(), (3.75, 1, 0))
    assert np.allclose(row.get_corner(DOWN + RIGHT), (3.75, 0.5, 0))
    assert row[0] is a and row[1] is b and len(row) == 2  # a container's parts are its items
    row.scale(2)  # about its centre, through the layout
    assert np.allclose(a.get_center(), (0.5, 1, 0)) and a.width == pytest.approx(4)


def test_a_path_items_shift_offsets_it_from_its_slot_and_leaves_its_box(layouts) -> None:
    row = Flex(rect(2, 1), rect(1, 1), gap=0.5)
    before = layout_request(row)
    row[1].shift(0.5 * UP + RIGHT)  # drawn at its slot plus the shift
    assert layout_request(row) == before == ROW
    assert np.allclose(row[1].get_center(), (2.25, 0.5, 0)) and np.allclose(row[0].get_center(), (-0.75, 0, 0))
    assert layouts.asked == [ROW]


def test_next_to_an_item_after_the_container_moves(layouts) -> None:
    row = Flex(rect(2, 1), rect(1, 1), gap=0.5)
    row.shift(2 * RIGHT)
    label = rect(0.5, 0.5).next_to(row[1], DOWN)
    assert np.allclose(label.get_center(), (3.25, -0.25 - 0.5 - 0.25, 0))


GRID = LayoutRequest((
    LayoutNode(None, container=GridLayout(columns=2, column_gap=0.5)),
    LayoutNode(0, container=FlexLayout(direction="column")),
    LayoutNode(1, box=(1.0, 1.0, 0.5, 0.5)),
    LayoutNode(1, box=(1.0, 1.0, 0.5, 0.5)),
    LayoutNode(0, box=(1.0, 1.0, 0.5, 0.5)),
))
GRID_BOXES = [(-1.25, -1.0, 1.25, 1.0, 0.0, 0.0, -1.0),
              (-1.25, -1.0, -0.25, 1.0, -0.75, 0.0, -1.0),  # the column, in the grid's coordinates
              (-0.5, 0.0, 0.5, 1.0, 0.0, 0.5, 0.0),  # its items, in the column's
              (-0.5, -1.0, 0.5, 0.0, 0.0, -0.5, -1.0),
              (0.25, -1.0, 1.25, 0.0, 0.75, -0.5, -1.0)]


def test_a_nested_item_reads_through_its_container_and_the_root() -> None:
    a, b, c = rect(1, 1), rect(1, 1), rect(1, 1)
    with using_measure_provider(RecordedLayout({GRID: GRID_BOXES})) as p:
        with Grid(columns=2, column_gap=0.5) as grid:
            column = Flex(a, b, direction="column")
            grid.add(column, c)
        assert np.allclose(b.get_center(), (-0.75, -0.5, 0))
        column.shift(UP)  # the column's own transform, under its slot
        grid.shift(RIGHT)
        assert np.allclose(b.get_center(), (0.25, 0.5, 0)) and np.allclose(a.get_top(), (0.25, 2, 0))
        assert np.allclose(column.get_center(), (0.25, 1, 0)) and column.height == pytest.approx(2)
        assert np.allclose(c.get_center(), (1.75, -0.5, 0))
        assert np.allclose(grid.get_center(), RIGHT) and grid.width == pytest.approx(2.5)
        assert p.asked == [GRID]  # one layout of the whole tree, asked once


def test_a_typeset_item_is_typeset_by_the_provider() -> None:
    eq, r = MathTex("a+b", key="eq"), rect(1, 1)
    em = eq.node.style.font_size
    provider = RecordedLayout(ink_default=(0.0, -0.25, 2.0, 0.75))  # in em, about the baseline's left end
    with using_measure_provider(provider):
        row = Flex(eq, r)
        request = layout_request(row)
        leaf = request.nodes[1]
        assert leaf.typeset == eq._request() and leaf.em == em and leaf.box is None
        eq._request = lambda: TypesetRequest("math", "asked of the handle")  # the handle's own request
        assert layout_request(row).nodes[1].typeset == TypesetRequest("math", "asked of the handle")
        del eq._request
        # Top-aligned in a row 1 high: the equation's box is em high, its baseline 0.75 em below its top.
        w = 2 * em
        x0 = -(w + 1) / 2
        provider.record(request, [(x0, -0.5, -x0, 0.5, 0.0, 0.0, -0.5),
                                  (x0, 0.5 - em, x0 + w, 0.5, x0, 0.5 - 0.75 * em, 0.5 - 0.75 * em),
                                  (-x0 - 1, -0.5, -x0, 0.5, -x0 - 0.5, 0.0, -0.5)])
        assert np.allclose(eq.get_left(), (x0, 0.5 - 0.5 * em, 0)) and eq.width == pytest.approx(w)
        assert np.allclose(r.get_center(), (-x0 - 0.5, 0, 0))
        eq.shift(UP)  # an authored offset from its slot: the same layout
        assert np.allclose(eq.get_left(), (x0, 1.5 - 0.5 * em, 0))
        assert len(provider.asked) == 1


def test_a_wrapped_core_text_is_described_from_its_node() -> None:
    """With no typeset handle standing for it, a text leaf's request is its node's: the
    container and its other items read."""
    from palladion.core import Text as CoreText
    from palladion.core.nodes import TextStyle

    r = rect(1, 1)
    row = Flex(Mobject(CoreText("x", style=TextStyle(font_size=0.5), key="t")), r)
    request = layout_request(row)
    assert request.nodes[1] == LayoutNode(0, typeset=TypesetRequest("text", "x"), em=0.5)
    provider = RecordedLayout({request: [(-1, -0.5, 1, 0.5, 0, 0, -0.5), (-1, -0.5, 0, 0.5, -1, -0.25, -0.25),
                                         (0, -0.5, 1, 0.5, 0.5, 0, -0.5)]})
    with using_measure_provider(provider):
        assert row.width == pytest.approx(2) and np.allclose(r.get_center(), (0.5, 0, 0))


def test_the_layout_is_asked_once_per_state_of_the_tree(layouts) -> None:
    a, b, c = rect(2, 1), rect(1, 1), rect(1, 1)
    row = Flex(a, b, gap=0.5)
    a.get_center(), b.get_center(), row.width, a.get_left()
    assert layouts.asked == [ROW]
    stretched = LayoutRequest((ROW.nodes[0], LayoutNode(0, box=(4.0, 1.0, 2.0, 0.5)), ROW.nodes[2]))
    layouts.record(stretched, [(-2.75, -0.5, 2.75, 0.5, 0, 0, -0.5), *[(0,) * 7] * 2])
    a.stretch(2, 0)  # an item's geometry edited: its box changes
    assert row.width == pytest.approx(5.5) and layouts.asked == [ROW, stretched]
    grown = LayoutRequest(stretched.nodes + (LayoutNode(0, box=(1.0, 1.0, 0.5, 0.5)),))
    layouts.record(grown, [(-3.5, -0.5, 3.5, 0.5, 0.0, 0.0, -0.5), *[(0,) * 7] * 3])
    row.add(c)  # a member added: another tree
    assert row.width == pytest.approx(7) and layouts.asked == [ROW, stretched, grown]
    row.width, a.get_center()
    assert len(layouts.asked) == 3


# -- what has no answer is refused --------------------------------------------------------

def test_an_item_the_request_cannot_describe_is_refused_naming_it(layouts) -> None:
    from palladion.core import Flex as CoreFlex
    from palladion.core import Group as CoreGroup
    from palladion.core import Surface

    a = rect(1, 1)
    Flex(InWorld(rect(1, 1), key="card"), a, key="row")  # a group node: one box over its subtree
    (card,) = [n for n in layout_request(Flex(InWorld(rect(1, 1)), key="r2")).nodes if n.group is not None]
    assert card.group.extent() == (1.0, 1.0, 0.5, 0.5)
    row = Flex(Mobject(CoreGroup(CoreFlex(key="f"), key="g")), rect(1, 1), key="row")
    with pytest.raises(TypeError, match=r"Group 'g', an item of Flex 'row'.*'f'.*a container"):
        row.get_center()
    row = Flex(Mobject(Surface(positions=np.zeros((3, 3)), indices=np.array([[0, 1, 2]]), key="s")), rect(1, 1),
               key="row")
    with pytest.raises(TypeError, match=r"Surface 's', an item of Flex 'row'.*not one the layout can measure"):
        row.get_center()


def test_a_container_whose_gap_is_an_expression_is_refused_naming_the_live_read(layouts) -> None:
    a = rect(1, 1)
    Flex(a, gap=0.25 * X.time(), key="row")
    with pytest.raises(TypeError, match=r"Flex 'row'.*gap.*\.live"):
        a.get_center()
    g = Grid(rect(1, 1), columns=1, row_gap=X.time(), key="g")
    with pytest.raises(TypeError, match=r"Grid 'g'.*row_gap.*\.live"):
        g.width


def test_a_read_with_no_provider_says_what_to_set() -> None:
    previous = set_measure_provider(None)
    try:
        a = rect(1, 1)
        Flex(a)
        with pytest.raises(TypeError, match="set_measure_provider.*layout_boxes"):
            a.get_center()
    finally:
        set_measure_provider(previous)


def test_a_provider_without_the_layout_question_is_named() -> None:
    a = rect(1, 1)
    with using_measure_provider(RecordedBoxes(default=(0, 0, 1, 1))):
        Flex(a)
        with pytest.raises(TypeError, match="RecordedBoxes.*layout_boxes"):
            a.get_center()


def test_a_layout_that_was_not_recorded_raises_naming_it(layouts) -> None:
    a = rect(3, 1)
    Flex(a, gap=0.5, key="row")
    with pytest.raises(KeyError, match=r"no recorded layout.*flex.*gap 0\.5.*box 3x1"):
        a.get_center()


def test_an_answer_of_the_wrong_length_is_refused(layouts) -> None:
    a = rect(1, 1)
    row = Flex(a)
    layouts.record(layout_request(row), [(0,) * 7])
    with pytest.raises(ValueError, match="2 nodes.*1 box"):
        a.get_center()


def test_base_slots_respect_an_open_sibling_and_out_of_flow_ancestor(layouts):
    inner = Flex(rect(1, 1, "a"), key="letters")
    with Flex(key="aside") as sibling:
        row = Flex(inner, sibling, key="row")
        _raises_here(lambda: inner.base_slots())
    row.layout(inner, in_flow=False)
    with pytest.raises(TypeError, match="out of the flow"):
        inner.base_slots()
    assert not layouts.asked


def test_base_slots_are_not_a_live_or_captured_read_even_if_membership_changes(layouts):
    from palladion.mobject import at_start

    a, b = rect(2, 1, "a"), rect(1, 1, "b")
    row = Flex(a, b, gap=.5, key="row")
    views = row.live, at_start(row)
    row.remove(a)
    for view in views:
        with pytest.raises(TypeError, match=r"original.*base_slots"):
            view.base_slots()
    assert not layouts.asked
    row.add_to_back(a)
    assert [item for item, box in row.base_slots()] == [a, b]
