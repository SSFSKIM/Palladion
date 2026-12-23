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

from palladion import RED, RIGHT, UP, Circle, FadeIn, FadeOut, Group, ReplacementTransform, Square
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import Mobject, RecordedBoxes, handle, using_measure_provider
from palladion.timeline import Scene, Sequential, Wait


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
    s = played(a, rt)
    node = morph.node
    before = tuple(node.translation)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        Mobject(node).shift(RIGHT)
    assert "ReplacementTransform 'm'" in str(e.value) and "draws a morph" in str(e.value)
    assert e.value.file == __file__
    assert tuple(node.translation) == before
    writer = Mobject(node).animate.shift(UP)  # recorded: its clip is the compile's to refuse
    s.timeline = Sequential(rt, writer)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        s.to_wire()
    assert (e.value.file, e.value.line) == writer.site
    morph.live.get_center()  # the remedy the message names: others read it


@pytest.mark.parametrize(("mark", "code"), [
    (lambda a, by: handle.read_only(a, owner=by, why="it is drawn"), "READ_ONLY_HANDLE"),
    (lambda a, by: handle.take([a], by), "BASE_EDIT_AFTER_TIMELINE"),
])
def test_one_mark_on_a_node_is_enough(monkeypatch, mark, code) -> None:
    """The guard looks no further where that node never was marked."""
    a = Square()
    monkeypatch.setattr(handle, "_TAKEN_NODES", weakref.WeakKeyDictionary())
    monkeypatch.setattr(handle, "_READ_ONLY_NODES", weakref.WeakKeyDictionary())
    Mobject(a.node).shift(UP)
    mark(a, Wait(1))
    with pytest.raises(DiagnosticError, match=code):
        Mobject(a.node).shift(RIGHT)


def test_a_handle_on_a_morphs_pair_node_is_refused() -> None:
    """The pair nodes the transform puts under its morph's group node at the hand-over
    (`m.morph.0`), each marked read-only with the transform as owner: a base edit through
    a handle on one is refused at the author's line, a clip at the compile."""
    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    morph = rt.morph
    s = played(a, rt)
    (pair,) = morph.node.children
    assert pair.key == "m.morph.0"
    before = tuple(pair.translation)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        Mobject(pair).shift(RIGHT)
    assert "ReplacementTransform 'm'" in str(e.value) and e.value.file == __file__
    assert tuple(pair.translation) == before
    writer = Mobject(pair).animate.set_fill(RED)
    s.timeline = Sequential(rt, writer)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        s.to_wire()
    assert (e.value.file, e.value.line) == writer.site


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


def test_a_one_pair_morph_nobody_read_is_read_only() -> None:
    """A one-pair morph whose `morph` nobody read draws by a standalone node, made at the
    hand-over (`rt.replaces()` reaches it): marked read-only where it is made."""
    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    played(a, rt)
    ((drawn, _),) = rt.replaces()
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE"):
        Mobject(drawn.node).shift(RIGHT)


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
    _clean(s)

    h, s, first = taken_square()
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        h.z_index = 2
    body = str(e.value).split(" Fix: ")[0]  # the code's generic fix line follows the message's own
    assert "set it before the first animation of it is made" in body and "animate" not in body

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


@pytest.mark.parametrize("introduce", ["FadeIn", "Add"])
def test_the_visible_remedy_shows_an_object_that_appears_later(introduce, pld_ir, tmp_path) -> None:
    """An object in the initial `scene.add` (through a group) is on screen from the
    start; hiding it there is refused, naming the remedy: leave it out of the initial
    add and introduce it where it comes on. As worded, it is off screen before its
    introduction and on screen after."""
    from palladion import Add, VGroup
    from palladion.animation.tests import golden

    late, other = Square(), Square()
    s = Scene(fps=10)
    s.add(VGroup(late, other))
    late.visible = False  # hidden in the base, meant to come on with its introduction: it never does
    s.timeline = Sequential(Wait(1), FadeIn(late) if introduce == "FadeIn" else Add(late), Wait(1))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE") as e:
        late.visible = True
    body = str(e.value).split(" Fix: ")[0]
    assert "leave it out of the scene's initial `scene.add`" in body and f"`{introduce}(mob)`" in body

    late, other = Square(), Square()
    late.node.key = "late"
    s = Scene(fps=10)
    s.add(other)  # the remedy: not in the initial add, introduced where it comes on
    s.timeline = Sequential(Wait(1), FadeIn(late) if introduce == "FadeIn" else Add(late), Wait(1))
    ev = golden.Evaluated(pld_ir.exe, s, tmp_path)
    assert not ev.visible("late", 0) and not ev.visible("late", 5) and ev.visible("late", 19)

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


