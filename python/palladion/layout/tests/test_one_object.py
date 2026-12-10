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


def test_an_object_removed_from_its_container_goes_to_the_scene_and_back_into_a_container() -> None:
    t = table()
    row = Flex(rect(key="a"), t, key="row")
    group = owner_of(t.get_entries((1, 1)))
    row.remove(t)
    assert row._item_groups == [] and group.submobjects == [] and id(row) not in group._parents
    s = TL.Scene(fps=30)
    s.add(row, t)  # its nodes are free: on the scene's root beside the container
    assert [n.key for n in s.core.root.children] == ["row", *pieces(t)]
    s.remove(t)
    row.add(t)  # and an item again, under a new group
    assert [n.key for n in row.node.children] == ["a", "t"] and owner_of(t.get_entries((1, 1))) is not group
    p = Package(s.to_wire())
    assert p.children("row") == ["a", "t"] and p.children("t") == pieces(t)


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


# -- the request for a Group item: the stage's arithmetic ----------------------------------------------------

def test_a_group_items_request_is_the_stages_measure_of_its_subtree() -> None:
    """The SDK's `GroupExtent` (measure.py, `_group_extent` and `GroupExtent.extent`) against
    the stage's `Items` (cpp/daemon/jobs/src/layout_items.cpp), line for line. No stage runs
    on this host, so the box below is the stage's arithmetic worked by hand:

    - `measure(node)`: `m = transform(node, false)`, the group's linear part without its
      translation, is `measured_linear(n)` with a zero fourth column: the group's own scale 2
      counts, its translation (5, 5) does not.
    - each child k: `contribute(node, k, m * transform(k, true))`, the child's T · R · Rz · S
      with its translation (`_affine`), composed by `_mul` in `Affine::operator*`'s order;
      below it, `to_item * transform(kk, true)` again (the stack's `_mul(above, _affine(c))`).
    - a Path2D: each (x, y) of its path data through `Bounds::add`, which takes a point as it
      is under a planar identity and maps it otherwise (`_put`). The square [0, 1]^2 at x + 1:
      x in [2, 4], y in [0, 2]; the segment (0, 0)-(1, 0) turned a quarter and lowered 1:
      x = 0, y in [-2, 0].
    - a Text or Equation: the corners (0, -depth) and (width, height) of its typeset box under
      the same affine; the stage reads them from the baked typeset result, the request carries
      the typeset request, its em and the affine, and the provider answers the metrics. A box
      1 wide, 0.5 high, 0.25 deep, raised 3: x in [0, 2], y in [5.5, 7].
    - a Group, Glyph, Tracker or AudioStemNode beneath adds nothing of its own; any other kind is refused
      (the stage's `at_node` message names the group item; so does the SDK's).
    - `Bounds::extent`: (x1 - x0, y1 - y0, -x0, y1), an empty one a point at the origin; no
      baseline (the stage sets `baseline` only for a typeset item), so the stage aligns a
      group item by its bottom edge, which the provider does from the box alone.
    """
    from palladion.core import Group as CoreGroup
    from palladion.core import Path, Text
    from palladion.layout.measure import GroupExtent
    from palladion.mobject import Mobject
    from palladion.mobject.typeset import TypesetRequest

    V = fb.PathVerb
    square = Path([V.MoveTo, V.LineTo, V.LineTo, V.LineTo, V.Close], [(0, 0), (1, 0), (1, 1), (0, 1)], key="sq")
    square.translation = (1.0, 0.0, 0.0)
    segment = Path([V.MoveTo, V.LineTo], [(0, 0), (1, 0)], key="seg")
    turned = CoreGroup(segment, key="turned")
    turned.angle, turned.translation = np.pi / 2, (0.0, -1.0, 0.0)
    text = Text("t", key="text")
    text.translation = (0.0, 3.0, 0.0)
    g = CoreGroup(square, turned, text, key="g")
    g.scale, g.translation = (2.0, 2.0, 1.0), (5.0, 5.0, 0.0)
    row = Flex(Mobject(g), key="row")
    node = layout_request(row).nodes[1]
    assert node.linear is None and node.item is None  # the group's own linear part is in the extent
    ext = node.group
    assert np.allclose(ext.bounds, (0, -2, 4, 2))
    (request, em, a), = ext.typeset
    assert request == TypesetRequest("text", "t") and em == 1.0 and np.allclose(a, ((2, 0, 0, 0), (0, 2, 0, 6),
                                                                                     (0, 0, 1, 0)))
    assert np.allclose(ext.extent(lambda r, em: (1.0, 0.5, 0.25)), (4, 9, 0, 7))
    assert GroupExtent(None).extent() == (0.0, 0.0, 0.0, 0.0)  # empty: a point at the origin
    with pytest.raises(ValueError, match="metrics"):
        ext.extent()


