"""A collection that is one object (a table, a matrix, a brace label: its class sets
`ONE_OBJECT`) given to a `Flex` or `Grid` is laid out as one item (C3 AD11): the container
makes a grouping owner over it, whose plain `Group` node the build lays out as one item
over its subtree, while the author's view stays the object's. A plain collection is still
a list of items."""

from __future__ import annotations

import pickle

import numpy as np
import pytest

from palladion import timeline as TL
from palladion.core.nodes import ITEM_ALIGN
from palladion.ir import schema_fb as fb
from palladion.layout import Flex, Grid
from palladion.layout.measure import RecordedLayout, layout_request
from palladion.mobject import VGroup, using_measure_provider
from palladion.mobject.membership import owner_of, placed_by_layout, to_scene
from palladion.table.table import Table
from palladion.tex.brace_label import BraceLabel
from palladion.tex.matrix import Matrix
from palladion.timeline.tests.wiremodel import Model

from .test_vocabulary import rect
from .wire import Package

P = fb.PropertyId


class Slots(RecordedLayout):
    """Answers any layout: node i's box is [i, i + 1] x [0, 1], its origin at (i, 0)."""

    def layout_boxes(self, request):
        self.asked.append(request)
        return [(i, 0, i + 1, 1, i, 0, 0) for i in range(len(request.nodes))]


@pytest.fixture(autouse=True)
def provider():
    with using_measure_provider(Slots(ink_default=(0.0, -0.25, 1.0, 0.75))) as p:
        yield p


def table(key="t"):
    return Table([["a", "b"], ["c", "d"]], key=key)


def matrix(key="m"):
    return Matrix([[1, 2], [3, 4]], key=key)


def brace_label(key="bl"):
    return BraceLabel(rect(key=f"{key}.under"), "x", key=key)


OBJECTS = {"table": table, "matrix": matrix, "brace label": brace_label}


def container(kind: str, *members):
    return Flex(*members, key="box") if kind == "row" else Grid(*members, columns=2, key="box")


def emitted(*handles, timeline=None) -> tuple[Package, bytes]:
    s = TL.Scene(fps=30)
    s.add(*handles)
    if timeline is not None:
        s.timeline = timeline
    w = s.to_wire()
    return Package(w), w


def pieces(obj) -> list[str]:
    """The keys of the nodes the object stands for, in paint order."""
    return [n.key for n in obj.family_nodes()]


# -- one item: one group node under the container, the object's pieces under it ---------------------

@pytest.mark.parametrize("where", ["row", "grid"])
@pytest.mark.parametrize("make", OBJECTS.values(), ids=OBJECTS.keys())
def test_an_object_is_one_item_whose_group_node_holds_its_pieces(make, where) -> None:
    obj, a = make(), rect(key="a")
    box = container(where, a, obj)
    p, _ = emitted(box)
    k = obj.key
    assert p.children("box") == ["a", k]  # one item: the group node, keyed by the object's key
    assert p.children(k) == pieces(obj) and len(pieces(obj)) > 1
    group = p.comp.Nodes(p.index(k))
    assert group.KindType() == fb.NodeKind.Group and group.TypeName().decode() == type(obj).__name__
    assert not group.PropertiesLength()  # the identity: the group holds no transform
    # the request lays it out as one box over its subtree
    request = layout_request(box)
    assert [n.group is not None for n in request.nodes] == [False, False, True]


@pytest.mark.parametrize("make", OBJECTS.values(), ids=OBJECTS.keys())
def test_the_authors_view_names_the_object_never_the_group(make) -> None:
    obj, a, b = make(), rect(key="a"), rect(key="b")
    row = Flex(a, obj, b, key="row")
    assert row.submobjects == [a, obj, b] and row[1] is obj and len(row) == 3 and list(row) == [a, obj, b]
    family = row.get_family()
    assert any(m is obj for m in family) and all(type(m).__name__ != "_ItemGroup" for m in family)
    piece = next(h for h in obj.get_family() if h.node is not None)
    assert placed_by_layout(obj) and owner_of(owner_of(piece)) is row  # member -> group -> container
    row.remove(obj)
    assert row.submobjects == [a, b] and [n.key for n in row.node.children] == ["a", "b"]
    assert all(n.parent is None for n in obj.family_nodes())  # the group let it go: detached
    assert not placed_by_layout(obj)


def test_a_member_of_the_object_is_read_through_its_group_and_the_containers_slot() -> None:
    t, a = table(), rect(key="a")
    row = Flex(a, t, key="row")
    entry = t.get_entries((1, 1))
    group = owner_of(entry)
    assert owner_of(group) is row and group.RIGID is False
    # the slot of node 2 of the request (the group) is at x = 2: a grouping owner maps nothing
    (pts, _), = to_scene(entry, [(np.zeros((1, 3)), (None, None, None))])
    assert np.allclose(pts, [[2, 0, 0]])
    assert np.allclose(t.get_center(), [2, 0, 0])


