"""Every read and edit through a handle is in scene coordinates (C3 Z4): a member of a
rigid owner reads where the owner draws it, and its edits take scene-coordinate
arguments, mapped in through the owners above it (`Owner._member_groups`)."""

from __future__ import annotations

import math

import numpy as np
import pytest

from palladion.core import Group as CoreGroup
from palladion.mobject import InWorld, Owner, VGroup, VMobject
from palladion.theme import DOWN, LEFT, ORIGIN, OUT, PI, RIGHT, UP


def tri(key=None) -> VMobject:
    return VMobject(key=key).set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN])


def test_a_member_reads_where_its_owner_put_it() -> None:
    a = tri("a")
    w = InWorld(a)
    w.shift(3 * RIGHT)
    assert np.allclose(a.get_center(), (3.5, 0.5, 0))
    assert np.allclose(a.points[3], (4, 0, 0)) and np.allclose(a.get_start(), (3, 0, 0))
    assert np.allclose(a.get_start_anchors()[2], (3, 1, 0)) and np.allclose(a.point_from_proportion(0.0), (3, 0, 0))
    assert np.allclose(VGroup(a).get_center(), (3.5, 0.5, 0))  # a collection of members reads them so too


def test_a_member_reads_through_an_owners_turn_and_scale_and_through_nested_owners() -> None:
    a = tri("a")
    w = InWorld(a)
    w.rotate(math.pi / 2, about_point=ORIGIN)
    assert np.allclose(a.get_center(), (-0.5, 0.5, 0)) and np.allclose(a.points[3], (0, 1, 0))
    w.scale(2, about_point=ORIGIN)
    assert a.width == pytest.approx(2) and np.allclose(a.get_center(), (-1, 1, 0))
    outer = InWorld(w)
    outer.shift(5 * UP)
    assert np.allclose(a.get_center(), (-1, 6, 0)) and np.allclose(a.get_bounding_box()[2], (0, 7, 0))
    assert np.allclose(w.get_center(), a.get_center())


def test_a_members_edits_take_scene_coordinates_under_a_turned_owner() -> None:
    a = tri("a")
    w = InWorld(a)
    w.rotate(math.pi / 2, about_point=ORIGIN).shift(2 * RIGHT)
    a.shift(RIGHT)  # to the right on screen, whatever the owner's turn
    assert np.allclose(a.get_center(), (2.5, 0.5, 0))
    a.move_to((4, 4, 0))
    assert np.allclose(a.get_center(), (4, 4, 0))
    a.rotate(math.pi / 2, about_point=(4, 4, 0))
    assert np.allclose(a.get_center(), (4, 4, 0))
    a.scale(3)  # about its centre, on screen
    assert np.allclose(a.get_center(), (4, 4, 0)) and a.width == pytest.approx(3)
    a.stretch(2, 0, about_point=(4, 0, 0))
    assert a.width == pytest.approx(6) and np.allclose(a.get_center(), (4, 4, 0))
    a.apply_function(lambda p: p + np.array([1.0, 0.0, 0.0]))
    assert np.allclose(a.get_center(), (5, 4, 0))
    a.set_points_as_corners([(0, 0, 0), (1, 0, 0), (0, 1, 0)])  # path building takes scene points too
    assert np.allclose(a.points[0], (0, 0, 0)) and np.allclose(a.points[-1], (0, 1, 0))
    a.add_line_to((0, 0, 0))
    assert np.allclose(a.get_end(), ORIGIN)


def test_next_to_a_member_of_a_shifted_owner() -> None:
    a, b = tri("a"), tri("b")
    InWorld(a).shift(3 * RIGHT + UP)
    b.next_to(a, RIGHT, buff=0.5)
    assert b.get_left()[0] == pytest.approx(a.get_right()[0] + 0.5)
    assert b.get_center()[1] == pytest.approx(a.get_center()[1])
    c = tri("c")
    InWorld(c).rotate(math.pi, about_point=ORIGIN)
    c.next_to(a, DOWN, buff=0)  # a member placed beside another owner's member
    assert c.get_top()[1] == pytest.approx(a.get_bottom()[1]) and c.get_center()[0] == pytest.approx(3.5)


def test_a_member_added_to_a_collection_inside_an_owner_is_the_owners_at_once() -> None:
    a, b = tri("a"), tri("b")
    g = VGroup(a)
    w = InWorld(g).shift(2 * LEFT)
    g.add(b)  # live family: b's node goes under w now, and it reads there
    assert b.node.parent is w.node and np.allclose(b.get_center(), (-1.5, 0.5, 0))
    g.remove(b)
    assert b.node.parent is None and np.allclose(b.get_center(), (0.5, 0.5, 0))


