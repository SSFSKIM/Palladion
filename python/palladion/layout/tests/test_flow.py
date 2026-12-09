"""Before the timeline, a container's family methods edit its flow (C3 V8, M2): the
items' order is the node order the package carries, whatever method made it."""

from __future__ import annotations

import random

import numpy as np
import pytest

from palladion import timeline as TL
from palladion.layout import Flex
from palladion.layout.measure import RecordedLayout, layout_request
from palladion.mobject import using_measure_provider

from .test_vocabulary import rect
from .wire import Package


_SCENES: dict = {}


def order(row) -> list[str]:
    """The keys of the row's children in the package, in node order (one scene per row)."""
    s = _SCENES.get(id(row))
    if s is None:
        s = _SCENES[id(row)] = TL.Scene(fps=30)
        s.add(row)
    return Package(s.to_wire()).children(row.node.key)


def keyed(*keys):
    return [rect(key=k) for k in keys]


def test_add_insert_remove_and_add_to_back_edit_the_flow() -> None:
    a, b, c, d = keyed("a", "b", "c", "d")
    row = Flex(a, b, key="row")
    row.add(c)
    row.insert(1, d)
    assert order(row) == ["a", "d", "b", "c"]
    row.remove(b)
    row.add_to_back(c)
    assert order(row) == ["c", "a", "d"] and row.submobjects == [c, a, d]


def test_invert_and_sort_edit_the_flow() -> None:
    a, b, c = keyed("a", "b", "c")
    row = Flex(a, b, c, key="row")
    row.invert()
    assert order(row) == ["c", "b", "a"]
    rank = {"a": 2, "b": 0, "c": 1}
    row.sort(submob_func=lambda m: rank[m.node.key])
    assert order(row) == ["b", "c", "a"]


def test_sort_by_position_reads_the_base_layout() -> None:
    """Manim's default key is each item's x; here it is read from the finished layout, on
    base values, once, when `sort` runs."""
    a, b = rect(2, 1, "a"), rect(1, 1, "b")
    row = Flex(a, b, gap=0.5, key="row")
    provider = RecordedLayout({layout_request(row): [(-1.75, -0.5, 1.75, 0.5, 0, 0, -0.5),
                                                     (-1.75, -0.5, 0.25, 0.5, -0.75, 0, -0.5),
                                                     (0.75, -0.5, 1.75, 0.5, 1.25, 0, -0.5)]})
    with using_measure_provider(provider):
        row.sort(point_to_num_func=lambda p: -p[0])  # right to left
    assert order(row) == ["b", "a"]


def test_shuffle_takes_a_seed_and_gives_the_same_order_in_every_build() -> None:
    items = keyed(*"abcdefgh")
    row = Flex(*items, key="row")
    row.shuffle()
    expected = list("abcdefgh")
    random.Random(0).shuffle(expected)
    assert order(row) == expected != list("abcdefgh")
    again = Flex(*keyed(*"abcdefgh"), key="row")
    again.shuffle(seed=0)
    assert order(again) == expected
    other = Flex(*keyed(*"abcdefgh"), key="row")
    other.shuffle(seed=7)
    assert order(other) != expected
    with pytest.raises(TypeError, match="seed is a whole number"):
        other.shuffle(seed=0.5)


def test_reorder_names_every_item_of_the_flow_once() -> None:
    a, b, c, d = keyed("a", "b", "c", "d")
    row = Flex(a, b, c, d, key="row")
    row.layout(b, in_flow=False)  # out of the flow: it keeps its place among the members
    assert row.reorder(d, a, c) is row
    assert order(row) == ["d", "b", "a", "c"]


@pytest.mark.parametrize("names, message", [
    (lambda a, b, c, x: (a, c), r"names 2 item\(s\) of a flow of 3.*'a', .*'b', .*'c'"),
    (lambda a, b, c, x: (a, b, c, a), r"names 4 item\(s\) of a flow of 3"),
    (lambda a, b, c, x: (a, b, x), r"'x'.* is not an item of Flex 'row'"),
])
def test_a_reorder_that_is_not_the_flow_is_refused_and_changes_nothing(names, message) -> None:
    a, b, c, x = keyed("a", "b", "c", "x")
    row = Flex(a, b, c, key="row")
    with pytest.raises(ValueError, match=message):
        row.reorder(*names(a, b, c, x))
    assert row.submobjects == [a, b, c]


def test_a_reorder_naming_an_item_out_of_the_flow_says_so() -> None:
    a, b = keyed("a", "b")
    row = Flex(a, b, key="row")
    row.layout(b, in_flow=False)
    with pytest.raises(ValueError, match="out of the flow of Flex 'row'"):
        row.reorder(b, a)


def test_a_flow_edit_after_the_timeline_names_the_animate_form() -> None:
    from palladion.ir.diagnostics import DiagnosticError

    a, b = keyed("a", "b")
    row = Flex(a, b)
    s = TL.Scene(fps=30)
    s.add(row)
    s.timeline = TL.Sequential(row.animate.shift((1, 0, 0)))
    for edit in (lambda: row.reorder(b, a), lambda: row.shuffle()):
        with pytest.raises(DiagnosticError) as e:
            edit()
        assert e.value.code == "BASE_EDIT_AFTER_TIMELINE"
    assert np.all([m is n for m, n in zip(row.submobjects, (a, b), strict=True)])