# -- outside a container nothing changes --------------------------------------------------------------

@pytest.mark.parametrize("make", OBJECTS.values(), ids=OBJECTS.keys())
def test_outside_a_container_nothing_changes(make) -> None:
    alone = make()
    p_alone, w_alone = emitted(alone)
    left = make()
    row = Flex(rect(key="a"), left, key="row")
    row.remove(left)
    p_left, w_left = emitted(left)
    k = alone.key
    assert k not in p_alone.keys and p_alone.children("") == pieces(alone)  # no node of its own
    assert p_left.keys == p_alone.keys and w_left == w_alone  # having been an item leaves nothing behind


# -- members added and removed later ---------------------------------------------------------------------

def test_a_member_added_to_the_object_later_joins_its_group_and_one_removed_leaves_it() -> None:
    t = table()
    row = Flex(rect(key="a"), t, key="row")
    cell = rect(key="t.highlight")
    t.add_to_back(cell)  # add_highlighted_cell's second step
    assert pieces(t)[0] == "t.highlight" and [n.key for n in row.node.children] == ["a", "t"]
    assert cell.node.parent.key == "t" and cell.node.parent.parent is row.node
    t.remove(cell)
    assert cell.node.parent is None
    late = rect(key="t.late")
    t.add(late)
    p, _ = emitted(row)
    assert p.children("t")[-1] == "t.late" and p.children("row") == ["a", "t"]


def test_a_brace_labels_label_changed_by_its_membership_steps_moves_under_the_group() -> None:
    b = brace_label()
    row = Flex(rect(key="a"), b, key="row")
    old, new = b.label, rect(key="bl.label.2")
    b.add(new)  # change_label's steps after add_as_drawn: the new label in, then the old one out
    b.remove(old)
    assert old.node.parent is None and new.node.parent.key == "bl" and new.node.parent.parent is row.node
    p, _ = emitted(row)
    assert p.children("bl") == ["bl.brace", "bl.label.2"]


@pytest.mark.xfail(strict=True, raises=TypeError,
                   reason="Ask: add_as_drawn (membership.py) refuses a piece whose placing owner is a layout container")
def test_add_highlighted_cell_on_a_table_a_container_holds() -> None:
    t = table()
    row = Flex(rect(key="a"), t, key="row")
    t.add_highlighted_cell((1, 1))
    assert pieces(t)[0] == "t.highlight.1.1" and row.node.children[1].key == "t"


@pytest.mark.xfail(strict=True, raises=TypeError,
                   reason="Ask: add_as_drawn (membership.py) refuses a piece whose placing owner is a layout container")
def test_change_label_on_a_brace_label_a_container_holds() -> None:
    b = brace_label()
    Flex(rect(key="a"), b, key="row")
    b.change_label("y")
    assert b.label.node.parent.key == "bl"


def test_until_then_a_refused_add_as_drawn_changes_nothing() -> None:
    t, b = table(), brace_label()
    row = Flex(t, b, key="row")
    before = [(n.key, [c.key for c in n.children]) for n in row.node.children]
    for edit in (lambda: t.add_highlighted_cell((1, 1)), lambda: b.change_label("y")):
        with pytest.raises(TypeError, match="add_as_drawn"):
            edit()
    assert [(n.key, [c.key for c in n.children]) for n in row.node.children] == before


# -- the object as one item: layout, poses, and the flow's methods -----------------------------------------

def test_layout_and_the_flows_methods_count_the_object_once() -> None:
    t, a, c = table(), rect(key="a"), rect(key="c")
    row = Flex(a, t, c, key="row")
    row.layout(t, grow=1, align="center")
    i = rect(key="i")
    row.insert(1, i)
    assert row.submobjects == [a, i, t, c]
    row.reorder(c, t, i, a)
    assert row.submobjects == [c, t, i, a]
    row.sort(submob_func=lambda m: {id(a): 0, id(i): 1, id(t): 2, id(c): 3}[id(m)])
    assert row.submobjects == [a, i, t, c]
    p, _ = emitted(row)
    assert p.children("row") == ["a", "i", "t", "c"]
    assert p.item("t") == {"grow": 1.0, "align_self": ITEM_ALIGN["center"]}
    assert all(p.item(k) is None for k in p.children("t"))  # the pieces state nothing: they are no items


def test_a_pose_naming_the_object_poses_its_group() -> None:
    t, a = table(), rect(key="a")
    row = Flex(a, t, key="row")
    p, _ = emitted(row, timeline=TL.Sequential(row.animate.layout(t, align="center"),
                                              row.animate.reorder(t, a), row.animate.remove(t)))
    assert [q.sets for q in p.poses()] == [{"t": {"align_self": ITEM_ALIGN["center"]}},
                                           {"t": {"order": 0}, "a": {"order": 1}},
                                           {"t": {"in_flow": False}}]
    assert row.submobjects == [a, t]  # the tree does not change in time