def test_a_grouping_owner_maps_nothing_and_the_hook_is_the_one_point() -> None:
    class Grouping(Owner):
        RIGID = False

    a = tri("a")
    g = Grouping(CoreGroup(type_name="Grouping"), a)
    groups = [(np.array([[1.0, 2.0, 3.0]]), (None, None, None))]
    assert g._member_groups(a, groups) is groups
    w = InWorld(tri()).shift(OUT)
    mapped = w._member_groups(w.submobjects[0], groups)
    assert np.allclose(mapped[0][0], [[1, 2, 4]])

    class Lifted(InWorld):
        def _member_groups(self, member, groups):
            return [(arr + (0.0, 10.0, 0.0), off) for arr, off in super()._member_groups(member, groups)]

    b = tri("b")
    Lifted(b)
    assert np.allclose(b.get_center(), (0.5, 10.5, 0))  # reads go through the hook alone
    b.move_to(ORIGIN)
    assert np.allclose(b.get_center(), ORIGIN)  # and about-points come back through it


@pytest.mark.parametrize("order", ["owner first", "leaf first"])
def test_a_leaf_drawn_through_an_owner_in_the_selection_is_edited_once(order) -> None:
    from palladion.mobject import Group

    p = tri("p")
    w = InWorld(p).shift(4 * RIGHT)
    g = Group(w, p) if order == "owner first" else Group(p, w)
    g.shift(RIGHT)
    assert np.allclose(p.get_center(), (5.5, 0.5, 0))
    g.scale(2, about_point=ORIGIN)
    assert np.allclose(p.get_center(), (11, 1, 0)) and p.width == pytest.approx(2)


def test_a_leaf_under_a_nested_owner_in_the_selection_is_edited_once() -> None:
    from palladion.mobject import Group

    p = tri("p")
    inner = InWorld(p).shift(UP)
    outer = InWorld(inner).shift(2 * RIGHT)
    Group(p, outer).shift(RIGHT)
    assert np.allclose(p.get_center(), (3.5, 1.5, 0))


def test_curve_reads_are_on_screen_under_a_stretched_owner() -> None:
    p = VMobject().set_points_as_corners([ORIGIN, RIGHT, RIGHT + UP])
    w = InWorld(p)
    w.stretch(4, 0, about_point=ORIGIN)
    assert p.get_arc_length() == pytest.approx(5)
    assert np.allclose(p.point_from_proportion(0.5), (2.5, 0, 0))
    assert p.proportion_from_point((2.5, 0, 0)) == pytest.approx(0.5)
    assert p.get_nth_curve_length(0) == pytest.approx(4)
    f, length = p.get_nth_curve_function_with_length(1)
    assert np.allclose(f(1), (4, 1, 0)) and length == pytest.approx(1)


def test_a_curve_function_starts_where_the_path_does_under_nested_owners() -> None:
    p = VMobject().set_points_as_corners([(1, 2, 0), (3, 2, 0), (3, 5, 0)])
    inner = InWorld(p).rotate(0.7, about_point=(1, 1, 0)).shift(2 * UP)
    InWorld(inner).rotate(-1.1, about_point=ORIGIN).shift(3 * LEFT)
    assert np.allclose(p.get_nth_curve_function(0)(0), p.get_start())
    assert np.allclose(p.get_nth_curve_function(1)(1), p.get_end())
    assert p.get_arc_length() == pytest.approx(5)
    assert np.allclose(p.point_from_proportion(0.4), p.get_nth_curve_function(0)(1))


def _placed(member) -> tuple:
    inner = InWorld(member).rotate(0.6, about_point=(1, 0, 0)).shift(UP)
    outer = InWorld(inner).scale(2, about_point=ORIGIN).shift(3 * LEFT)
    return inner, outer


def test_a_copy_of_a_member_sits_where_the_member_is_drawn() -> None:
    p = tri("p")
    _placed(p)
    c = p.copy()
    assert c.node.parent is None
    assert np.allclose(c.get_center(), p.get_center()) and np.allclose(c.points, p.points)
    assert c.width == pytest.approx(p.width) and c.get_arc_length() == pytest.approx(p.get_arc_length())
    g = VGroup(tri("a"), tri("b"))
    InWorld(g).rotate(1.0).shift(RIGHT)
    gc = g.copy()
    assert np.allclose(gc.get_all_points(), g.get_all_points())


