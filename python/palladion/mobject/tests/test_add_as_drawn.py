"""`membership.add_as_drawn`: an add that keeps each added piece where it reads in the
scene, whatever owner it lands under (a highlighted cell, a replaced label, built from
scene reads). A plain `add` into an in-world plane places in the plane's frame; this
converts. It refuses, changing nothing, where the conversion has no form."""

from __future__ import annotations

import numpy as np
import pytest

import palladion.expr as X
from palladion.core import Group
from palladion.layout import Flex
from palladion.mobject import Group as Collection, InWorld, VGroup, VMobject
from palladion.mobject.membership import add_as_drawn
from palladion.mobject.owner import Owner
from palladion.theme import ORIGIN, PI, RIGHT, UP


def tri(key=None) -> VMobject:
    return VMobject(key=key).set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN])


def placed(x) -> VMobject:
    return tri("p").shift(x * RIGHT)


def test_a_piece_added_under_a_moved_world_stays_where_it_was_built() -> None:
    g = VGroup(tri("a"))
    w = InWorld(g, key="w").shift(3 * RIGHT).scale(2, about_point=ORIGIN).rotate(PI / 2, about_point=ORIGIN)
    p = placed(2.0)
    before = p.get_center()
    assert add_as_drawn(g, p) is g and p in g.submobjects and p.node.parent is w.node
    assert np.allclose(p.get_center(), before)
    q = placed(2.0)
    g.add(q)  # a plain add places in the world's frame
    assert not np.allclose(q.get_center(), before)


def test_with_no_owner_it_is_an_add() -> None:
    g = VGroup(tri("a"))
    p = placed(2.0)
    before = p.get_center()
    add_as_drawn(g, p)
    assert p in g.submobjects and np.allclose(p.get_center(), before)


def test_a_collection_added_converts_its_drawn_members() -> None:
    g = VGroup(tri("a"))
    InWorld(g, key="w").shift(3 * RIGHT)
    piece = VGroup(placed(1.0), placed(4.0))
    centres = [m.get_center() for m in piece]
    add_as_drawn(g, piece)
    assert all(np.allclose(m.get_center(), c) for m, c in zip(piece, centres))


def test_a_grouping_owner_added_keeps_its_members_where_drawn() -> None:
    class Grouping(Owner):
        RIGID = False

        def __init__(self, *m):
            super().__init__(Group(type_name="Grouping"), *m)

    g = Collection(tri("a"))
    InWorld(g, key="w").shift(3 * RIGHT)
    inner = placed(2.0)
    before = inner.get_center()
    add_as_drawn(g, Grouping(inner))
    assert np.allclose(inner.get_center(), before)


def test_an_owner_that_keeps_its_members_placed_is_left_to_convert() -> None:
    class Keeping(InWorld):
        KEEPS_MEMBERS_PLACED = True  # its own hook converts (here: none, to see no second conversion)

    g = VGroup(tri("a"))
    Keeping(g, key="k").shift(3 * RIGHT)
    p, q = placed(2.0), placed(2.0)
    g.add(q)
    add_as_drawn(g, p)
    assert np.allclose(p.get_center(), q.get_center())


def _refused(g, p, match) -> None:
    members, pts = list(g.submobjects), p.points.copy()
    with pytest.raises((ValueError, TypeError), match=match):
        add_as_drawn(g, p)
    assert g.submobjects == members and p.node.parent is None and np.allclose(p.points, pts)


def test_a_collapsed_world_is_refused_and_nothing_changes() -> None:
    g = VGroup(tri("a"))
    w = InWorld(g, key="w")
    w.node.scale = (0.0, 1.0, 1.0)
    _refused(g, placed(2.0), "collapsed")


def test_a_world_a_runtime_value_moves_is_refused() -> None:
    g = VGroup(tri("a"))
    w = InWorld(g, key="w")
    w.node.translation = (X.time(), 0.0, 0.0)
    _refused(g, placed(2.0), "varies")


def test_a_world_turned_out_of_the_scenes_plane_is_refused() -> None:
    g = VGroup(tri("a"))
    InWorld(g, key="w").rotate(PI / 3, axis=UP, about_point=ORIGIN)
    _refused(g, placed(2.0), "plane")


