"""Membership (C3 AD2, Z4): one expansion rule for owners and the scene. An owner's
node follows its members through every kind of change; the scene's root follows the
families of what it was given, at `add` and at the hand-over; and a handle that
stands for no single node is refused where one node is needed."""

from __future__ import annotations

import numpy as np
import pytest

from palladion.animation import SpringTo
from palladion.layout import Flex
from palladion.mobject import Group, InWorld, VGroup, VMobject
from palladion.theme import DOWN, LEFT, ORIGIN, RIGHT, UP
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


@pytest.fixture
def pld_ir() -> str:
    """`pld-ir`, whose evaluation the spring tests read: PALLADION_PLD_IR, else this
    checkout's release build; without one they skip, unless PALLADION_REQUIRE_PLD_IR=1."""
    import os
    from pathlib import Path

    exe = os.environ.get("PALLADION_PLD_IR") or str(Path(__file__).resolve().parents[4] / "build" / "release" / "cpp"
                                                    / "ir" / "pld-ir")
    if not os.path.isfile(exe):
        if os.environ.get("PALLADION_REQUIRE_PLD_IR") == "1":
            pytest.fail("PALLADION_REQUIRE_PLD_IR=1 and no pld-ir: build it or set PALLADION_PLD_IR")
        pytest.skip("no pld-ir (build the release preset, or set PALLADION_PLD_IR)")
    return exe


def sprung_together(pld_ir: str, s: Scene, tmp_path, members: list[str]) -> None:
    """Builds and evaluates `s` and asserts that each node keyed in `members` has a writer
    of its translation and that their evaluated displacements from the start are equal
    at every frame: one shared displacement (V5's `SpringTo` of a family)."""
    import json
    import subprocess

    from palladion.animation.tests.golden import Evaluated
    from palladion.ir import schema_fb as fb

    ev = Evaluated(pld_ir, s, tmp_path)
    comp = json.loads(subprocess.run([pld_ir, "dump", str(ev.package)], capture_output=True, text=True,
                                     check=True).stdout)["composition"]
    keyed = {n.get("key"): i for i, n in enumerate(comp["nodes"])}
    written = {(t["node"], t["property"]) for t in comp["tracks"]}
    for k in members:
        assert (keyed[k], fb.PropertyId.Translation) in written, f"{k}: no writer of its translation"
    moves = [np.array([ev.prop(k, "translation", f) for f in range(len(ev.frames))]) for k in members]
    moves = [m - m[0] for m in moves]
    assert np.abs(moves[0]).max() > 0.1, "the spring moves them"
    for k, m in zip(members[1:], moves[1:], strict=True):
        np.testing.assert_allclose(m, moves[0], rtol=0, atol=1e-12, err_msg=k)


def test_a_spring_of_several_nodes_moves_them_by_one_displacement(pld_ir, tmp_path) -> None:
    """V5 builds it (`animation/spring.py`; its evidence against a single node's spring
    is `animation/tests/test_spring.py`): a collection, and a handle whose members have
    nodes of their own, move every member node by the same displacement."""
    from palladion.timeline import Sequential

    def compiled(m, members, name):
        s = Scene()
        s.add(m)
        s.timeline = Sequential(SpringTo(m, (1, 0), stiffness=100, damping=20))  # written: no family walk
        (tmp_path / name).mkdir()
        sprung_together(pld_ir, s, tmp_path / name, members)

    compiled(VGroup(tri("a"), tri("b").shift(2 * RIGHT)), ["a", "b"], "group")
    a, b = tri("a"), tri("b").shift(2 * RIGHT)
    a.add(b)
    compiled(a, ["a", "b"], "handle")
    s = Scene()
    s.add(w := InWorld(tri(), tri()))
    s.timeline = Sequential(SpringTo(w, (1, 0), stiffness=100, damping=20))
    s.to_wire()  # an owner is one node
    with pytest.raises(TypeError, match="Mobject\\(node\\)"):
        SpringTo(a.node, (1, 0), stiffness=100, damping=20)


