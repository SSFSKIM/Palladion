"""A collection that is one object (a table, a matrix, a brace label: its class sets
`ONE_OBJECT`) is refused as a container's item while it has no node of its own (C3 AD11:
what is meant as one item has a node of its own); a plain collection is a list of items."""

from __future__ import annotations

import pytest

from palladion.layout import Flex, Grid
from palladion.mobject.collection import VGroup

from .test_vocabulary import rect


class Table(VGroup):  # stands for V6's MobjectTable, Matrix and BraceLabel
    ONE_OBJECT = True


class Matrix(VGroup):
    ONE_OBJECT = True


class BraceLabel(VGroup):
    ONE_OBJECT = True


@pytest.mark.parametrize("kind", [Table, Matrix, BraceLabel])
def test_a_one_object_collection_is_refused_by_every_join(kind) -> None:
    obj = kind(rect(), rect())
    with pytest.raises(TypeError, match=f"{kind.__name__}\\(.*\\) is one object made of pieces.*no node of its own.*"
                                        "next_to"):
        Flex(obj, key="row")
    row = Flex(rect(), key="row")
    for join in (lambda: row.add(obj), lambda: row.add_to_back(obj), lambda: row.insert(0, obj)):
        with pytest.raises(TypeError, match="is one object made of pieces"):
            join()
    assert len(row.submobjects) == 1  # nothing changed
    with pytest.raises(TypeError, match=r"Table\(.*\), inside VGroup"):
        Grid(VGroup(rect(), Table(rect(), rect())), columns=2)


def test_a_one_object_collection_joined_on_animate_is_refused_where_it_is_written() -> None:
    row = Flex(rect(), key="row")
    with pytest.raises(TypeError, match="is one object made of pieces"):
        row.animate.add(Table(rect(), rect()))


def test_a_plain_collection_gives_its_members_as_items() -> None:
    a, b = rect(), rect()
    row = Flex(VGroup(a, b), key="row")
    assert a.node.parent is row.node and b.node.parent is row.node