def test_a_layout_container_is_refused() -> None:
    g = VGroup(tri("a"))
    Flex(g)
    _refused(g, placed(2.0), "layout")


def _slotted(*members, wrap=(), touch=None):
    """A test layout container in the style of `test_membership._placing`: each collection
    in `wrap` is one item, under a grouping owner of its own that settlement places in its
    place. An item's slot is a translation that moves with its extent, modelled here by the
    nodes under the item's (10 units each along x; 5 for an item with none), then the
    container's transform. A read of a slot settles what `touch`, an item, left pending, as
    a layout's measurement may centre a typeset: its node moves and its flag clears."""
    import weakref

    from palladion.mobject.frame import frame_of
    from palladion.mobject.owner import LayoutOwner

    def below(n) -> int:
        return sum(1 + below(c) for c in n.children)

    class ItemGroup(Owner):
        RIGID = False

    class Slotted(LayoutOwner):
        def __init__(self):
            super().__init__(Group(type_name="Slotted", key="box"))
            self._wrapped = []
            for c in wrap:
                g = ItemGroup(Group(type_name="Item"), c)
                g._parents[id(self)] = weakref.ref(self)
                self._wrapped.append((c, g))
            self.add(*members)

        def _placed_members(self) -> list:
            return [next((g for c, g in self.__dict__.get("_wrapped", ()) if c is m), m) for m in self._submobjects]

        def _member_groups(self, member, groups):
            if touch is not None and getattr(touch, "pending", False):
                touch.node.translation = (-1.0, -0.5, 0.0)
                touch.pending = False
            o = np.array([10.0 * below(member.node) or 5.0, 0.0, 0.0])
            return frame_of(self).map_groups([(a + o, off) for a, off in groups])

    return Slotted()


def test_a_piece_added_to_an_item_a_layout_lays_out_is_mapped_by_the_slot_read_before() -> None:
    # The item's slot moves from 10 to 20 along x as the add grows it; the piece is mapped
    # by the slot it was built against, so it keeps its place beside the item's other piece.
    from palladion.mobject.membership import owner_of

    a = tri("a")
    g = Collection(a)
    box = _slotted(g, wrap=[g])
    box.node.scale = 2.0
    (_, item), = box._wrapped
    built = a.get_center() + 2 * UP  # a read of the item, as the label's frame makes it
    p = tri("p").move_to(built)
    add_as_drawn(g, p)
    assert owner_of(p) is item and p.node.parent is item.node
    assert np.allclose(p.get_center() - a.get_center(), 2 * UP)  # beside its piece, in the slot as it now is
    assert np.allclose(a.get_center(), built - 2 * UP + 2 * 10 * RIGHT)  # the slot did move, by 10 at scale 2


def test_a_piece_under_a_rigid_owner_inside_an_item_is_mapped_by_the_slot_read_before() -> None:
    # The whole destination frame is read before the add: the rigid owner's transform and
    # the item's slot under it, which the add moves.
    from palladion.mobject.membership import owner_of

    a = tri("a")
    inner = VGroup(a)
    w = Owner(Group(type_name="Rigid"), inner)
    w.node.scale = 0.5
    g = Collection(w)
    box = _slotted(g, wrap=[g])
    p = tri("p").move_to(a.get_center() + 10 * RIGHT)
    add_as_drawn(inner, p)
    assert owner_of(p) is w
    assert np.allclose(p.get_center() - a.get_center(), 10 * RIGHT)


def test_a_piece_added_to_an_empty_collection_in_an_item_is_mapped_by_its_slot() -> None:
    a, sub = tri("a"), VGroup()
    g = Collection(a, sub)
    _slotted(g, wrap=[g])
    p = tri("p").move_to(a.get_center() + 3 * UP)
    add_as_drawn(sub, p)
    assert np.allclose(p.get_center() - a.get_center(), 3 * UP)


def test_a_layouts_own_item_moving_into_another_item_is_refused() -> None:
    # What it draws may change with the move (a text is centred on its ink only inside an
    # item), so its place is not kept by a map: refused, and nothing changes.
    p, b = tri("p"), tri("b")
    h = Collection(b, tri("c"))
    box = _slotted(p, h, wrap=[h])
    before, pts = _tree(box.node, p.node, b.node), p.get_center()
    with pytest.raises(TypeError, match="remove"):
        add_as_drawn(h, p)
    assert h.submobjects[0] is b and len(h.submobjects) == 2 and _tree(box.node, p.node, b.node) == before
    assert np.allclose(p.get_center(), pts)