def test_a_spring_is_checked_again_when_the_family_has_grown(pld_ir, tmp_path) -> None:
    from palladion.timeline import Sequential

    from palladion.ir.diagnostics import DiagnosticError

    a, b = tri("a"), tri("b").shift(2 * RIGHT)
    s = Scene()
    s.add(a, b)
    spring = SpringTo(a, (1, 0), stiffness=100, damping=20)
    a.add(b)  # live: the spring moves b with a, by one displacement
    s.timeline = Sequential(spring)
    sprung_together(pld_ir, s, tmp_path, ["a", "b"])
    # once the timeline has the family, a change of its members is refused at its line
    with pytest.raises(DiagnosticError, match=r"BASE_EDIT_AFTER_TIMELINE.*FadeIn\(x\)"):
        a.add(tri("c"))

def boxes():
    from palladion.mobject import RecordedBoxes

    return RecordedBoxes(default=(0.0, -0.25, 2.0, 0.75))


def test_a_typeset_added_to_a_group_that_is_an_item_is_the_layouts() -> None:
    from palladion.mobject import set_measure_provider
    from palladion.tex import MathTex

    previous = set_measure_provider(None)  # a layout item asks no provider
    try:
        eq, inner = MathTex("a+b"), VGroup()
        row = Flex(inner, key="row")
        inner.add(eq)  # live: the Flex learns of it when the tree is settled
        s = Scene()
        s.add(row, eq)  # with its owner: drawn with it, not on the root
        assert keys(s.root) == ["row"] and eq.node.parent.parent is row.node
    finally:
        set_measure_provider(previous)


@pytest.mark.parametrize("order", ["owner first", "equation first"])
def test_a_typeset_group_taken_out_of_a_layout_is_centred(order) -> None:
    from palladion.mobject import using_measure_provider
    from palladion.tex import MathTex

    with using_measure_provider(boxes()):
        eq = MathTex("a+b")
        inner = VGroup(eq)
        row = Flex(inner, tri("x"), key="row")
        s = Scene()
        s.add(*((row, eq) if order == "owner first" else (eq, row)))
        assert eq.node.parent.parent is row.node
        row.remove(inner)  # live: eq leaves the layout and is the scene's own
        s.to_wire()
        em = eq.node.style.font_size
        assert eq.node.parent is s.root and np.allclose(eq.node.translation, (-1.0 * em, -0.25 * em, 0.0))


def test_a_refused_cycle_leaves_the_tree_as_it_was() -> None:
    a = tri("a")
    inner = InWorld(a, key="in")
    outer = InWorld(inner, key="out")
    with pytest.raises(ValueError, match="cycle"):
        inner.submobjects = [outer]
    assert inner.submobjects == [a] and a.node.parent is inner.node and keys(inner.node) == ["a"]
    assert inner.node.parent is outer.node and keys(outer.node) == ["in"]


def test_a_card_says_whether_it_throws_a_shadow() -> None:
    from palladion.ir import container, schema_fb as fb

    ink, thrown, lit, dark = InWorld(tri(), key="ink"), InWorld(tri(), key="thrown", casts_shadows=True), InWorld(tri(), key="lit"), InWorld(tri(), key="dark")
    lit.node.domain = dark.node.domain = fb.RadiometricDomain.SceneReferred
    dark.casts_shadows = False
    assert [c.casts_shadows for c in (ink, thrown, lit, dark)] == [False, True, True, False]
    assert ink.copy().casts_shadows is False and thrown.copy().casts_shadows and not dark.copy().casts_shadows
    s = Scene()
    s.add(ink, thrown, lit, dark)
    nodes = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir).Composition()
    said = {n.Key(): n.CardShadow() for n in map(nodes.Nodes, range(nodes.NodesLength())) if n.Key()}
    W = fb.CardShadow
    assert [said[k] for k in (b"ink", b"thrown", b"lit", b"dark")] == [W.ByLight, W.Throws, W.ByLight, W.None_]
    s.play(ink.animate.shift(RIGHT))
    with pytest.raises(Exception, match="ink"):
        ink.casts_shadows = True