def test_a_tables_pieces_are_measured_in_its_group_and_its_texts_centred_first() -> None:
    t = table()
    row = Flex(t, key="row")
    ext = layout_request(row).nodes[1].group
    assert ext is not None and len(ext.typeset) == 4 and ext.bounds is not None
    # the lines reach h_buff / 2 and v_buff / 2 beyond the entries, which the box holds
    x0, y0, x1, y1 = ext.bounds
    assert x1 - x0 > 0 and y1 - y0 > 0
    assert not any(e._centring_pending() for e in t.get_entries())  # as the hand-over leaves them


# -- a width reaches no text inside a group --------------------------------------------------------------------

def test_a_width_reaches_no_text_inside_an_objects_group() -> None:
    from palladion.layout.reach import width_reaches
    from palladion.text import Text

    t = Table([["a", "b"]], key="t")
    loose = Text("free", key="free")
    row = Flex(t, loose, width=6.0, key="row")
    entry = t.get_entries((1, 1))
    assert isinstance(entry, Text) and owner_of(owner_of(entry)) is row
    assert width_reaches(entry) is None  # not an item: the group is, and the stage sets no text in it
    assert width_reaches(loose) == "the `width` of Flex 'row'"
    row.layout(t, width=2.0)
    assert width_reaches(entry) is None


# -- review findings on 663af1a9: each a case that went wrong before its fix -----------------------------------

def _groups_of(obj) -> list:
    """The grouping owners that hold `obj` now."""
    from palladion.layout.containers import _ItemGroup

    return [g for r in obj._parents.values() if isinstance(g := r(), _ItemGroup) and any(x is obj for x in g._submobjects)]


def test_f1_a_batch_refused_for_one_object_makes_no_group_for_another() -> None:
    owned, free = table("owned"), table("free")
    Flex(owned, key="other")
    row = Flex(rect(key="a"), key="row")
    with pytest.raises(ValueError, match="Table 'owned' is an item of Flex 'other'"):
        row.add(free, owned)
    assert _groups_of(free) == [] and [n.key for n in row.node.children] == ["a"]
    piece = rect(key="free.late")
    free.add(piece)  # settles nothing of the row's: no abandoned group takes it
    assert piece.node.parent is None


def test_f2_an_emptied_object_another_container_holds_is_refused() -> None:
    t = table()
    t.submobjects.clear()
    first = Flex(t, key="first")
    with pytest.raises(ValueError, match="Table 't' is an item of Flex 'first'"):
        Flex(t, key="second")
    assert len(_groups_of(t)) == 1 and first._group_of(t) is _groups_of(t)[0]


def test_f2_a_cyclic_family_ends_in_the_kernels_refusal_and_changes_nothing() -> None:
    t = table()
    t.add(VGroup(t))  # a cycle: the kernel's walk refuses it, as on a scene
    with pytest.raises(RecursionError):
        Flex(t, key="row")
    assert _groups_of(t) == []


def test_f3_an_object_on_the_scene_beside_its_container_is_adopted_as_a_plain_item_is() -> None:
    t, a = table(), rect(key="a")
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row, t)
    row.add(t)
    assert [n.key for n in s.core.root.children] == ["row"] and [n.key for n in row.node.children] == ["a", "t"]
    assert Package(s.to_wire()).children("t") == pieces(t)


def test_f3_an_object_on_screen_joined_on_animate_is_refused_until_v3s_adoption_keeps_it_drawn() -> None:
    """A named limit: the hand-over would hide it until the pose (see the strict xfail
    below), so the join is refused at the hand-over, before anything changes."""
    for join in (lambda row, t: row.animate.add(t), lambda row, t: row.animate.insert(0, t),
                 lambda row, t: row.animate.add_to_back(t)):
        t, a = table(), rect(key="a")
        row = Flex(a, key="row")
        s = TL.Scene(fps=30)
        s.add(row, t)
        s.timeline = TL.Sequential(TL.Wait(1), join(row, t))
        with pytest.raises(TypeError, match=r"Table 't' is on the scene already.*hide it until the pose.*"
                                            r"`row.add\(obj\)`.*scene.remove\(obj\)"):
            s.to_wire()
        assert row.submobjects == [a] and _groups_of(t) == [] and [n.key for n in row.node.children] == ["a"]
        assert [n.key for n in s.core.root.children] == ["row", *pieces(t)]
        s.remove(t)  # the way through: off the scene, and the pose brings it on
        p = Package(s.to_wire())
        assert p.children("row") in (["a", "t"], ["t", "a"]) and p.children("") == ["row"]