@pytest.mark.parametrize("pairs", ["one pair", "two pairs"])
def test_a_matching_transform_writes_its_morph_as_its_own(pairs, pld_ir, tmp_path) -> None:
    """A matching transform writes its inner morph's clips (`morph_progress`) itself, and
    its morph's nodes are marked with it as their owner: read-only to everyone else but
    not to it, whether one pair draws by a standalone node or several by a group's."""
    from palladion import TransformMatchingShapes, VGroup
    from palladion.animation.tests import golden

    if pairs == "one pair":
        source, target, drawn = Square(), Square(side_length=2.0), "m.morph"
    else:
        source, target, drawn = (VGroup(Square(), Circle()), VGroup(Square(side_length=2.0), Circle(radius=2.0)),
                                 "m.morph.0")
    s = Scene(fps=30)
    s.add(source)
    s.timeline = Sequential(TransformMatchingShapes(source, target, key="m"), Wait(1 / 30))
    ev = golden.Evaluated(pld_ir.exe, s, tmp_path)
    assert ev.visible(drawn, 15)


def test_a_foreign_clip_on_a_pair_node_is_refused_whatever_the_owner_holds() -> None:
    """A pair node is its transform's to write: another item's clip on it is refused at
    the writer's line, though the transform holds a stale `_held_at` naming that writer
    (no state an owner keeps grants a write)."""
    from palladion.timeline.animation import Animation, Change

    class Nudge(Animation):
        def changes(self):
            return [Change(self.mobjects[0].node, "translation", lambda p, cur: (cur[0], cur[1] + p, cur[2]))]

    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    played(a, rt)
    ((drawn, _),) = rt.replaces()
    writer = Nudge(Mobject(drawn.node), key="nudge")
    rt._held_at = writer  # stale: rt is not played here, so nothing plans it again
    s = Scene(fps=10)
    s.add(Square())
    s.timeline = Sequential(writer)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE") as e:
        s.to_wire()
    assert "ReplacementTransform 'm'" in str(e.value) and (e.value.file, e.value.line) == writer.site


def test_a_member_added_to_a_one_pair_morphs_drawn_handle_is_refused() -> None:
    """The handle a one-pair transform draws by (`rt.replaces()`) is its own, read only:
    adding a member to it is refused, as adding one to `rt.morph` is."""
    a = Square()
    rt = ReplacementTransform(a, Circle(), key="m")
    played(a, rt)
    ((drawn, _),) = rt.replaces()
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE"):
        drawn.add(Square())


def test_a_one_pair_morphs_drawn_handle_kept_alone_stays_read_only() -> None:
    """The mark lives on the handle that draws the pair: kept alone, with nothing else of
    its scene held, a base edit of it is still refused (a mark on a wrapper the transform
    held would go when the transform is collected)."""
    def kept():
        a = Square()
        rt = ReplacementTransform(a, Circle(), key="m")
        played(a, rt)
        return rt.replaces()[0][0]  # the source, which its timeline took, goes with the scene

    drawn = kept()
    gc.collect()
    before = tuple(drawn.node.translation)
    with pytest.raises(DiagnosticError, match="READ_ONLY_HANDLE"):
        drawn.shift(RIGHT)
    assert tuple(drawn.node.translation) == before


def test_the_owner_of_a_read_only_node_is_found_once_it_is_marked() -> None:
    a, b = Square(), Square()
    assert handle.read_only_node(a.node) is None
    handle.read_only(a, owner=Wait(1), why="it is drawn")
    assert handle.read_only_node(a.node) is a and handle.read_only_node(b.node) is None