def test_an_object_joined_on_animate_comes_on_at_the_pose_as_one_item() -> None:
    t, a = table(), rect(key="a")
    row = Flex(a, key="row")
    anim = row.animate.add(t)
    assert anim.introduces_at_end() == [(t, None)]
    p, w = emitted(row, timeline=TL.Sequential(TL.Wait(1), anim))
    assert p.children("row") == ["a", "t"] and p.item("t") == {"in_flow": False}
    assert p.poses()[0].sets == {"a": {"order": 0}, "t": {"in_flow": True, "order": 1}}
    model = Model(w)
    for k in ("t", "t.entry.1.1"):
        assert [c.end for c in model.clips(model.node(k), P.Visible)] == [(1.0,)]


# -- one parent ---------------------------------------------------------------------------------------------

def test_an_object_another_container_holds_is_refused_and_nothing_changes() -> None:
    t = table()
    row = Flex(rect(key="a"), t, key="row")
    with pytest.raises(ValueError, match=r"Table 't' is an item of Flex 'row'.*remove it from there first"):
        Flex(t, key="other")
    other = Flex(rect(key="b"), key="other")
    with pytest.raises(ValueError, match="is an item of Flex 'row'"):
        other.add(t)
    assert len(other.submobjects) == 1 and [n.key for n in row.node.children] == ["a", "t"]
    assert row.node.children[1].children[0].parent is row.node.children[1]


def test_the_object_on_a_scene_without_its_container_is_refused_by_the_kernel() -> None:
    t = table()
    Flex(rect(key="a"), t, key="row")
    s = TL.Scene(fps=30)
    with pytest.raises(ValueError, match="is a member of Table 't', which is not added with it"):
        s.add(t)


def test_the_object_beside_its_container_on_the_scene_is_drawn_once_with_it() -> None:
    """As for any owner's member (a plain item included), the kernel draws it with its
    container, once: the wire is the container's alone."""
    alone, _ = emitted(Flex(rect(key="a"), table(), key="row"))
    t = table()
    beside, _ = emitted(Flex(rect(key="a"), t, key="row"), t)
    assert beside.keys == alone.keys and beside.children("") == ["row"]
    assert [beside.comp.Nodes(i).Parent() for i in range(len(beside.keys))] == \
        [alone.comp.Nodes(i).Parent() for i in range(len(alone.keys))]


# -- a plain collection, and an object inside one ---------------------------------------------------------

def test_a_plain_collection_gives_its_members_as_items() -> None:
    a, b = rect(), rect()
    row = Flex(VGroup(a, b), key="row")
    assert a.node.parent is row.node and b.node.parent is row.node


def test_an_object_inside_a_plain_collection_is_refused_naming_the_way_in() -> None:
    t = table()
    with pytest.raises(TypeError, match=r"Table 't', inside VGroup.*one item only when it is given to the container"):
        Grid(VGroup(rect(), t), columns=2)
    group = VGroup(rect())
    row = Flex(group, key="held")
    with pytest.raises(TypeError, match="one item only when it is given to the container"):
        group.add(table("t2"))  # the group is held live: its edit settles the row
    assert len(row.node.children) == 1
    path = rect()
    path.add(table("t3"))
    with pytest.raises(TypeError, match="one item only when it is given to the container"):
        Grid(path, columns=2)


def test_deeply_nested_plain_groups_still_give_their_members() -> None:
    a = rect()
    g = a
    for _ in range(500):
        g = VGroup(g)
    Flex(g, key="deep")
    assert a.node.parent is not None and a.node.parent.TABLE == "FlexContainer"


# -- copies and pickles ---------------------------------------------------------------------------------------

def test_a_copy_of_a_container_holding_an_object_holds_a_copied_object_under_its_own_group() -> None:
    t, a = table(), rect(key="a")
    row = Flex(a, t, key="row")
    new = row.copy()
    c = new[1]
    assert c is not t and type(c) is Table and new.submobjects[0] is not a
    g = owner_of(next(h for h in c.get_family() if h.node is not None))
    assert g is not owner_of(t.get_entries((1, 1))) and owner_of(g) is new and g.node.parent is new.node
    assert [n.type_name for n in new.node.children] == ["VMobject", "Table"]
    c.add_to_back(rect())  # the copy's object settles under the copy's group
    assert len(g.node.children) == len(owner_of(t.get_entries((1, 1))).node.children) + 1
    new.remove(c)
    assert len(new.node.children) == 1 and len(row.node.children) == 2


def test_a_pickled_container_keeps_its_object_under_its_group() -> None:
    row = Flex(rect(key="a"), table(), key="row")
    back = pickle.loads(pickle.dumps(row))
    t = back[1]
    t.add(rect(key="t.late"))
    g = back.node.children[1]
    assert g.key == "t" and g.children[-1].key == "t.late"
