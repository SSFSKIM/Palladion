"""Membership (C3 AD2, Z4): one expansion rule for owners and the scene. An owner's
node follows its members through every kind of change; the scene's root follows the
families of what it was given, at `add` and at the hand-over; and a handle that
stands for no single node is refused where one node is needed."""

from __future__ import annotations

import pytest

from palladion.animation import SpringTo
from palladion.layout import Flex
from palladion.mobject import InWorld, VGroup, VMobject
from palladion.theme import ORIGIN, RIGHT, UP
from palladion.timeline import Scene


def tri(key=None) -> VMobject:
    return VMobject(key=key).set_points_as_corners([ORIGIN, RIGHT, UP, ORIGIN])


def keys(node) -> list:
    return [n.key for n in node.children]


def test_every_change_of_an_owners_members_reaches_its_node() -> None:
    a, b, c, d = tri("a"), tri("b"), tri("c"), tri("d")
    w = InWorld(a, b, key="w")
    w.insert(0, c)
    assert keys(w.node) == ["c", "a", "b"] and c.node.parent is w.node
    w.add_to_back(d)
    assert keys(w.node) == ["d", "c", "a", "b"]
    w.invert()
    assert keys(w.node) == ["b", "a", "c", "d"]
    w.submobjects = [a, d]
    assert keys(w.node) == ["a", "d"] and b.node.parent is None and c.node.parent is None


def test_removing_one_of_two_overlapping_collections_keeps_what_the_other_holds() -> None:
    a, b, c = tri("a"), tri("b"), tri("c")
    first, second = VGroup(a, b), VGroup(b, c)
    w = InWorld(first, second, key="w")
    assert keys(w.node) == ["a", "b", "c"]
    w.remove(first)
    assert keys(w.node) == ["b", "c"] and a.node.parent is None and b.node.parent is w.node


def test_a_refused_member_leaves_the_owner_as_it_was() -> None:
    a, b = tri("a"), tri("b")
    w, other = InWorld(a, key="w"), InWorld(b, key="o")
    with pytest.raises(ValueError, match="member of InWorld 'o'"):
        w.add(VGroup(b))
    assert w.submobjects == [a] and keys(w.node) == ["a"] and b.node.parent is other.node


def test_a_collection_among_an_owners_members_stays_live() -> None:
    a, b = tri("a"), tri("b")
    inner = VGroup(a)
    w = InWorld(inner, key="w")
    inner.add(b)  # Manim's family is live: b is now in w's family
    s = Scene()
    s.add(w)
    s.to_wire()
    assert keys(w.node) == ["a", "b"]


def test_the_scene_takes_an_owners_member_only_with_its_owner() -> None:
    item, other = tri("i"), tri("x")
    row = Flex(item, key="row")
    with pytest.raises(ValueError, match="member of Flex 'row'"):
        Scene().add(VGroup(item, other))
    with pytest.raises(ValueError, match="member of Flex 'row'"):
        Scene().add(item)
    s = Scene()
    s.add(row, VGroup(item, other))  # it comes with its owner, which is added with it
    assert keys(s.root) == ["row", "x"] and item.node.parent is row.node
    s.add(VGroup(item))  # its owner is on the scene already
    assert keys(s.root) == ["row", "x"]
    with pytest.raises(ValueError, match="on another scene"):
        Scene().add(row)
    with pytest.raises(ValueError, match="give it to the InWorld before"):
        InWorld(other)


def test_adding_again_moves_to_the_top_as_in_manim() -> None:
    a, b = tri("a"), tri("b")
    s = Scene()
    s.add(a, b)
    s.add(a)
    assert keys(s.root) == ["b", "a"]


def test_the_scene_follows_families_changed_after_add() -> None:
    a, b, c = tri("a"), tri("b"), tri("c")
    g = VGroup(a, b)
    s = Scene()
    s.add(g)
    a.add(c)
    g.remove(b)
    s.to_wire()
    assert keys(s.root) == ["a", "c"] and b.node.parent is None


def test_a_spring_moves_one_node() -> None:
    a, b = tri("a"), tri("b")
    with pytest.raises(TypeError, match="VGroup has no node"):
        SpringTo(VGroup(a, b), (1, 0), stiffness=100, damping=20)
    a.add(b)
    with pytest.raises(TypeError, match="would stay behind"):
        SpringTo(a, (1, 0), stiffness=100, damping=20)
    SpringTo(InWorld(tri(), tri()), (1, 0), stiffness=100, damping=20)  # an owner carries its members