def test_an_owner_reads_what_its_node_holds() -> None:
    path = tri("p")
    inner = InWorld(path, key="in").shift(4 * RIGHT)
    outer = InWorld(inner, path, key="out")  # path's node stays the inner owner's
    assert keys(outer.node) == ["in"] and path.node.parent is inner.node
    assert np.allclose(outer.get_center(), inner.get_center()) and outer.get_center()[0] == 4.5
    assert outer.width == inner.width and outer.height == inner.height


def test_a_grouping_owner_reads_each_drawn_point_once() -> None:
    from palladion.plot import Axes

    axes = Axes(tips=False)
    base = axes.get_all_points()
    deco = VMobject().set_points_as_corners([(5, 1, 0), (6, 1, 0), (6, 2, 0)])  # eight points
    axes.x_axis.add(deco)
    pts = axes.get_all_points()
    assert len(pts) == len(base) + 8
    assert np.allclose(axes.get_center_of_mass(), np.concatenate([base, deco.points]).mean(axis=0))


@pytest.mark.parametrize("alias", ["direct", "wrapped", "doubly wrapped"])
def test_a_grouping_owner_reads_a_shared_node_through_its_rigid_owner(alias) -> None:
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Group, Owner

    class Grouping(Owner):
        RIGID = False

    path = tri("p")
    inner = InWorld(path, key="in").shift(4 * RIGHT)
    member = {"direct": path, "wrapped": Group(path), "doubly wrapped": VGroup(VGroup(path))}[alias]
    outer = Grouping(CoreGroup(type_name="Grouping"), inner, member)
    assert keys(outer.node) == ["in"]
    assert np.allclose(outer.get_center(), inner.get_center())
    for d in (UP + RIGHT, DOWN + LEFT):
        assert np.allclose(outer.get_corner(d), inner.get_corner(d))
    assert (outer.width, outer.height, outer.depth) == (inner.width, inner.height, inner.depth) == (1.0, 1.0, 0.0)
    assert len(outer.get_all_points()) == len(inner.get_all_points())
    outer.shift(UP)  # moves the shared path once, through its owner
    assert np.allclose(outer.get_center(), (4.5, 1.5, 0)) and np.allclose(path.get_center(), (4.5, 1.5, 0))  # Z4: on screen


def test_a_genuinely_empty_leaf_still_counts_as_manims_zero() -> None:
    a = tri().shift(3 * RIGHT)
    assert VGroup(a, VGroup()).width == 4.0  # Manim: the empty VGroup's extent is 0 at the origin


def test_scene_remove_takes_handles_and_their_families_off_as_in_manim() -> None:
    a, b, c, d = tri("a"), tri("b"), tri("c"), tri("d")
    s = Scene()
    s.add(a, VGroup(b, c), d)
    s.remove(a)
    assert keys(s.root) == ["b", "c", "d"] and a.node.parent is None
    s.remove(c)  # a member of an added group: the group dissolves into the rest (Manim's restructure)
    assert keys(s.root) == ["b", "d"] and c.node.parent is None
    s.remove(tri("x"))  # not on the scene: nothing happens
    assert keys(s.root) == ["b", "d"]


def test_scene_replace_keeps_the_place_at_the_top_or_inside_a_group() -> None:
    a, b, c, n, m = tri("a"), tri("b"), tri("c"), tri("n"), tri("m")
    g = VGroup(b, c)
    s = Scene()
    s.add(a, g)
    s.replace(a, n)
    assert keys(s.root) == ["n", "b", "c"] and a.node.parent is None
    s.replace(c, m)  # inside the group: the group itself changes, as in Manim
    assert list(g) == [b, m] and keys(s.root) == ["n", "b", "m"]
    with pytest.raises(ValueError, match="Could not find"):
        s.replace(tri("x"), tri("y"))
    with pytest.raises(ValueError, match="cannot be None"):
        s.replace(n, None)