def test_f4_a_member_that_is_also_a_piece_of_an_object_is_refused() -> None:
    t, a = table(), rect(key="a")
    row = Flex(t, a, key="row")
    with pytest.raises(ValueError, match=r"VMobject 'a' is an item of Flex 'row' and a piece of Table 't'.*one place"):
        t.add(a)
    assert a.node.parent is row.node and not any(m is a for m in t.submobjects)
    entry = t.get_entries((1, 1))
    with pytest.raises(ValueError, match=r"is an item of Flex 'other' and a piece of Table 't2'"):
        t2 = table("t2")
        Flex(t2, t2.get_entries((1, 1)), key="other")
    with pytest.raises(ValueError, match="and a piece of Table 't'"):
        row.add(VGroup(entry))
    assert row.submobjects == [t, a]


def test_f5_an_object_added_to_a_plain_member_is_refused_at_that_add() -> None:
    t, g = table(), VGroup()
    row = Flex(g, t, key="row")
    with pytest.raises(TypeError, match="one item only when it is given to the container"):
        g.add(t)
    assert g.submobjects == [] and row.submobjects == [g, t]
    row.remove(t)
    assert all(n.parent is None for n in t.family_nodes())


def test_f6_an_objects_piece_replacing_the_object_is_one_reversible_change() -> None:
    t = table()
    row = Flex(t, key="row")
    entry = t.get_entries((1, 1))
    row.submobjects = [entry]
    assert [n.key for n in row.node.children] == ["t.entry.1.1"] and row._item_groups == []
    assert all(n.parent is None for n in t.family_nodes() if n is not entry.node)
    with pytest.raises(TypeError, match="one item only when it is given to the container"):
        row.submobjects = [t, VGroup(table("t3"))]  # refused after the group was released: taken back
    assert [n.key for n in row.node.children] == ["t.entry.1.1"]
    row2 = Flex(t2 := table("t2"), key="row2")
    with pytest.raises(TypeError, match="one item only when it is given to the container"):
        row2.submobjects = [VGroup(table("t4"))]
    assert [n.key for n in row2.node.children] == ["t2"] and row2._group_of(t2) is not None
    assert row2.node.children[0].children[0].parent is row2.node.children[0]


def test_f7_a_transform_read_from_the_scene_beneath_a_group_item_is_refused_as_the_stage_refuses_it() -> None:
    from palladion.core import Group as CoreGroup
    from palladion.core import Path, Tracker
    from palladion.mobject import Mobject

    tracker = Tracker(key="k")
    path = Path([fb.PathVerb.MoveTo, fb.PathVerb.LineTo], [(0, 0), (1, 0)], key="p")
    path.translation = (tracker.read("value"), 0.0, 0.0)
    row = Flex(Mobject(CoreGroup(path, key="g")), key="row")
    with pytest.raises(TypeError, match=r"Path 'p': its base translation is read from the scene"):
        layout_request(row)
    item = Path([fb.PathVerb.MoveTo, fb.PathVerb.LineTo], [(0, 0), (1, 0)], key="q")
    item.scale = (tracker.read("value"), 1.0, 1.0)
    with pytest.raises(TypeError, match=r"Path 'q': its base scale is read from the scene"):
        layout_request(Flex(Mobject(item), key="row2"))


def test_f8_an_audio_stem_beneath_a_group_item_adds_nothing_and_its_children_count() -> None:
    from palladion.core import Group as CoreGroup
    from palladion.core import Node, Path
    from palladion.mobject import Mobject

    class Stem(Node):  # the kind only: the stage's switch reads nothing else of it
        KIND = fb.NodeKind.AudioStemNode

    path = Path([fb.PathVerb.MoveTo, fb.PathVerb.LineTo], [(0, 0), (1, 2)], key="p")
    row = Flex(Mobject(CoreGroup(Stem(path, key="stem"), key="g")), key="row")
    assert layout_request(row).nodes[1].group.bounds == (0.0, 0.0, 1.0, 2.0)


# -- review findings on 2d2af2d6 ----------------------------------------------------------------------------------

def _visible(w: bytes, key: str):
    """(base Visible, the ends of its Visible clips) of node `key` on the compiled wire."""
    m = Model(w)
    i = m.node(key)
    return m.base.get((i, P.Visible)), [c.end for c in m.clips(i, P.Visible)]


