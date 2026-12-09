"""The read control with the new members (C3 AD3; V8 M2): a finished container's read
asks the layout with every member that changes a box, asks again when one changes, and
refuses what has no one answer (an expression, an item out of the flow)."""

from __future__ import annotations

import numpy as np
import pytest

from palladion import expr as X
from palladion.core import GridTrack
from palladion.layout import Flex, Grid
from palladion.layout.measure import (FlexLayout, GridLayout, ItemLayout, LayoutNode, LayoutRequest, RecordedLayout,
                                      layout_request)
from palladion.mobject import using_measure_provider
from palladion.theme.constants import RIGHT

from .test_vocabulary import rect

SQUARE = (1.0, 1.0, 0.5, 0.5)


def boxes(n: int, *, at=None):
    """`n` boxes, the root's first; `at` gives (index, centre x) of items read."""
    out = [(-2.0, -0.5, 2.0, 0.5, 0.0, 0.0, -0.5)] + [(0.0, -0.5, 1.0, 0.5, 0.5, 0.0, -0.5)] * (n - 1)
    for i, x in at or ():
        out[i] = (x - 0.5, -0.5, x + 0.5, 0.5, x, 0.0, -0.5)
    return out


def test_the_request_carries_the_containers_and_the_items_members() -> None:
    a, b, c = rect(key="a"), rect(key="b"), rect(key="c")
    inner = Flex(c, direction="column", width=2.0, height=1.5, key="inner")
    grid = Grid(a, b, inner, columns=("auto", "1fr"), rows=(2,), areas=["x y"], width=7.0, padding=0.3,
                align="baseline", justify="center")
    grid.layout(a, area="x", align="center", width=3.0).layout(b, grow=2, shrink=1, basis=0.5, column=1, row=0,
                                                               column_span=2, justify="end")
    grid.layout(inner, row_span=2)
    assert layout_request(grid) == LayoutRequest((
        LayoutNode(None, container=GridLayout(
            columns=2, rows=1, width=7.0, padding=0.3, column_tracks=(GridTrack("auto"), GridTrack("fraction", 1.0)),
            row_tracks=(GridTrack("fixed", 2.0),), areas=("x y",), align="baseline", justify_items="center")),
        LayoutNode(0, box=SQUARE, item=ItemLayout(area="x", align_self="center", width=3.0)),
        # a grid does not read an item's grow, shrink or basis
        LayoutNode(0, box=SQUARE, item=ItemLayout(column=1, column_span=2, justify_self="end")),
        LayoutNode(0, container=FlexLayout(direction="column", width=2.0, height=1.5), item=ItemLayout(row_span=2)),
        LayoutNode(3, box=SQUARE),
    ))


def test_an_item_out_of_the_flow_is_not_asked_for_and_its_read_is_refused() -> None:
    a, b, c = rect(key="a"), rect(key="b"), rect(key="c")
    inner = Flex(c, key="inner")
    row = Flex(a, b, inner, key="row")
    row.layout(b, in_flow=False).layout(inner, in_flow=False)
    request = layout_request(row)
    assert request == LayoutRequest((LayoutNode(None, container=FlexLayout()), LayoutNode(0, box=SQUARE)))
    with using_measure_provider(RecordedLayout({request: boxes(2, at=[(1, 0.0)])})):
        assert np.allclose(a.get_center(), 0) and row.width == pytest.approx(4)
        with pytest.raises(TypeError, match=r"VMobject 'b' is out of the flow of Flex 'row'.*no slot.*in_flow=True"
                                            r".*\.live"):
            b.get_center()
        with pytest.raises(TypeError, match=r"Flex 'inner' is out of the flow of Flex 'row', and VMobject 'c' is "
                                            r"inside it"):
            c.get_center()
        with pytest.raises(TypeError, match="Flex 'inner' is out of the flow"):
            inner.width


def test_a_read_after_layout_or_a_flow_edit_asks_a_new_question() -> None:
    """The per-state cache answers the tree it was asked for, never a stale one (the items
    differ in width, so the order shows in the request)."""
    a, b, c = rect(1, 1, key="a"), rect(2, 1, key="b"), rect(3, 1, key="c")
    row = Flex(a, b, c, key="row")
    provider = RecordedLayout()
    asked = []

    def read(*, expect_x: float):
        request = layout_request(row)
        if request not in provider.layouts:
            i = 1 + [m for m in row.submobjects if m.node.layout_item is None
                     or m.node.layout_item.get("in_flow", True)].index(a)
            provider.record(request, boxes(len(request.nodes), at=[(i, expect_x)]))
        asked.append(request)
        assert a.get_center()[0] == pytest.approx(expect_x)

    with using_measure_provider(provider):
        read(expect_x=-1.0)
        row.layout(gap=0.5)  # a container member
        read(expect_x=-1.5)
        row.layout(width=6.0)
        read(expect_x=-2.5)
        row.layout(b, grow=1)  # an item member
        read(expect_x=-3.0)
        row.reorder(c, b, a)  # a flow edit
        read(expect_x=2.5)
        row.layout(c, in_flow=False)  # out of the flow
        read(expect_x=2.0)
        row.remove(b)
        read(expect_x=1.0)
        a.get_center(), row.width  # nothing changed: no new question
    assert provider.asked == asked and len(set(asked)) == len(asked) == 7