def test_scene_clear_empties_the_root() -> None:
    s = Scene()
    s.add(tri("a"), VGroup(tri("b")))
    assert s.clear() is s and keys(s.root) == []


def test_an_unreferenced_owner_and_its_subtree_are_collected() -> None:
    import gc
    import weakref

    a = tri("a")
    w = InWorld(a, VGroup(tri("b")), key="w")
    refs = [weakref.ref(x) for x in (w, w.node, a, a.node)]
    del w, a
    gc.collect()
    assert all(r() is None for r in refs)


def test_a_retained_member_reads_through_its_otherwise_unbound_owner() -> None:
    import gc

    a = tri("a")
    InWorld(a).shift(3 * RIGHT)
    gc.collect()
    assert np.allclose(a.get_center(), (3.5, 0.5, 0))


def test_scene_remove_keeps_an_owner_and_takes_the_member_out_of_it() -> None:
    from palladion.layout import Flex

    a, b, c, d = tri("a"), tri("b"), tri("c"), tri("d")
    w, row = InWorld(a, b, key="w"), Flex(c, d, key="row")
    s = Scene()
    s.add(w, row)
    s.remove(a, c)
    assert keys(s.root) == ["w", "row"] and keys(w.node) == ["b"] and keys(row.node) == ["d"]
    assert w.submobjects == [b] and a.node.parent is None and c.node.parent is None
    s.to_wire()


def test_a_refused_scene_remove_leaves_every_owner_whole() -> None:
    from palladion.ir.diagnostics import DiagnosticError
    from palladion.timeline import Sequential

    a, x, b, y = tri("a"), tri("x"), tri("b"), tri("y")
    w1, w2 = InWorld(a, x, key="w1"), InWorld(b, y, key="w2")
    s = Scene()
    s.add(w1, w2)
    s.timeline = Sequential(w2.animate.shift(UP))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        s.remove(a, b)  # w1's edit comes first and succeeds; w2's is refused
    assert w1.submobjects == [a, x] and keys(w1.node) == ["a", "x"]
    assert w2.submobjects == [b, y] and keys(w2.node) == ["b", "y"]
    s.to_wire()


def test_a_failed_scene_replace_changes_nothing() -> None:
    a, b, x = tri("a"), tri("b"), tri("x")
    g = VGroup(a, x)
    s = Scene()
    s.add(g)
    Scene().add(b)  # b is on another scene
    with pytest.raises(ValueError, match="on another scene"):
        s.replace(a, b)
    assert list(g) == [a, x] and keys(s.root) == ["a", "x"] and b.node.parent is not s.root
    s.to_wire()


def test_scene_remove_of_a_nested_owner_leaves_it_whole_and_reusable() -> None:
    a, b = tri("a"), tri("b")
    child = InWorld(a, b, key="child")
    outer = InWorld(child, tri("c"), key="outer")
    s = Scene()
    s.add(outer)
    s.remove(child)
    assert keys(outer.node) == ["c"] and child.submobjects == [a, b] and keys(child.node) == ["a", "b"]
    assert child.node.parent is None
    again = Scene()
    again.add(child)
    assert keys(again.root) == ["child"]
    s.to_wire()


def test_scene_remove_through_an_alias_leaves_the_removed_branch_whole() -> None:
    p = tri("p")
    g = VGroup(p)
    child = InWorld(g, key="child")
    outer = InWorld(child, g, tri("c"), key="outer")
    s = Scene()
    s.add(outer)
    s.remove(child)
    assert list(g) == [p] and child.submobjects == [g] and keys(child.node) == ["p"]
    assert keys(outer.node) == ["c"]
    s.to_wire()