def test_r1_a_plain_item_on_screen_joined_on_animate_stays_drawn() -> None:
    a, x = rect(key="a"), rect(key="x")
    row = Flex(a, key="row")
    _, w = emitted(row, x, timeline=TL.Sequential(TL.Wait(1), row.animate.add(x)))
    assert _visible(w, "x") == (None, [])  # on screen from frame 0, before the pose and after it


@pytest.mark.xfail(strict=True, reason="Ask (V3): AnimationBuilder._adopt counts the new grouping owner as "
                                       "structure, so its subtree is absent until the pose; until then the join is "
                                       "refused (relayout.check_not_on_screen)")
def test_r1_an_object_on_screen_joined_on_animate_stays_drawn_as_a_plain_item_does() -> None:
    t, a = table(), rect(key="a")
    row = Flex(a, key="row")
    _, w = emitted(row, t, timeline=TL.Sequential(TL.Wait(1), row.animate.add(t)))
    assert _visible(w, "t") == (None, []) and _visible(w, "t.entry.1.1") == (None, [])


def _read_scaled(scale) -> Flex:
    from palladion.mobject import Mobject

    item = rect(key="q")
    item.node.scale = scale
    return Flex(Mobject(item.node), key="row")


def test_r2_a_property_is_classified_whole_a_read_beside_a_varying_component_is_unset() -> None:
    from palladion import expr as X
    from palladion.core import Tracker

    tracker = Tracker(key="k")
    node = layout_request(_read_scaled((tracker.read("value"), X.time(), 1.0))).nodes[1]
    assert node.linear is None  # unset: measured as the identity, as the stage measures it
    with pytest.raises(TypeError, match="its base scale is read from the scene"):
        layout_request(_read_scaled((tracker.read("value"), 1.0, 1.0)))


def test_r3_a_loop_variable_bound_by_its_loop_does_not_vary() -> None:
    from palladion import expr as X
    from palladion.core import Tracker

    tracker = Tracker(key="k")
    bound = X.loop(2, tracker.read("value"), lambda k, s: s + 1)
    with pytest.raises(TypeError, match="its base scale is read from the scene"):
        layout_request(_read_scaled((bound, 1.0, 1.0)))
    timed = X.loop(2, tracker.read("value"), lambda k, s: s + X.time())
    assert layout_request(_read_scaled((timed, 1.0, 1.0))).nodes[1].linear is None


def test_r4_an_alias_of_an_objects_piece_is_refused_by_its_node() -> None:
    from palladion.mobject import Mobject

    t = table()
    alias = Mobject(t.get_entries((1, 1)).node)
    with pytest.raises(ValueError, match=r"is an item of Flex 'row' and a piece of Table 't'"):
        Flex(t, alias, key="row")
    assert _groups_of(t) == []


def test_f3_the_refusal_reads_what_is_on_the_scene_now_not_the_last_settlement() -> None:
    """An object put on screen inside a collection on the scene after its last settlement
    is refused, as the kernel's adoption (`on_scene`) would hide it."""
    t, a, g = table(), rect(key="a"), VGroup()
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row, g)
    g.add(t)  # on screen through g: its nodes are not under the root until the hand-over
    s.timeline = TL.Sequential(TL.Wait(1), row.animate.add(t))
    with pytest.raises(TypeError, match="Table 't' is on the scene already"):
        s.to_wire()
    assert row.submobjects == [a] and _groups_of(t) == []


def test_f3_an_object_taken_off_the_scene_since_its_last_settlement_joins_on_animate() -> None:
    t2, b = table("t2"), rect(key="b")
    g2 = VGroup(t2)
    row2 = Flex(b, key="row2")
    s2 = TL.Scene(fps=30)
    s2.add(row2, g2)
    g2.remove(t2)  # off screen now, though its nodes still sit under the root
    s2.timeline = TL.Sequential(TL.Wait(1), row2.animate.add(t2))
    w = s2.to_wire()
    assert Package(w).children("row2") == ["b", "t2"]
    assert _visible(w, "t2.entry.1.1") == ((0.0,), [(1.0,)])  # off until the pose, then on


def test_f3_an_alias_on_the_scene_of_an_objects_piece_counts_as_on_screen() -> None:
    from palladion.mobject import Mobject

    t, a = table(), rect(key="a")
    row = Flex(a, key="row")
    s = TL.Scene(fps=30)
    s.add(row, Mobject(t.get_entries((1, 1)).node))
    s.timeline = TL.Sequential(TL.Wait(1), row.animate.add(t))
    with pytest.raises(TypeError, match="Table 't' is on the scene already"):
        s.to_wire()