def test_a_refusal_undoes_what_a_read_before_the_add_settled() -> None:
    # Reading the slot settles an item elsewhere in the layout; the collapsed container
    # refuses the add, and that item is put back as it was, pending, its node unmoved.
    class Settling(VMobject):
        _READ_SETTLED = ("pending",)  # what a read settles, as a typeset's centring

    t, a = Settling(key="t").set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN]), tri("a")
    t.pending = True
    g = Collection(a)
    box = _slotted(t, g, wrap=[g], touch=t)
    box.node.scale = (0.0, 1.0, 1.0)
    with pytest.raises(ValueError, match="collapsed"):
        add_as_drawn(g, placed(2.0))
    assert t.pending is True and tuple(t.node.base("translation")) == (0.0, 0.0, 0.0)


def test_a_refusal_undoes_what_a_read_settled_beside_the_destination_in_its_item() -> None:
    # The settled handle is in the item that holds the destination: the walk of the layout
    # tree reaches it through the item, which the add's own snapshot holds too.
    class Settling(VMobject):
        _READ_SETTLED = ("pending",)

    t, dest = Settling(key="t").set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN]), VGroup(tri("a"))
    t.pending = True
    g = Collection(dest, t)
    box = _slotted(g, wrap=[g], touch=t)
    box.node.scale = (0.0, 1.0, 1.0)
    with pytest.raises(ValueError, match="collapsed"):
        add_as_drawn(dest, placed(2.0))
    assert t.pending is True and tuple(t.node.base("translation")) == (0.0, 0.0, 0.0)


def test_an_owner_shared_by_many_paths_above_the_collection_is_read_once() -> None:
    # Twelve levels above the collection, each held by two wrappers of the next: 4096
    # paths up to the owner, whose frame is read once, not once per path.
    reads = []

    class Counted(Owner):
        def _member_groups(self, member, groups):
            reads.append(member)
            return super()._member_groups(member, groups)

    dest = VGroup(tri("a"))
    c = dest
    for _ in range(12):
        c = VGroup(VGroup(c), VGroup(c))
    Counted(Group(type_name="Counted"), c)
    add_as_drawn(dest, placed(1.0))
    assert len(reads) <= 2  # the frame before the add; the piece's own read, if any


def test_an_unrelated_lazy_selection_is_not_resolved() -> None:
    # The add reads nothing a lazy selection beside the destination holds: it stays
    # unresolved (resolving would ask the provider for the equation's glyphs).
    from palladion.tex import MathTex

    from palladion.mobject import RecordedBoxes, using_measure_provider

    dest, x = VGroup(), MathTex("x+y").get_part_by_tex("x")
    top = Collection(x, dest)
    p = tri("p")
    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        add_as_drawn(dest, p)
    assert dest.submobjects == [p] and top.submobjects == [x, dest] and not x.resolved


def test_an_unrelated_siblings_geometry_is_not_copied() -> None:
    import tracemalloc

    from palladion.theme import RIGHT as R

    big = VMobject().set_points_as_corners([i * 1e-3 * R for i in range(66667)])
    dest = VGroup()
    top = Collection(big, dest)
    tracing = tracemalloc.is_tracing()  # a caller's tracer stays on, and its baseline is taken off
    if not tracing:
        tracemalloc.start()
    try:
        base = tracemalloc.get_traced_memory()[0]
        tracemalloc.reset_peak()
        add_as_drawn(dest, tri("p"))
        peak = tracemalloc.get_traced_memory()[1] - base
    finally:
        if not tracing:
            tracemalloc.stop()
    assert top.submobjects == [big, dest] and peak < big.points.nbytes // 4


def test_a_refusal_keeps_an_untouched_siblings_containers() -> None:
    # A VDict beside the destination keeps its dict, so a view taken from it still follows it.
    from palladion.geometry import Square
    from palladion.mobject import VDict

    dest, d = VGroup(tri("a")), VDict({"a": Square()})
    view = d.get_all_submobjects()
    w = InWorld(Collection(dest, d), key="w")
    w.node.scale = (0.0, 1.0, 1.0)
    with pytest.raises(ValueError, match="collapsed"):
        add_as_drawn(dest, placed(2.0))
    sq = Square()
    d.add({"b": sq})
    assert sq in list(view)