class Watching(InWorld):
    """An owner that records what `settle` tells it before the links change."""

    def __init__(self, *children, key=None, refuse=False):
        self.calls, self.undone, self.refuse = [], 0, refuse
        super().__init__(*children, key=key)

    def _members_moving(self, entering, leaving):
        # The links are still the old tree's while the owner is asked.
        assert all(h.node.parent is not self.node for h, _ in entering)
        assert all(h.node.parent is self.node for h, _ in leaving)
        self.calls.append(([(h.node.key, None if o is None else o.node.key) for h, o in entering],
                           [(h.node.key, None if o is None else o.node.key) for h, o in leaving]))
        if self.refuse:
            raise ValueError(f"{self.node.key} refuses")

        def undo():
            self.undone += 1
        return undo


def test_an_owner_is_told_what_enters_and_leaves_through_a_nested_collection() -> None:
    p = tri("p")
    g = VGroup()
    w = Watching(g, key="w")
    w.calls.clear()
    g.add(p)
    assert w.calls == [([("p", None)], [])] and p.node.parent is w.node
    g.remove(p)
    assert w.calls[1:] == [([], [("p", None)])] and p.node.parent is None


def test_a_node_moving_between_owners_names_where_it_comes_from_and_goes() -> None:
    a = tri("a")
    inner = Watching(a, key="in")
    outer = Watching(inner, VGroup(a), key="out")  # a's node is the inner owner's
    assert a.node.parent is inner.node
    inner.calls.clear(), outer.calls.clear()
    inner.remove(a)
    assert inner.calls == [([], [("a", "out")])] and outer.calls == [([("a", "in")], [])]
    assert a.node.parent is outer.node


def test_a_reorder_tells_no_owner() -> None:
    a, b = tri("a"), tri("b")
    w = Watching(a, b, key="w")
    w.calls.clear()
    w.invert()
    assert w.calls == [] and keys(w.node) == ["b", "a"]


def test_a_refusing_owner_aborts_the_settlement_and_the_others_undo() -> None:
    a = tri("a")
    inner = Watching(a, key="in", refuse=False)
    outer = Watching(inner, VGroup(a), key="out")
    inner.refuse = True  # a would leave the inner owner for the outer one
    with pytest.raises(ValueError, match="in refuses"):
        inner.remove(a)
    assert a.node.parent is inner.node and inner.submobjects == [a] and keys(inner.node) == ["a"]
    assert outer.calls[-1] == ([("a", "in")], []) and outer.undone == 1  # outermost first


def test_a_copied_owner_is_told_what_leaves_it() -> None:
    p = tri("p")
    g = VGroup(p)
    w = Watching(g, key="w")
    w2 = w.copy()
    g2 = w2.submobjects[0]
    p2 = g2.submobjects[0]
    w2.calls.clear()
    g2.remove(p2)  # a copy has its own identity, so its nodes carry no key
    assert w2.calls == [([], [(None, None)])] and w2.node.children == [] and p2.node.parent is None
    assert keys(w.node) == ["p"]


def test_an_empty_owner_entering_is_the_handle_the_hook_receives() -> None:
    g = Group()
    w = Watching(g, key="w")
    empty = InWorld(key="e")  # an empty owner: a falsy handle, whose truth must not be asked
    w.calls.clear()
    seen = []
    w._members_moving = lambda entering, leaving: seen.extend(h for h, _ in entering)
    g.add(empty)
    assert seen == [empty] and empty.node.parent is w.node


def test_a_loaded_owner_is_told_what_leaves_it() -> None:
    import pickle

    p = tri("p")
    g = VGroup(p)
    w = Watching(g, key="w")
    w2 = pickle.loads(pickle.dumps(w))
    g2 = w2.submobjects[0]
    p2 = g2.submobjects[0]
    w2.calls.clear()
    g2.remove(p2)  # p2 is no longer reached: only the owner's record names it
    assert w2.calls == [([], [("p", None)])] and p2.node.parent is None


