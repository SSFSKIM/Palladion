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