@pytest.mark.parametrize("edit, name", [
    (lambda row, a: row.layout(width=X.time()), "its width"),
    (lambda row, a: row.layout(height=2 + X.time()), "its height"),
    (lambda row, a: row.layout(a, basis=X.time()), "its item member basis"),
    (lambda row, a: row.layout(a, width=X.time()), "its item member width"),
])
def test_a_member_that_is_an_expression_is_refused_naming_the_live_read(edit, name) -> None:
    a = rect(key="a")
    row = Flex(a, key="row")
    edit(row, a)
    with using_measure_provider(RecordedLayout()), pytest.raises(TypeError, match=rf"{name} is an expression.*\.live"):
        a.get_center()


def test_a_grids_padding_that_is_an_expression_is_refused() -> None:
    g = Grid(rect(), columns=1, padding=X.time(), key="g")
    with using_measure_provider(RecordedLayout()), pytest.raises(TypeError, match=r"Grid 'g'.*padding.*\.live"):
        g.width


def test_a_read_after_a_shifted_item_still_maps_through_its_slot() -> None:
    a = rect(key="a")
    row = Flex(a, width=4.0, key="row")
    with using_measure_provider(RecordedLayout({layout_request(row): boxes(2, at=[(1, -1.5)])})):
        a.shift(RIGHT)
        assert a.get_center()[0] == pytest.approx(-0.5)


def test_an_item_out_of_the_flow_is_refused_before_anything_is_asked() -> None:
    """With no provider, and beside an item the request cannot describe, the refusal is
    still that the item is out of the flow."""
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Mobject, set_measure_provider

    a = rect(key="a")
    row = Flex(Mobject(CoreGroup(key="g")), a, key="row")
    row.layout(a, in_flow=False)
    previous = set_measure_provider(None)
    try:
        with pytest.raises(TypeError, match="'a' is out of the flow of Flex 'row'"):
            a.get_center()
    finally:
        set_measure_provider(previous)


def test_a_typeset_item_out_of_the_flow_is_refused_before_its_ink_is_asked() -> None:
    from palladion.text import Text

    t = Text("x", key="t")
    row = Flex(rect(), t, key="row")
    row.layout(t, in_flow=False)
    with using_measure_provider(RecordedLayout()) as p, pytest.raises(TypeError, match="'t' is out of the flow"):
        t.get_center()
    assert p.asked == []


def test_the_containers_own_extent_is_read_with_a_child_out_of_the_flow() -> None:
    a, b = rect(key="a"), rect(key="b")
    row = Flex(a, b, key="row")
    row.layout(b, in_flow=False)
    with using_measure_provider(RecordedLayout({layout_request(row): boxes(2)})):
        assert row.width == pytest.approx(4)


def test_the_request_carries_an_items_measured_linear_part_and_no_translation() -> None:
    a, b = rect(key="a"), rect(key="b")
    row = Flex(a, b, key="row")
    plain = layout_request(row)
    assert all(n.linear is None for n in plain.nodes)
    b.node.translation = (3.0, 1.0, 0.0)  # a shift offsets from the slot: it takes no room
    assert layout_request(row) == plain
    b.node.scale = (2.0, 2.0, 2.0)
    scaled = layout_request(row)
    assert scaled != plain
    assert scaled.nodes[2].linear == ((2.0, 0.0, 0.0), (0.0, 2.0, 0.0), (0.0, 0.0, 2.0))
    b.node.scale = (1.0, 1.0, X.time() + 1)  # a scale that varies is not measured
    assert layout_request(row) == plain


def test_a_grid_without_an_alignment_states_stretch_and_reads_no_flex_member() -> None:
    a = rect(key="a")
    grid = Grid(a, columns=1, key="g")
    grid.layout(a, basis=X.time(), grow=2)  # a grid does not read them, so nothing varies
    request = layout_request(grid)
    assert (request.nodes[0].container.align, request.nodes[0].container.justify_items) == ("stretch", "stretch")
    assert request.nodes[1].item is None
    assert layout_request(Grid(rect(), columns=1, align="start")).nodes[0].container.align == "start"


def test_a_scaled_nested_containers_extent_is_its_solved_box_once() -> None:
    """The stage lays a nested container out under its constant scale, so its box is
    already scaled: its read does not scale it again."""
    c = rect(key="c")
    inner = Flex(c, width=2.0, key="inner")
    inner.node.scale = (2.0, 2.0, 2.0)
    outer = Flex(inner, key="outer")
    request = layout_request(outer)
    solved = [(-2.0, -1.0, 2.0, 1.0, 0.0, 0.0, -1.0), (-2.0, -1.0, 2.0, 1.0, 0.0, 0.0, -1.0),
              (-1.0, -0.5, 0.0, 0.5, -0.5, 0.0, -0.5)]
    with using_measure_provider(RecordedLayout({request: solved})):
        assert inner.width == pytest.approx(4.0) and inner.height == pytest.approx(2.0)