def test_a_member_of_an_owner_round_trips_through_pickle_alone() -> None:
    import pickle

    a = tri("a")
    inner = InWorld(a, key="in")
    InWorld(inner, key="out")  # inner's node now names an owner above it: a cycle in the graph
    loaded = pickle.loads(pickle.dumps(inner))
    assert loaded.submobjects[0].node.key == "a" and loaded.submobjects[0].node.parent is loaded.node
    pair = pickle.loads(pickle.dumps((a, inner)))
    assert pair[0] is pair[1].submobjects[0]


def test_last_held_is_what_the_last_settlement_placed_not_the_pending_members() -> None:
    from palladion.mobject.membership import last_held

    a, b = tri("a"), tri("b")
    g = VGroup(a)
    w = InWorld(g, key="w")
    assert last_held(w) == [a]
    g._submobjects.append(b)  # not settled: the record stays as the last settlement left it
    assert last_held(w) == [a]
    g.add()  # a membership change settles
    assert last_held(w) == [a, b]


def test_members_now_reads_what_is_there_without_declaring() -> None:
    """`members_now`: what a handle holds now; an equation is not declared, a selection
    is not resolved, and a plain group answers its members."""
    from palladion.mobject.membership import members_now
    from palladion.mobject.typeset import using_measure_provider
    from palladion.tex import MathTex
    from palladion.tex.tests.conftest import FakeStructures

    a, b = VMobject(), VMobject()
    assert members_now(VGroup(a, b)) == [a, b]
    with using_measure_provider(FakeStructures()) as fake:
        eq = MathTex("x", "y")
        sel = eq.select_tex("y")
        assert members_now(eq) == [] and members_now(sel) == []
        assert not eq.glyphs_declared and not sel.resolved and not fake.asked
        glyphs = eq.declare_glyphs()
        assert members_now(eq) == list(eq._parts) and members_now(eq[0]) == [glyphs[0]]
        assert members_now(sel) == [] and not sel.resolved


def test_adding_a_family_restructures_what_the_scene_holds_as_manims_add() -> None:
    a, b, c = (VMobject().set_points_as_corners([ORIGIN, RIGHT]) for _ in range(3))
    s = Scene()
    s.add(a)
    g = VGroup(a, b)
    s.add(g)
    g.remove(a)  # Manim now draws only b: the earlier standalone a went with g's family
    s._hand_over()
    assert s.root.children == [b.node]
    h = VGroup(b, c)
    s.add(h, a)  # a collection on the scene holding a new handle is dissolved into its others
    s._hand_over()
    assert s.root.children == [b.node, c.node, a.node]
    g.add(a)  # g was dissolved: its later members are not the scene's
    h.remove(b)
    s._hand_over()
    assert s.root.children == [c.node, a.node]


def _path():
    return VMobject().set_points_as_corners([ORIGIN, RIGHT])


def test_an_item_assignment_into_submobjects_is_a_membership_change() -> None:
    a, b, c = _path(), _path(), _path()
    g = VGroup(a, b)
    s = Scene()
    s.add(g)
    members = g.submobjects
    members[0] = c
    assert g.submobjects == [c, b] and members == [c, b]
    assert id(g) not in a._parents and id(g) in c._parents
    s._hand_over()
    assert s.root.children == [c.node, b.node]
    del g.submobjects[0]
    g.submobjects += [a]
    assert g.submobjects == [b, a]


def test_an_append_into_an_owners_submobjects_reaches_its_node() -> None:
    a, b = _path(), _path()
    w = InWorld(a)
    w.submobjects.append(b)
    assert b.node.parent is w.node and w.node.children == [a.node, b.node]
    w.submobjects.pop(0)
    assert a.node.parent is None and w.node.children == [b.node]