def test_a_piece_that_would_be_a_layouts_own_item_is_refused() -> None:
    g = VGroup(tri("a"))
    _slotted(g)  # a collection with no item group: its members are items one by one
    _refused(g, placed(2.0), "layout")


def test_an_unreadable_slot_is_refused_and_nothing_changes() -> None:
    g = Collection(tri("a"))
    box = _slotted(g, wrap=[g])
    box.node.translation = (X.time(), 0.0, 0.0)
    _refused(g, placed(2.0), "varies")


def _tree(*nodes) -> list:
    """Each node's parent and children, to compare the scene graph before and after."""
    return [(n.parent, list(n.children)) for n in nodes]


def test_a_refusal_of_one_piece_leaves_every_piece_as_it_was() -> None:
    # The text's turn under the card's stretch is a shear its node cannot hold: refused
    # after the square was converted, which is undone with the membership.
    from palladion.geometry import Square
    from palladion.mobject import RecordedBoxes, using_measure_provider
    from palladion.text import Text

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 1.0, 0.75))):
        g = VGroup()
        w = InWorld(g, key="w")
        w.node.scale = (2.0, 1.0, 1.0)
        sq = Square().move_to(RIGHT)
        t = Text("x")
        t.node.angle = PI / 4
        pts, props, tprops = sq.points.copy(), authored_props(sq.node), authored_props(t.node)
        with pytest.raises(TypeError, match="shear"):
            add_as_drawn(g, sq, t)
        assert g.submobjects == [] and sq.node.parent is None and t.node.parent is None
        assert np.array_equal(sq.points, pts) and authored_props(sq.node) == props and authored_props(t.node) == tprops


def authored_props(node) -> dict:
    """Every property's authored value, by the core's public reads (`Node.base`)."""
    from palladion.core.nodes import Prop

    return {name: node.base(name) for cls in type(node).__mro__ for name, v in vars(cls).items()
            if isinstance(v, Prop)}


def test_a_refusal_restores_the_members_their_order_and_the_nodes_parents() -> None:
    from palladion.geometry import Square
    from palladion.timeline import Scene

    a, b = tri("a"), tri("b")
    g = VGroup(a, b)
    w = InWorld(g, key="w")
    p = Square()
    s = Scene()
    s.add(w, p)  # p is on the scene's root
    root = s.core.root
    w.node.scale = (0.0, 1.0, 1.0)
    before = _tree(root, w.node, a.node, b.node, p.node)
    with pytest.raises(ValueError, match="collapsed"):
        add_as_drawn(g, a, p, Square())
    assert g.submobjects == [a, b] and _tree(root, w.node, a.node, b.node, p.node) == before
    assert p.node.parent is root


def test_the_result_is_checked_against_the_plane_not_the_map() -> None:
    from palladion.geometry import Square
    from palladion.theme import OUT
    from palladion.timeline import Scene

    g = VGroup(tri("a"))
    w = InWorld(g, key="w").shift(OUT)
    sq = Square().shift(OUT)  # on the card's plane once converted: its depth there is 0
    add_as_drawn(g, sq)
    assert np.allclose(sq.get_center(), OUT)
    s = Scene()
    s.add(w)
    s._hand_over()
    g2 = VGroup(tri("b"))
    InWorld(g2, key="w2")
    _refused(g2, Square().shift(OUT), "plane")  # its depth there is 1: refused now, not at the build


def test_a_surface_keeps_its_depth_under_a_turned_plane() -> None:
    from palladion.three_d import ParametricSurface

    g = Collection()
    w = InWorld(g, key="w").rotate(0.3, axis=UP, about_point=ORIGIN)
    surface = ParametricSurface(lambda u, v: (u, v, 0))
    add_as_drawn(g, surface)
    assert surface.node.parent is w.node


def test_a_piece_whose_placing_owner_stays_reads_no_frame() -> None:
    from palladion.geometry import Square

    p = Square()
    f = Flex(p)
    g = VGroup()
    assert add_as_drawn(g, p) is g and p in g.submobjects and p.node.parent is f.node


