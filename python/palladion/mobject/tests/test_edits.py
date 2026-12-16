"""A base edit made after an animation of its family, which the timeline plays, is named at
the hand-over at the edit's line (`edits`, BASE_EDIT_AFTER_ITEM, a warning): it shows from the
first frame, where Manim's edit between two plays shows at that point. The scene builds; each
remedy builds with no warning, an animation never played names nothing, and a handle no item
names records nothing."""

from __future__ import annotations

import sys
import warnings

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.edits import CODE, BaseEditWarning, TypesetPaintWarning
from palladion.tex.tests.conftest import fake  # noqa: F401 (fixture)


def warned(scene) -> list:
    """The scene builds; what it names (BASE_EDIT_AFTER_ITEM), each a warning record."""
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        scene.to_wire()
    out = [w for w in got if isinstance(w.message, BaseEditWarning)]
    assert out and all(str(w.message).startswith(f"{CODE}: ") for w in out), [str(w.message) for w in got]
    return out


def clean(scene) -> None:
    """The scene builds with no BASE_EDIT_AFTER_ITEM."""
    with warnings.catch_warnings():
        warnings.simplefilter("error", BaseEditWarning)
        scene.to_wire()


def _tracked():
    """A tracker a dot follows, on a scene."""
    t = P.ValueTracker(0.0)
    d = P.Dot().shift(t.value * P.RIGHT)
    s = TL.Scene(fps=10, frame_clock="manim")
    s.add(d)
    return s, t


def test_a_value_set_between_two_animations_of_it_is_named_at_its_line() -> None:
    """The probe's first case: Manim counts 0 -> 1, resets to 0 and counts again; the reset as a
    base edit holds from the first frame, so the second count shows nothing: named."""
    s, t = _tracked()
    items = [t.animate(run_time=1, rate_func=P.linear).set_value(1)]
    here = sys._getframe().f_lineno; t.set_value(0)  # noqa: E702 - the edit and its line, on one line
    items.append(t.animate(run_time=1, rate_func=P.linear).set_value(1))
    s.timeline = TL.Sequential(*items)
    (w,) = warned(s)
    e = str(w.message)
    assert (w.filename, w.lineno) == (__file__, here), e
    assert "set_value(...) edits the base of" in e and "after the `.animate` chain at test_edits.py:" in e
    assert "before the first animation of" in e and "`mob.animate(run_time=0).set_value(...)`" in e


def test_a_member_removed_between_animations_of_its_group_is_named() -> None:
    """The probe's second case: Manim's Write(g) writes the circle, and the later FadeOut(g)
    fades the square alone; the removal as a base edit keeps Write from writing it: named."""
    sq, ci = P.Square().shift(1.5 * P.LEFT), P.Circle().shift(1.5 * P.RIGHT)
    g = P.VGroup(sq, ci)
    s = TL.Scene(fps=10, frame_clock="manim")
    items = [P.Write(g, run_time=1), P.FadeOut(ci, run_time=1)]
    here = sys._getframe().f_lineno; g.remove(ci)  # noqa: E702
    items.append(P.FadeOut(g, run_time=1))
    s.timeline = TL.Sequential(*items)
    (w,) = warned(s)
    assert (w.filename, w.lineno) == (__file__, here), str(w.message)
    assert "animate the members themselves there (`FadeOut(*rest)`" in str(w.message)


def test_each_remedy_builds_with_no_warning() -> None:
    s, t = _tracked()  # the zero-length item at that point of the timeline
    s.timeline = TL.Sequential(t.animate(run_time=1).set_value(1), t.animate(run_time=0).set_value(0),
                               t.animate(run_time=1).set_value(1))
    clean(s)
    s, t = _tracked()  # the edit before the animations are made
    t.set_value(0.5)
    s.timeline = TL.Sequential(t.animate(run_time=1).set_value(1))
    clean(s)
    sq, ci = P.Square().shift(1.5 * P.LEFT), P.Circle().shift(1.5 * P.RIGHT)  # the members themselves
    g = P.VGroup(sq, ci)
    s = TL.Scene(fps=10, frame_clock="manim")
    s.timeline = TL.Sequential(P.Write(g, run_time=1), P.FadeOut(ci, run_time=1), P.FadeOut(sq, run_time=1))
    clean(s)


def test_an_animation_never_played_names_nothing() -> None:
    s, t = _tracked()
    t.animate.set_value(3)  # made, never played
    t.set_value(0.5)
    s.timeline = TL.Sequential(TL.Wait(1))
    clean(s)


