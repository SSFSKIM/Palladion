"""The base-edit guard reads its marks by node as well as by handle (C3 AD2): a second
handle made on a node (`Mobject(node)`, as the SDK's own errors tell an author to wrap
one) edits what the first handle's mark protects, so the guard asks the node. A view
(`.animate`, `.live`) holds the same node and records rather than edits; a copy has its
own node and no mark; a mark never keeps a node alive."""

from __future__ import annotations

import gc
import weakref

import numpy as np
import pytest

from palladion import RED, RIGHT, UP, Circle, FadeOut, Group, ReplacementTransform, Square
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Mobject
from palladion.timeline import Scene, Sequential


def played(a, rt) -> Scene:
    s = Scene(fps=10)
    s.add(a)
    s.timeline = Sequential(rt)
    s.to_wire()  # played: the hand-over made the morph's nodes
    return s


def test_a_second_handle_on_a_read_only_node_is_refused_naming_the_owner() -> None:
    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    morph = rt.morph
    played(a, rt)
    node = morph.node
    before = tuple(node.translation)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        Mobject(node).shift(RIGHT)
    assert "ReplacementTransform 'm'" in str(e.value) and "draws a morph" in str(e.value)
    assert e.value.file == __file__
    assert tuple(node.translation) == before
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE"):
        Mobject(node).animate.shift(UP)  # refused at its first method, as on the marking handle
    morph.live.get_center()  # the remedy the message names: others read it


def test_a_handle_on_a_morphs_pair_node_is_refused() -> None:
    """The pair nodes the transform puts under its morph's group node at the hand-over
    (`m.morph.0`), after the group was marked: what the read-only handle draws. An author's edit is refused; the compile's
    clips ask the node itself (another item may write nodes held under the morph's)."""
    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    morph = rt.morph
    played(a, rt)
    (pair,) = morph.node.children
    assert pair.key == "m.morph.0"
    before = tuple(pair.translation)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        Mobject(pair).shift(RIGHT)
    assert "ReplacementTransform 'm'" in str(e.value) and e.value.file == __file__
    assert tuple(pair.translation) == before
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE"):
        Mobject(pair).animate.shift(UP)


def test_a_second_handle_on_a_taken_node_is_refused_after_the_timeline_names_it() -> None:
    h = Square()
    s = Scene(fps=10)
    s.add(h)
    Mobject(h.node).shift(RIGHT)  # before the timeline names it: the author's to edit
    assert tuple(h.node.translation)[0] == pytest.approx(1.0)
    s.timeline = Sequential(h.animate.shift(UP))
    before = tuple(h.node.translation)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        Mobject(h.node).shift(RIGHT)
    assert "Sequential" in str(e.value) or "AnimationBuilder" in str(e.value)
    assert "`mob.animate.shift(...)`" in str(e.value) and "before the timeline names it" in str(e.value)
    assert e.value.file == __file__
    assert tuple(h.node.translation) == before


def test_animate_on_the_handle_and_on_a_second_handle_records_and_builds() -> None:
    """The remedy BASE_EDIT_AFTER_TIMELINE names, applied through either handle."""
    h = Square()
    s = Scene(fps=10)
    s.add(h)
    first = h.animate.shift(UP)
    s.timeline = Sequential(first)
    again, other = h.animate.shift(RIGHT), Mobject(h.node).animate(run_time=0).shift(RIGHT)
    s.timeline = Sequential(first, again, other)
    s.to_wire()


def test_a_copy_has_its_own_node_and_no_mark() -> None:
    h = Square()
    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    morph = rt.morph
    s = Scene(fps=10)
    s.add(h, a)
    s.timeline = Sequential(h.animate.shift(UP), rt)
    for marked in (h, morph):
        c = marked.copy()
        assert c.node is not marked.node
        c.shift(RIGHT)
        Mobject(c.node).shift(RIGHT)


def test_a_mark_keeps_no_node_alive_and_reaches_no_other_scene() -> None:
    def scene_a():
        h = Square()
        s = Scene(fps=10)
        s.add(h)
        s.timeline = Sequential(h.animate.shift(UP))
        return weakref.ref(h.node)

    gone = scene_a()
    gc.collect()
    assert gone() is None
    g = Square()  # another scene's handle, edited before and after its own timeline
    s = Scene(fps=10)
    s.add(g)
    Mobject(g.node).shift(RIGHT)
    np.testing.assert_allclose(tuple(g.node.translation)[0], 1.0)