def test_a_small_uniform_scale_is_not_collapsed() -> None:
    from palladion.geometry import Square

    g = VGroup(tri("a"))
    InWorld(g, key="w").node.scale = 1e-5
    sq = Square().move_to(2 * RIGHT)
    add_as_drawn(g, sq)
    assert np.allclose(sq.get_center(), 2 * RIGHT) and sq.width == pytest.approx(2.0)


def test_a_map_near_the_identity_is_applied() -> None:
    from palladion.geometry import Square

    g = VGroup(tri("a"))
    InWorld(g, key="w").node.scale = 1.000009
    sq = Square().move_to(1e6 * RIGHT)
    add_as_drawn(g, sq)
    assert sq.get_center()[0] == pytest.approx(1e6, rel=1e-12, abs=1e-6)


def test_a_list_is_added_as_vgroup_add_takes_it() -> None:
    from palladion.geometry import Circle, Square

    g = VGroup(tri("a"))
    InWorld(g, key="w").shift(3 * RIGHT)
    pieces = [Square().move_to(UP), Circle().move_to(2 * UP)]
    centres = [m.get_center() for m in pieces]
    add_as_drawn(g, pieces)
    assert g.submobjects[1:] == pieces
    assert all(np.allclose(m.get_center(), c) for m, c in zip(pieces, centres))


def test_a_handle_reached_by_two_paths_is_mapped_once() -> None:
    from palladion.geometry import Square

    b = VGroup(tri("a"))
    InWorld(b, key="w").shift(3 * RIGHT)
    q = Square().move_to(3 * RIGHT)
    add_as_drawn(b, VGroup(VGroup(q), VGroup(q)))
    assert np.allclose(q.get_center(), 3 * RIGHT)


def test_a_member_whose_placing_owner_stays_is_not_moved_with_its_parent() -> None:
    # Each handle's map is its own: the child stays under the world, so it is not mapped
    # with the path that holds it.
    from palladion.geometry import Square

    child = Square(side_length=0.5)
    g = VGroup()
    w = InWorld(child, g, key="w").shift(3 * RIGHT)
    p = Square().move_to(5 * RIGHT)
    p.add(child)
    own = p.points.copy()  # its own points, in the scene
    add_as_drawn(g, p)
    assert child.node.parent is w.node and p.node.parent is w.node
    assert np.allclose(child.get_center(), 3 * RIGHT) and np.allclose(p.points, own)


def test_a_refusal_of_any_kind_restores_the_scene_graph() -> None:
    # A runtime input on an owner's turn: reading its map raises the core's diagnostic,
    # not a ValueError, and the add is still undone.
    from palladion.core import Scene as CoreScene
    from palladion.geometry import Square

    g = VGroup(tri("a"))
    w = InWorld(g, key="w")
    w.node.angle = CoreScene().runtime_input("k")
    sq = Square()
    before = _tree(w.node, sq.node)
    with pytest.raises(Exception) as e:
        add_as_drawn(g, sq)
    assert type(e.value).__name__ == "DiagnosticError"
    assert g.submobjects == [g[0]] and len(g.submobjects) == 1 and _tree(w.node, sq.node) == before


def test_a_piece_newly_on_a_plane_is_checked_with_all_it_holds() -> None:
    # The layout is the only handle mapped; the square it holds lands on the plane with it,
    # at depth 1 there: refused now, with the add undone.
    from palladion.geometry import Square
    from palladion.theme import OUT

    g = Collection()
    w = InWorld(g, key="w").shift(RIGHT)
    sq = Square().shift(OUT)
    f = Flex(sq)
    with pytest.raises(ValueError, match="plane"):
        add_as_drawn(g, f)
    assert g.submobjects == [] and f.node.parent is None and sq.node.parent is f.node
    assert w.node.children == []


@pytest.mark.parametrize("given", [lambda p: [("p", p)], lambda p: {"p": p}], ids=["pairs", "mapping"])
def test_a_vdicts_values_are_converted(given) -> None:
    from palladion.geometry import Square
    from palladion.mobject import VDict

    d = VDict()
    InWorld(d, key="w").shift(RIGHT)
    p = Square()
    add_as_drawn(d, given(p))
    assert d["p"] is p and np.allclose(p.get_center(), ORIGIN)