def test_a_refused_in_place_edit_changes_neither_the_handle_nor_the_list(monkeypatch) -> None:
    from palladion.mobject import Group

    a, b = _path(), _path()
    g = VGroup(a)
    members = g.submobjects
    with pytest.raises(TypeError, match="Only values of type VMobject"):
        members.append(Group())
    assert members == [a] and g.submobjects == [a]
    outer = InWorld(a)
    with pytest.raises(ValueError, match="cycle"):
        a.submobjects.append(outer)  # an owner may not hold itself
    assert a.submobjects == [] and outer.submobjects == [a]

    def guard(self):  # a refusal in the membership path (as the timeline's edit guard will be)
        raise RuntimeError("refused")

    monkeypatch.setattr(VGroup, "_members_changed", guard)
    members = g.submobjects
    with pytest.raises(RuntimeError, match="refused"):
        members[0] = b
    assert members == [a] and g.submobjects == [a] and id(g) not in b._parents


def test_a_kept_reference_to_submobjects_reads_the_current_members() -> None:
    # Manim's submobjects is one list: an edit through one reference shows in another.
    import copy
    import pickle

    a, b, c = _path(), _path(), _path()
    g = VGroup(a)
    members = g.submobjects
    g.submobjects.append(b)
    members.append(c)
    assert g.submobjects == [a, b, c] and members == [a, b, c] and members is g.submobjects
    g.remove(b)
    assert members == [a, c]  # a method's change too
    k = g.copy()
    assert k.submobjects is not members and members == [a, c] and len(k.submobjects) == 2
    k.submobjects.append(_path())
    assert members == [a, c] and len(k.submobjects) == 3
    assert type(copy.copy(members)) is list and type(pickle.loads(pickle.dumps(g)).submobjects) is not list


def test_an_indexed_read_of_submobjects_does_not_copy_the_members() -> None:
    g = VGroup(*(_path() for _ in range(50)))
    assert g.submobjects is g.submobjects  # one list per handle, not a copy per read


def test_the_membership_hook_reads_the_members_it_settles() -> None:
    # A subclass's hook reads `submobjects` as the new members; one it refuses leaves the
    # view and the members as they were.
    class One(VGroup):
        def _members_changed(self) -> None:
            if len(self.submobjects) > 1:
                raise ValueError("one member")
            super()._members_changed()

    a, b = _path(), _path()
    g = One(a)
    members = g.submobjects
    with pytest.raises(ValueError, match="one member"):
        g.add(b)
    assert g.submobjects == [a] and members == [a] and g._submobjects == [a] and id(g) not in b._parents
    h = One()
    with pytest.raises(ValueError, match="one member"):
        h.add(a, b)  # the view is made inside the hook
    assert h.submobjects == [] and h._submobjects == []


def test_placed_by_layout_names_a_layout_owner_anywhere_up_the_chain() -> None:
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner
    from palladion.mobject.membership import placed_by_layout

    p, q, r, free = (VMobject().set_points_as_corners([ORIGIN, RIGHT, UP]) for _ in range(4))
    inner = Owner(CoreGroup(), p)  # a rigid owner inside a layout: its member still follows the slot
    f = Flex(inner, q)
    assert placed_by_layout(p) and placed_by_layout(inner) and placed_by_layout(q)
    assert not placed_by_layout(f) and not placed_by_layout(free)
    assert not placed_by_layout(Owner(CoreGroup(), r)[0])  # an owner that is not a layout
    assert placed_by_layout(VGroup(free, q)) and not placed_by_layout(VGroup(free))  # a collection: its members