def test_a_copy_of_a_typeset_member_sits_where_it_is_drawn() -> None:
    from palladion.mobject import using_measure_provider
    from palladion.mobject.tests.test_typeset import BOXES
    from palladion.tex import MathTex

    with using_measure_provider(BOXES):
        eq = MathTex("a+b")
        inner = InWorld(eq).rotate(PI / 2, about_point=(1, 0, 0)).shift(UP)  # a turned box reads only by quarters
        InWorld(inner).scale(2, about_point=ORIGIN).shift(3 * LEFT)
        c = eq.copy()
        assert np.allclose(c.get_center(), eq.get_center()) and c.width == pytest.approx(eq.width)
        assert c.font_size == pytest.approx(eq.font_size)


def test_a_copy_of_an_owner_inside_another_keeps_its_structure_and_place() -> None:
    p = tri("p")
    inner, outer = _placed(p)
    c = inner.copy()
    assert len(c.node.children) == 1 and c.submobjects[0].node.parent is c.node
    assert np.allclose(c.get_center(), inner.get_center())
    assert np.allclose(c.submobjects[0].get_center(), p.get_center())
    whole = outer.copy()
    assert np.allclose(whole.get_center(), outer.get_center()) and len(whole.node.children) == 1


def test_a_copy_of_an_open_containers_item_waits_for_its_slot() -> None:
    from palladion.layout import Flex

    a = tri("a")
    row = Flex(a, tri("b"))
    with pytest.raises(TypeError, match="finished container"):
        a.copy()  # where it is drawn is the slot V8 measures
    assert len(row.copy().submobjects) == 2  # the container itself copies whole


def test_copy_deepcopy_follows_the_scene_placed_contract() -> None:
    import copy

    p = tri("p")
    _placed(p)
    for c in (copy.deepcopy(p), p.deepcopy(), p.copy()):
        assert c.node.parent is None and np.allclose(c.get_center(), p.get_center())
    both = copy.deepcopy([p, p])
    assert both[0] is both[1] and np.allclose(both[0].get_center(), p.get_center())


def test_a_copy_of_what_its_owners_make_lean_stands_where_it_is_drawn() -> None:
    p = tri("p")
    inner = InWorld(p).rotate(0.5)
    InWorld(inner).stretch(3, 0, about_point=ORIGIN)
    copy = inner.copy()
    assert copy.node.parent is None and copy.node.skew[0] != 0
    assert np.allclose(copy.submobjects[0].points, p.points)


@pytest.mark.parametrize("order", ["member first", "owner first"])
def test_deep_copying_an_owner_and_its_member_together_keeps_their_places(order) -> None:
    import copy

    p = tri("p")
    w = InWorld(p).shift(5 * RIGHT)
    if order == "member first":
        q, wc = copy.deepcopy([p, w])
    else:
        wc, q = copy.deepcopy([w, p])
    assert wc.submobjects == [q] and q.node.parent is wc.node
    assert np.allclose(q.get_center(), p.get_center()) and np.allclose(wc.get_center(), w.get_center())


class _Placed:
    """A stand-in for V8's finished container: its hook adds a fixed slot origin."""

    SLOT = np.array([10.0, 0.0, 0.0])

    @staticmethod
    def make(*items):
        from palladion.layout import Flex
        from palladion.mobject.frame import frame_of

        class Placed(Flex):
            def _member_groups(self, member, groups):
                return frame_of(self).map_groups([(a + _Placed.SLOT, off) for a, off in groups])

        return Placed(*items)


def test_a_shift_offsets_a_container_path_item_from_its_slot() -> None:
    sq = tri("sq")
    row = _Placed.make(tri("o"), sq)
    pts = sq._pts.copy()
    sq.shift(UP)
    assert sq.node.translation == (0.0, 1.0, 0.0) and np.array_equal(sq._pts, pts)  # the shape is unchanged
    assert np.allclose(row[1].get_center(), _Placed.SLOT + (0.5, 1.5, 0))  # slot plus offset, as drawn
    sq.scale(2)  # a linear edit changes the room it takes
    assert sq.width == pytest.approx(2) and np.allclose(sq.get_center(), _Placed.SLOT + (0.5, 1.5, 0))
    assert np.allclose(np.ptp(sq._pts[:, 0]), 2) and sq.node.scale == (1.0, 1.0, 1.0)


def test_a_shift_before_joining_a_container_is_part_of_the_shape() -> None:
    sq = tri("sq").shift(UP)
    _Placed.make(sq)
    assert sq.node.translation == (0.0, 0.0, 0.0) and np.allclose(sq._pts[0], (0, 1, 0))


class _Refused(Exception):
    pass