def test_named_reaches_the_members_of_a_named_group_and_the_groups_holding_a_named_member() -> None:
    sq, ci = P.Square(), P.Circle()
    g = P.VGroup(sq, ci)
    s = TL.Scene(fps=10, frame_clock="manim")
    write = P.Write(g)
    here = sys._getframe().f_lineno; sq.shift(P.UP)  # noqa: E702 - a member of the named group
    s.timeline = TL.Sequential(write)
    assert [w.lineno for w in warned(s)] == [here]
    sq, ci = P.Square(), P.Circle()
    g = P.VGroup(sq, ci)  # never named itself
    s = TL.Scene(fps=10, frame_clock="manim")
    s.add(g)
    fade = P.FadeOut(ci)
    here = sys._getframe().f_lineno; g.set_color(P.RED)  # noqa: E702 - a group holding the named member
    s.timeline = TL.Sequential(fade)
    assert [w.lineno for w in warned(s)] == [here]  # once for the line, though it edits each member


def test_a_node_write_after_an_animation_of_it_is_named_at_the_animation() -> None:
    """A write on the node goes through no handle; it is found by the paint it leaves, at the
    animation's line, the nearest one known."""
    sq = P.Square()
    s = TL.Scene(fps=10, frame_clock="manim")
    here = sys._getframe().f_lineno; write = P.Write(sq)  # noqa: E702
    sq.node.fill_color = (1.0, 0.0, 0.0)
    s.timeline = TL.Sequential(write)
    (w,) = warned(s)
    assert (w.filename, w.lineno) == (__file__, here)
    assert "has its fill_color written (`node.fill_color = ...`, now" in str(w.message)
    sq = P.Square()  # before the animation: the base, as meant
    sq.node.fill_color = (1.0, 0.0, 0.0)
    s = TL.Scene(fps=10, frame_clock="manim")
    s.timeline = TL.Sequential(P.Write(sq))
    clean(s)
    clean(s)  # a second hand-over: what the first wrote is its base


def test_an_edit_the_take_guard_refuses_is_not_named_again() -> None:
    sq = P.Square()
    s = TL.Scene(fps=10)
    s.add(sq)
    s.timeline = TL.Sequential(sq.animate.shift(P.UP))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        sq.set_color(P.RED)
    clean(s)


def test_a_handle_no_item_names_records_nothing() -> None:
    x = P.Square()
    x.shift(P.UP).set_color(P.RED)
    assert "_edits" not in x.__dict__ and "_named" not in x.__dict__
    P.FadeIn(x)
    x.shift(P.UP)
    assert len(x.__dict__["_edits"]) >= 1


def _following():
    from palladion.mobject import ValueTracker
    from palladion.tex import DecimalNumber

    s = TL.Scene()
    t = ValueTracker(1.0)
    num = DecimalNumber(1.0, num_decimal_places=2)
    num.set_value(t.get_value())  # a following number: its glyphs are declared
    s.add(num)
    return s, t, num


def _undrawn(s) -> list:
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        s.to_wire()
    return [w for w in got if isinstance(w.message, TypesetPaintWarning)]


def test_a_varying_paint_on_a_declared_typesets_node_is_named_and_its_glyph_nodes_draw_it(fake):
    """det/s02's `num.node.fill_color = (r, g, b)` on a following number: the number's own
    node draws nothing once its glyphs are declared, so the colour never shows. Named at the
    hand-over, with the glyph nodes; written there, as worded, it builds with no warning, on
    every glyph's node."""
    from palladion.expr import time

    colour = (0.5 + 0.1 * time(), 0.0, 0.0)
    s, t, num = _following()
    num.node.fill_color = colour
    s.timeline = TL.Sequential(t.animate(run_time=1.0).set_value(-1.0))
    (w,) = _undrawn(s)
    assert w.filename == __file__ and "draws nothing" in str(w.message)
    assert "`for g in mob.submobjects: g.node.fill_color = ...`" in str(w.message)
    s, t, num = _following()
    for g in num.submobjects:
        g.node.fill_color = colour
    s.timeline = TL.Sequential(t.animate(run_time=1.0).set_value(-1.0))
    assert not _undrawn(s)
    stored = [repr(g.node.base("fill_color")) for g in num.submobjects]
    assert stored and len(set(stored)) == 1 and "time" in stored[0].lower()


def test_a_constant_paint_or_an_undeclared_typesets_node_is_not_named(fake):
    from palladion.expr import time
    from palladion.tex import DecimalNumber

    s, t, num = _following()
    num.node.fill_color = (1.0, 0.0, 0.0)  # a constant: what a set_color_by_tex of every part leaves too
    s.timeline = TL.Sequential(t.animate(run_time=1.0).set_value(-1.0))
    assert not _undrawn(s)
    still = TL.Scene()
    d = DecimalNumber(1.0)  # glyphs not declared: its node draws its glyphs' paint
    d.node.fill_color = (0.5 + 0.1 * time(), 0.0, 0.0)
    still.add(d)
    still.timeline = TL.Sequential(TL.Wait(1.0))
    assert not _undrawn(still)