def test_a_second_handles_own_members_stay_its_own_to_change() -> None:
    """Two handles share a node, not a member list: a change of the second's members
    writes nothing of the taken node, so it passes; a write of the node does not."""
    square, label = Square(), Square()
    alias = Mobject(square.node)
    s = Scene(fps=10)
    s.add(square)
    s.timeline = Sequential(square.animate.shift(UP))
    alias.add(label)
    assert alias.submobjects == [label] and square.submobjects == [] and not square.node.children
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        alias.shift(RIGHT)
    s.to_wire()


def test_the_mark_lives_while_any_taken_handle_on_the_node_does() -> None:
    """A temporary wrapper's timeline takes the node first; a live scene then takes the
    original. Once the wrapper and its scene are collected, the live one still marks it."""
    square = Square()

    def temporary():
        w = Mobject(square.node)
        t = Scene(fps=10)
        t.timeline = Sequential(w.animate.shift(UP))
        return t, weakref.ref(w)

    t, gone = temporary()
    s = Scene(fps=10)
    s.add(square)
    s.timeline = Sequential(square.animate.shift(UP))  # while the wrapper's scene, which took the node first, lives
    del t
    gc.collect()
    assert gone() is None
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        Mobject(square.node).shift(RIGHT)


@pytest.mark.parametrize("how", ["a collection's animate", "a fade of a collection"])
def test_a_write_reaching_a_pair_node_through_a_collection_is_refused_at_the_compile(how) -> None:
    """A collection holding a handle on the morph's pair node writes the pair's clips:
    the compile refuses them at the writer's line (the transform's own clips pass)."""
    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    morph = rt.morph
    s = played(a, rt)
    (pair,) = morph.node.children
    writer = Group(Mobject(pair)).animate.set_fill(RED) if how == "a collection's animate" else FadeOut(
        Group(Mobject(pair)))
    s.timeline = Sequential(rt, writer)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        s.to_wire()
    assert "ReplacementTransform 'm'" in str(e.value) and (e.value.file, e.value.line) == writer.site


@pytest.mark.xfail(strict=True, reason="a one-pair morph nobody read draws by a standalone node, which only its "
                   "maker (morph/morphing.py, V5's) can mark read-only when it makes it")
def test_a_one_pair_morph_nobody_read_is_read_only() -> None:
    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    played(a, rt)
    ((drawn, _),) = rt.replaces()
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE"):
        Mobject(drawn.node).shift(RIGHT)


def taken_square():
    h = Square()
    s = Scene(fps=10)
    s.add(h)
    first = h.animate.shift(UP)
    s.timeline = Sequential(first)
    return h, s, first


def test_a_property_assignment_names_a_remedy_that_builds() -> None:
    """Manim's attribute forms are refused as their methods are, each naming a remedy the
    author can write: the method `.animate` records, an animation of presence for
    `visible`, and the base before the timeline where nothing records a change."""
    h, s, first = taken_square()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        Mobject(h.node).visible = False
    assert "`.visible = ...`" in str(e.value) and "`FadeOut(mob)`" in str(e.value)
    assert "animate.visible" not in str(e.value)
    s.timeline = Sequential(first, FadeOut(h))
    s.to_wire()

    h, s, first = taken_square()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        h.color = RED
    assert "`mob.animate.set_color(...)`" in str(e.value)
    s.timeline = Sequential(first, h.animate.set_color(RED))
    s.to_wire()

    h, s, first = taken_square()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        h.z_index = 2
    body = str(e.value).split(" Fix: ")[0]  # the code's generic fix line follows the message's own
    assert "set it before the timeline names it" in body and "animate" not in body

    h = Square()  # the remedy both name for the start: the base, before the timeline
    h.visible, h.z_index = False, 2
    s = Scene(fps=10)
    s.add(h)
    s.timeline = Sequential(h.animate.shift(UP))
    s.to_wire()