def _refusing(*items):
    from palladion.layout import Flex

    class Refusing(Flex):
        def _member_read(self, member):
            raise _Refused(f"{member!r} is not placed yet")

    return Refusing(*items)


def test_an_owner_refuses_a_members_read_before_the_member_is_measured() -> None:
    from palladion.mobject import current_measure_provider, set_measure_provider
    from palladion.tex import MathTex

    previous = current_measure_provider()
    set_measure_provider(None)
    try:
        eq, p = MathTex("a+b"), tri("p")
        row = _refusing(eq, p)
        outer = InWorld(row)
        for read in (eq.get_center, lambda: eq.width, p.get_center, lambda: p.points, p.get_arc_length,
                     row.get_center, lambda: row.width, outer.get_center, lambda: outer.height):
            with pytest.raises(_Refused):
                read()
        eq.shift(UP)  # a vector edit needs no read
        p.shift(UP)
        assert eq.node.translation == (0.0, 1.0, 0.0) and p.node.translation == (0.0, 1.0, 0.0)
    finally:
        set_measure_provider(previous)


def _bent(key=None) -> VMobject:
    return VMobject(key=key).set_points_smoothly([ORIGIN, RIGHT, RIGHT + UP, 2 * UP])


_PATH_EDITS = [
    ("reverse_direction", lambda m: m.reverse_direction()),
    ("reverse_points", lambda m: m.reverse_points()),
    ("make_smooth", lambda m: m.make_smooth()),
    ("make_jagged", lambda m: m.make_jagged()),
    ("change_anchor_mode", lambda m: m.change_anchor_mode("smooth")),
    ("insert_n_curves", lambda m: m.insert_n_curves(3)),
    ("scale_handle_to_anchor_distances", lambda m: m.scale_handle_to_anchor_distances(0.5)),
    ("set_points_as_corners", lambda m: m.set_points_as_corners([(1, 1, 0), (3, 1, 0), (3, 2, 0)])),
    ("set_points_smoothly", lambda m: m.set_points_smoothly([(1, 1, 0), (3, 1, 0), (3, 2, 0)])),
    ("add_line_to", lambda m: m.add_line_to((5, 5, 0))),
    ("add_smooth_curve_to", lambda m: m.add_smooth_curve_to((5, 5, 0))),
    ("close_path", lambda m: m.close_path()),
    ("append_vectorized_mobject", lambda m: m.append_vectorized_mobject(tri())),
    ("repeat", lambda m: m.repeat(2)),
    ("apply_function", lambda m: m.apply_function(lambda p: p + np.array([0.0, 0.1 * p[0], 0.0]))),
]


@pytest.mark.parametrize("edit_id, edit", _PATH_EDITS, ids=[e[0] for e in _PATH_EDITS])
def test_a_path_edit_keeps_a_container_items_offset(edit_id, edit) -> None:
    """A geometry edit works on the path's own points and leaves the node's offset from
    its slot (and any turn or scale it holds) as it was; on screen it does what it does
    to a free path in the same place."""
    item, free = _bent("item"), _bent("free")
    _Placed.make(item)
    item.node.scale = (2.0, 2.0, 2.0)
    free.node.scale = (2.0, 2.0, 2.0)
    item.shift(4 * RIGHT)
    free.shift(4 * RIGHT + _Placed.SLOT)
    assert item.node.translation == (4.0, 0.0, 0.0) and item.node.scale == (2.0, 2.0, 2.0)
    assert np.allclose(item.points, free.points)
    edit(free)  # points an edit is given are on screen for both
    edit(item)
    assert item.node.translation == (4.0, 0.0, 0.0) and item.node.scale == (2.0, 2.0, 2.0), edit_id
    assert np.allclose(item.points, free.points), edit_id


def _line() -> VMobject:
    return VMobject().set_points_as_corners([ORIGIN, RIGHT])


def _quarter_about_x(m):
    m.node.rotation = (2 ** -0.5, 0.0, 0.0, 2 ** -0.5)
    return m


@pytest.mark.parametrize("make", [
    lambda: _line().shift(OUT),  # the points' depth (the reviewer's repro: an owner turned about UP showed none)
    lambda: _line().rotate(0.3, UP),  # points that leave the plane
    lambda: setattr((p := _line()).node, "translation", (0.0, 0.0, 1.0)) or p,  # the node's depth
    lambda: _quarter_about_x(_line()),  # a node turned out of the plane
], ids=["points", "turned-points", "translation", "turned-node"])
def test_a_depth_on_an_in_world_plane_is_refused_at_the_hand_over(make) -> None:
    # The evaluator draws a plane's content by each node's x and y, then the plane's
    # transform: a depth there is not drawn, while every read measures it.
    from palladion.timeline import Scene

    s = Scene()
    s.add(make())
    s._hand_over()  # on screen the depth is not drawn, as Manim's camera drops it
    w = InWorld(make())
    w.rotate(PI / 2, UP, about_point=ORIGIN)
    s.add(w)
    with pytest.raises(ValueError, match="an InWorld of its own, placed at that depth"):
        s._hand_over()