# -- what settlement places, apart from the author's list (`Mobject._placed_members`, V8) -----------
def _placing(base):
    """A test container over `base` that lays one compound collection out as one item:
    settlement places a grouping owner of its own in the collection's place, while the
    author's list names the collection. Its map of collections to their owners is a list
    of pairs, which a copy carries through the memo; a collection that leaves its members
    has its owner released (emptied and dropped), so its nodes are free."""
    import weakref

    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner

    class GroupOwner(Owner):
        RIGID = False

    class Container(base):
        def __init__(self, *members, wrap=()):
            super().__init__(CoreGroup(type_name="Container", key="box"))
            self._wrapped = []
            for c in wrap:
                g = GroupOwner(CoreGroup(type_name="Wrap", key="wrap"), c)
                g._parents[id(self)] = weakref.ref(self)
                self._wrapped.append((c, g))
            self.add(*members)

        def _placed_members(self) -> list:
            return [next((g for c, g in self.__dict__.get("_wrapped", ()) if c is m), m) for m in self._submobjects]

        def _members_changed(self) -> None:
            super()._members_changed()
            for c, g in [p for p in self.__dict__.get("_wrapped", ()) if not any(m is p[0] for m in self._submobjects)]:
                g.remove(c)
                self._wrapped.remove((c, g))

        def _copied(self) -> None:
            super()._copied()
            for _, g in self._wrapped:
                g._parents[id(self)] = weakref.ref(self)

    return Container


def test_a_container_places_a_collection_under_an_owner_of_its_own_and_names_the_collection() -> None:
    from palladion.mobject import Owner

    table = VGroup(tri("c1"), tri("c2"))
    other = tri("o")
    box = _placing(Owner)(other, table, wrap=[table])
    (_, wrap), = box._wrapped
    s = Scene()
    s.add(box)
    assert keys(s.root) == ["box"] and keys(box.node) == ["o", "wrap"] and keys(wrap.node) == ["c1", "c2"]
    assert box.submobjects == [other, table] and box[1] is table and len(box) == 2 and list(box) == [other, table]
    late = tri("c3")
    table.add(late)  # follow: settles the container and its owner of the collection
    assert keys(box.node) == ["o", "wrap"] and keys(wrap.node) == ["c1", "c2", "c3"]
    from palladion.mobject.membership import owner_of, to_scene

    assert owner_of(late) is wrap and owner_of(wrap) is box and owner_of(box) is None
    box.shift(2 * RIGHT)  # a rigid container's transform reaches the member through the grouping owner
    (pts, _), = to_scene(late, [(late.points.copy(), (None, None, None))])
    assert np.allclose(pts, late.points + 2 * RIGHT)
    box.remove(table)
    assert box.submobjects == [other] and keys(box.node) == ["o"]
    s.add(table)  # the container released its owner of the collection: its nodes are free
    assert keys(s.root) == ["box", "c1", "c2", "c3"] and box._wrapped == []


def test_a_member_of_a_collection_a_layout_container_places_is_placed_by_layout() -> None:
    from palladion.mobject import LayoutOwner
    from palladion.mobject.membership import owner_of, placed_by_layout

    table = VGroup(tri("c1"))
    box = _placing(LayoutOwner)(table, wrap=[table])
    (_, wrap), = box._wrapped
    assert owner_of(table[0]) is wrap and owner_of(wrap) is box and placed_by_layout(table[0])


def test_a_copy_of_the_container_carries_a_copied_owner_of_the_collection() -> None:
    from palladion.mobject import Owner

    table = VGroup(tri("c1"), tri("c2"))
    box = _placing(Owner)(tri("o"), table, wrap=[table])
    (_, wrap), = box._wrapped
    new = box.copy()
    (c, g), = new._wrapped
    assert g is not wrap and c is not table and new[1] is c
    assert [n.type_name for n in new.node.children] == ["VMobject", "Wrap"]
    assert g.node.parent is new.node and [n.parent for n in g.node.children] == [g.node, g.node]
    assert {id(n) for n in g.node.children} == {id(m.node) for m in c}
    c.add(tri("c3"))  # the copy's collection settles under the copy's owner
    assert len(g.node.children) == 3
