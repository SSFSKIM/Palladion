"""A number that follows a value and does not say how far it goes (`value_range`) is no layout item:
its ink changes with the value, and the build's layout stage would measure it as one box over every
character it can show. A static read of its layout tree and the hand-over refuse it, directly or
inside a group item, naming the remedy; a following number outside a layout, out of the flow, or a
number of one value in the flow is not refused. One that says its range has a room
(`layout/tests/test_changing_items.py`)."""

from __future__ import annotations

import pytest

from palladion import expr
from palladion import timeline as TL
from palladion.geometry import Square
from palladion.layout import Flex
from palladion.mobject import VGroup
from palladion.table import MobjectTable
from palladion.tex import DecimalNumber
from palladion.theme import RIGHT

REFUSED = r"follows a value.*Flex '\w+'.*value_range=.*next_to.*in_flow=False"


class Answering:
    """Answers every layout with unit boxes, counting the layouts asked."""

    def __init__(self, fake):
        self.fake, self.asked = fake, 0

    def ink_box(self, request):
        return self.fake.ink_box(request)

    def structure(self, request):
        return self.fake.structure(request)

    def layout_boxes(self, request):
        self.asked += 1
        return [(0.0, 0.0, 1.0, 1.0, 0.0, 0.0, 0.0)] * len(request.nodes)


@pytest.fixture
def layouts(fake):
    from palladion.mobject import using_measure_provider

    with using_measure_provider(Answering(fake)) as p:
        yield p


def handed_over(*handles) -> TL.Scene:
    s = TL.Scene(fps=30)
    s.add(*handles)
    s.to_wire()
    return s


def test_a_static_read_of_a_tree_holding_a_following_number_is_refused(layouts) -> None:
    n, sq = DecimalNumber(expr.time()), Square(side_length=1)
    row = Flex(n, sq, key="row")
    with pytest.raises(NotImplementedError, match=REFUSED):
        row.width
    with pytest.raises(NotImplementedError, match=r"Flex 'row'"):
        sq.get_x()
    col = Flex(VGroup(DecimalNumber(expr.time()), Square(side_length=.5)), direction="column", key="col")
    with pytest.raises(NotImplementedError, match=REFUSED):  # a group is one item over the number
        col.height
    table = MobjectTable([[DecimalNumber(expr.time())]])
    beside = Flex(table, Square(side_length=1), key="beside")  # one object: one Group item over the number
    with pytest.raises(NotImplementedError, match=r"follows a value.*Flex 'beside'.*next_to"):
        beside.width
    assert layouts.asked == 0  # refused before the provider is asked


def test_the_hand_over_refuses_it_with_no_read(layouts) -> None:
    with pytest.raises(NotImplementedError, match=REFUSED):
        handed_over(Flex(DecimalNumber(expr.time()), Square(side_length=1), key="row"))
    with pytest.raises(NotImplementedError, match=REFUSED):
        handed_over(Flex(MobjectTable([[DecimalNumber(expr.time())]]), Square(side_length=1), key="row"))
    inner = Flex(DecimalNumber(expr.time()), key="inner")
    with pytest.raises(NotImplementedError, match=r"Flex 'inner'"):
        handed_over(Flex(inner, Square(side_length=1), key="outer"))


def test_a_following_number_outside_a_layout_or_out_of_its_flow_is_not_refused(layouts) -> None:
    n = DecimalNumber(expr.time())
    handed_over(VGroup(n, Square(side_length=1)))
    m, sq = DecimalNumber(expr.time()), Square(side_length=1)
    row = Flex(m, sq, key="row")
    row.layout(m, in_flow=False)
    row.width, sq.get_x()
    handed_over(row)
    table = MobjectTable([[DecimalNumber(expr.time())]])
    row = Flex(table, Square(side_length=1), key="row")
    row.layout(table, in_flow=False)
    row.width
    handed_over(row)


def test_a_number_of_one_value_is_an_item(layouts) -> None:
    n = DecimalNumber(3.25)
    row = Flex(n, Square(side_length=1), key="row")
    row.width
    handed_over(row)


def test_the_remedy_places_it_by_the_container(layouts) -> None:
    n, sq = DecimalNumber(expr.time()), Square(side_length=1)
    row = Flex(sq, key="row")
    n.next_to(row, RIGHT)
    row.width
    handed_over(row, n)


@pytest.mark.parametrize("kind", ["direct", "table", "added"])
def test_a_pose_cannot_put_a_following_number_into_the_flow(layouts, kind):
    n = DecimalNumber(expr.time())
    item = MobjectTable([[n]]) if kind == "table" else n
    row = Flex(Square(side_length=1), key="row")
    scene = TL.Scene(fps=30)
    if kind != "added":
        row.add(item).layout(item, in_flow=False)
    scene.add(row)
    scene.timeline = TL.Sequential(row.animate.add(item) if kind == "added" else row.animate.layout(item, in_flow=True))
    with pytest.raises(NotImplementedError, match=REFUSED):
        scene.to_wire()


def labelled_table():
    """A table whose one cell is an equation holding a following number below it: the
    stage measures the table, a group item, over its whole subtree, equations included."""
    from palladion.tex import MathTex

    eq = MathTex("x")
    eq.add(DecimalNumber(expr.time()))
    return MobjectTable([[eq]])


def test_a_following_number_below_an_equation_in_a_group_item_is_refused(layouts) -> None:
    row = Flex(labelled_table(), Square(side_length=1), key="row")
    with pytest.raises(NotImplementedError, match=REFUSED):
        row.width
    with pytest.raises(NotImplementedError, match=REFUSED):
        handed_over(Flex(labelled_table(), Square(side_length=1), key="row"))
    table = labelled_table()
    row = Flex(table, Square(side_length=1), key="row")
    row.layout(table, in_flow=False)
    row.width
    handed_over(row)


@pytest.mark.parametrize("kind", ["added", "in_flow"])
def test_a_pose_cannot_put_such_a_group_into_the_flow(layouts, kind):
    table = labelled_table()
    row = Flex(Square(side_length=1), key="row")
    scene = TL.Scene(fps=30)
    if kind == "in_flow":
        row.add(table).layout(table, in_flow=False)
    scene.add(row)
    scene.timeline = TL.Sequential(row.animate.add(table) if kind == "added" else row.animate.layout(table, in_flow=True))
    with pytest.raises(NotImplementedError, match=REFUSED):
        scene.to_wire()


def test_the_stated_remedy_builds(layouts) -> None:
    """The refusal names `DecimalNumber(3.25)`, a number of one value; it is an item."""
    row = Flex(DecimalNumber(expr.time()), Square(side_length=1), key="row")
    with pytest.raises(NotImplementedError, match=r"DecimalNumber\(3\.25\)") as e:
        row.width
    assert "get_value" not in str(e.value)
    handed_over(Flex(DecimalNumber(3.25), Square(side_length=1), key="row"))