def test_a_typeset_depth_on_an_in_world_plane_is_refused() -> None:
    from palladion.mobject import RecordedBoxes, using_measure_provider
    from palladion.text import Text
    from palladion.timeline import Scene

    with using_measure_provider(RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))):
        s = Scene()
        s.add(InWorld(Text("a").shift(OUT)))
        with pytest.raises(ValueError, match="InWorld of its own"):
            s._hand_over()


def test_a_flat_path_on_an_in_world_plane_keeps_its_node_transform_at_the_hand_over() -> None:
    # What clips and expressions act on is the node's transform: the hand-over reads the
    # depth without folding it into the points.
    from palladion import expr as X
    from palladion.timeline import Scene

    p = _line()
    before = p.points.copy()
    p.node.translation = (2.0, 0.0, 0.0)
    q = _line()
    q.node.angle = X.time()
    s = Scene()
    s.add(InWorld(p, q))
    s.to_wire()
    assert p.node.translation == (2.0, 0.0, 0.0) and np.array_equal(p._pts, before)
    assert q.node.angle is not None and np.array_equal(q._pts, before)
    r = _line()
    r.node.tween("translation", to=(1.0, 0.0, 0.0), during=(0, 1))  # clips on the core node: theirs to say
    s.add(InWorld(r))
    s._hand_over()


def test_a_clip_on_one_property_leaves_the_depth_of_the_points_and_the_bases_checked() -> None:
    # A clip says what its own property reaches; the points' depth, and the authored bases
    # beneath the clips, are still drawn flat.
    from palladion.timeline import Scene

    s = Scene()
    p = _line().shift(OUT)
    w = InWorld(p)
    w.rotate(PI / 2, UP, about_point=ORIGIN)
    p.node.tween("scale", to=(2.0, 2.0, 1.0), during=s.core.beat(1))
    s.add(w)
    with pytest.raises(ValueError, match="its depth is 1"):
        s._hand_over()
    s = Scene()
    q = _line()
    q.node.translation = (0.0, 0.0, 1.0)
    q.node.tween("scale", to=(2.0, 2.0, 1.0), during=s.core.beat(1))
    s.add(InWorld(q))
    with pytest.raises(ValueError, match="its depth is 1"):
        s._hand_over()


@pytest.mark.parametrize("vary", [
    lambda n, X: setattr(n, "scale", 1 + X.time()),  # a scale scales no depth when the points have none
    lambda n, X: setattr(n, "rotation", (0.0, 0.0, X.sin(X.time()), X.cos(X.time()))),  # a turn about Z
], ids=["scale", "turn-about-z"])
def test_a_varying_transform_that_keeps_flat_points_flat_is_handed_over(vary) -> None:
    from palladion import expr as X
    from palladion.layout import Flex
    from palladion.timeline import Scene

    p = _line()
    vary(p.node, X)
    s = Scene()
    s.add(InWorld(Flex(p)))
    s._hand_over()
    q = _line()
    q.node.rotation = (X.sin(X.time()), 0.0, 0.0, X.cos(X.time()))  # a turn out of the plane still is refused
    s.add(InWorld(q))
    with pytest.raises(ValueError, match="InWorld of its own"):
        s._hand_over()


def _surface():
    from palladion.three_d import ParametricSurface

    return ParametricSurface(lambda u, v: (u, v, 0))


@pytest.mark.parametrize("make", [
    lambda: setattr((p := _line().shift(OUT)).node, "embedding", CoreGroup.EMBEDDINGS["screen"]) or p,
    lambda: _surface().shift(OUT),
], ids=["screen-node", "surface"])
def test_a_node_that_draws_nothing_flat_on_the_plane_keeps_its_depth(make) -> None:
    # Only what the plane draws flat loses its depth: a node set to draw on screen, and a
    # surface, which is drawn in 3D, keep theirs.
    from palladion.timeline import Scene

    w = InWorld(make())
    w.rotate(PI / 2, UP, about_point=ORIGIN)
    s = Scene()
    s.add(w)
    s._hand_over()
