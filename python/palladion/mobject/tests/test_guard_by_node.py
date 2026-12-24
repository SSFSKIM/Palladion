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

from palladion import RED, RIGHT, UP, Circle, Do, Group, ReplacementTransform, Square, Transform
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Mobject, RecordedBoxes, handle, using_measure_provider
from palladion.timeline import Scene, Sequential, Wait


def played(a, rt) -> Scene:
    s = Scene(fps=10)
    s.add(a)
    s.timeline = Sequential(rt)
    s.to_wire()
    return s


@pytest.mark.parametrize("change", [Transform, ReplacementTransform])
def test_what_a_change_of_shape_leaves_is_edited_and_animated_as_any_object(change, pld_ir, tmp_path) -> None:
    """The object that is on the screen after it, by whatever handle on its node: a base edit is refused at the author's
    line, and an animation of a collection that holds one plays."""
    from palladion.animation.tests import golden

    a, b = Square(key="a"), Circle(key="b")
    seen = a if change is Transform else b
    made = change(a, b)
    s = played(a, made)
    before = tuple(seen.node.translation)
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        Mobject(seen.node).shift(RIGHT)
    assert e.value.file == __file__ and tuple(seen.node.translation) == before
    s.timeline = Sequential(made, Group(Mobject(seen.node)).animate.set_fill(RED, opacity=1), Wait(.1))
    ev = golden.Evaluated(pld_ir.exe, s, tmp_path)
    np.testing.assert_allclose(ev.style(seen.node, -1)[:4], [*RED, 1], atol=1e-9)


def test_one_mark_on_a_node_is_enough(monkeypatch) -> None:
    """The guard looks no further where that node never was marked."""
    a = Square()
    monkeypatch.setattr(handle, "_TAKEN_NODES", weakref.WeakKeyDictionary())
    Mobject(a.node).shift(UP)
    handle.take([a], Wait(1))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        Mobject(a.node).shift(RIGHT)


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
    assert "`mob.animate.shift(...)`" in str(e.value) and "before the first animation of it is made" in str(e.value)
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
    h, a, b = Square(), Square(), Circle()
    s = Scene(fps=10)
    s.add(h, a)
    s.timeline = Sequential(h.animate.shift(UP), ReplacementTransform(a, b))
    for marked in (h, a, b):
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


def _clean(s) -> None:
    """A remedy as worded: it builds, and names nothing (BASE_EDIT_AFTER_ITEM)."""
    import warnings

    from palladion.mobject.edits import BaseEditWarning

    with warnings.catch_warnings():
        warnings.simplefilter("error", BaseEditWarning)
        s.to_wire()


def taken_square():
    h = Square()
    s = Scene(fps=10)
    s.add(h)
    first = h.animate.shift(UP)
    s.timeline = Sequential(first)
    return h, s, first


def test_a_property_assignment_names_a_remedy_that_builds() -> None:
    """Manim's attribute forms are refused as their methods are, each naming a remedy the
    author can write: the method `.animate` records, and a `Do` for what changes at once."""
    h, s, first = taken_square()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        Mobject(h.node).visible = False
    assert "`.visible = ...`" in str(e.value) and "`Do(mob.set, visible=...)`" in str(e.value)
    assert "animate.visible" not in str(e.value).split(" Fix: ")[0]
    s.timeline = Sequential(first, Do(h.set, visible=False))
    s.to_wire()

    h, s, first = taken_square()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        h.color = RED
    assert "`mob.animate.set_color(...)`" in str(e.value)
    s.timeline = Sequential(first, h.animate.set_color(RED))
    _clean(s)

    h, s, first = taken_square()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        h.z_index = 2
    body = str(e.value).split(" Fix: ")[0]  # the code's generic fix line follows the message's own
    assert "`Do(mob.set_z_index, ...)`" in body and "edit it before the first animation of it is made" in body
    s.timeline = Sequential(first, Do(h.set_z_index, 2))
    _clean(s)

    h = Square()  # the remedy both name for the start: the base, before the timeline
    h.visible, h.z_index = False, 2
    s = Scene(fps=10)
    s.add(h)
    s.timeline = Sequential(h.animate.shift(UP))
    _clean(s)


def test_a_method_that_changes_members_and_writes_a_node_is_refused_for_the_node() -> None:
    """An equation's `add` converts the incoming node's transform into its frame: a base
    write of the taken node, refused though the method changes members; before the
    timeline names the square, the same `add` passes (the remedy)."""
    with using_measure_provider(RecordedBoxes({"x": (0.0, -0.25, 1.0, 0.75)})):
        from palladion.tex import MathTex

        square = Square()
        MathTex("x").shift(RIGHT).add(Mobject(square.node))  # before the timeline names it: passes
        Scene(fps=10).timeline = Sequential(square.animate.shift(UP))

        square = Square()
        Scene(fps=10).timeline = Sequential(square.animate.shift(UP))
        before = tuple(square.node.translation)
        with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
            MathTex("x").shift(RIGHT).add(Mobject(square.node))
        assert tuple(square.node.translation) == before


def test_a_paint_property_remedy_builds_as_worded() -> None:
    h, s, first = taken_square()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        h.fill_opacity = 0.25
    assert "`mob.animate.set_fill(opacity=..., family=False)`" in str(e.value)
    s.timeline = Sequential(first, h.animate.set_fill(opacity=0.25, family=False))
    _clean(s)
    for prop, form, apply in (("stroke_opacity", "set_stroke(opacity=..., family=False)",
                               lambda m: m.animate.set_stroke(opacity=0.5, family=False)),
                              ("stroke_width", "set_stroke(width=..., family=False)",
                               lambda m: m.animate.set_stroke(width=8, family=False))):
        h, s, first = taken_square()
        with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
            setattr(h, prop, 0.5)
        assert f"`mob.animate.{form}`" in str(e.value)
        s.timeline = Sequential(first, apply(h))
        s.to_wire()


def test_the_visible_remedy_shows_an_object_at_its_moment(pld_ir, tmp_path) -> None:
    from palladion import VGroup
    from palladion.animation.tests import golden

    late, other = Square(key="late"), Square()
    s = Scene(fps=10)
    s.add(VGroup(late, other))
    late.visible = False
    s.timeline = Sequential(Wait(1), Do(late.set, visible=True), Wait(1))
    with pytest.raises(DiagnosticError, match=r"BASE_EDIT_AFTER_TIMELINE.*`Do\(mob\.set, visible=\.\.\.\)`"):
        late.visible = True
    ev = golden.Evaluated(pld_ir.exe, s, tmp_path)
    assert [ev.visible("late", f) for f in (0, 9, 10, 19)] == [False, False, True, True]


def test_a_dead_taker_leaves_no_record() -> None:
    from palladion.mobject import handle as H

    square = Square()
    for _ in range(30):
        w = Mobject(square.node)
        t = Scene(fps=10)
        t.timeline = Sequential(w.animate.shift(UP))
        del w, t
    gc.collect()
    assert all(r() is not None for r in H._TAKEN_NODES.get(square.node, []))
    s = Scene(fps=10)
    s.add(square)
    s.timeline = Sequential(square.animate.shift(UP))
    assert [r() for r in H._TAKEN_NODES[square.node]] == [square]
