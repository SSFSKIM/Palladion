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
from palladion.mobject.edits import CODE, BaseEditWarning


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


@pytest.mark.parametrize("use", ["private", "source", "drawn", "alias", "member", "fade"])
def test_only_an_offscreen_pose_used_exclusively_as_a_destination_is_not_a_base(use) -> None:
    from palladion.mobject import Mobject, edits

    a = P.VGroup(P.Square(), P.Circle())
    target = a.generate_target()
    move = P.MoveToTarget(a)
    s = TL.Scene(fps=10)
    s.add(a)
    if use == "drawn":
        s.add(target)
    elif use == "alias":
        s.add(Mobject(target[0].node))
    elif use == "member":
        s.add(target[0])
    edited = a if use == "source" else target
    edited.shift(P.UP)
    edited[1].node.fill_color = (1.0, 0.0, 0.0)
    items = [move, P.FadeIn(target)] if use == "fade" else [move]
    s.timeline = TL.Sequential(*items)
    # Test the warning before hand-over: a shared target may independently refuse to morph.
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        edits.check(s)
    messages = [str(w.message) for w in got if isinstance(w.message, BaseEditWarning)]
    if use == "private":
        assert not messages
    else:
        assert any("shift" in m for m in messages)
        assert any("fill_color" in m for m in messages)


@pytest.mark.parametrize("pose", ["move", "restore"])
@pytest.mark.parametrize("wrapper, use", [
    (wrapper, use) for wrapper in ("group", "speed", "nested")
    for use in ("private", "source", "group", "consumer") if (wrapper, use) != ("speed", "group")
])
def test_wrappers_expose_only_their_own_uses_of_a_destination(pose, wrapper, use) -> None:
    from palladion.mobject import edits

    a = P.Square()
    if pose == "move":
        target = a.generate_target()
        play = P.MoveToTarget(a)
    else:
        a.save_state()
        play, target = P.Restore(a), a.saved_state
    if wrapper != "speed":
        play = P.AnimationGroup(play, group=target if use == "group" else None)
    if wrapper != "group":
        play = P.ChangeSpeed(play, {0: 1})
    (a if use == "source" else target).shift(P.UP)
    s = TL.Scene(fps=10)
    s.add(a)
    s.timeline = TL.Sequential(play, *([P.FadeIn(target)] if use == "consumer" else []))
    with warnings.catch_warnings(record=True) as got:
        warnings.simplefilter("always")
        edits.check(s)
    assert any(isinstance(w.message, BaseEditWarning) for w in got) == (use != "private")


@pytest.mark.parametrize("effect", [P.Circumscribe, P.Flash])
def test_a_group_effects_own_operand_is_not_a_private_pose(effect) -> None:
    a = P.Square()
    target = a.generate_target()
    mark, move = effect(target), P.MoveToTarget(a)
    here = sys._getframe().f_lineno + 1
    target.shift(P.UP)
    s = TL.Scene(fps=10)
    s.add(a)
    s.timeline = TL.Sequential(mark, move)
    assert [w.lineno for w in warned(s)] == [here]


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


@pytest.mark.parametrize("prop,value,setter,given", [
    ("fill_color", (1.0, 0.0, 0.0), "set_fill(color=..., family=False)", "(1.0, 0.0, 0.0)"),
    ("stroke_color", (1.0, 0.0, 0.0), "set_stroke(color=..., family=False)", "(1.0, 0.0, 0.0)"),
    ("fill_opacity", 0.25, "set_fill(opacity=0.25, family=False)", None),
    ("stroke_opacity", 0.25, "set_stroke(opacity=0.25, family=False)", None),
    ("stroke_width", 0.06, "set_stroke(width=6, family=False)", None),
])
def test_a_node_write_names_the_setter_that_writes_that_property_and_it_builds(prop, value, setter, given) -> None:
    """The remedy of a node write is the handle setter of that property, in the setter's units:
    applied as worded it writes the node's property to the value written, and builds clean."""
    from palladion.mobject.edits import _paint

    sq = P.Square()
    s = TL.Scene(fps=10, frame_clock="manim")
    write = P.Write(sq)
    setattr(sq.node, prop, value)
    s.timeline = TL.Sequential(write)
    (w,) = warned(s)
    assert f"`mob.animate(run_time=0).{setter}`" in str(w.message), str(w.message)
    call = setter if given is None else setter.replace("...", given)
    other = P.Square()
    eval(f"other.{call}")  # noqa: S307 - the remedy's call, as worded
    assert _paint(other.node)[prop] == pytest.approx(_paint(sq.node)[prop])
    mob = P.Square()
    s = TL.Scene(fps=10, frame_clock="manim")
    s.timeline = TL.Sequential(P.Write(mob), eval(f"mob.animate(run_time=0).{call}"))  # noqa: S307
    clean(s)


def test_a_write_of_a_shapes_own_opacity_names_a_supported_alternative_that_builds() -> None:
    sq = P.Square()
    s = TL.Scene(fps=10, frame_clock="manim")
    write = P.Write(sq)
    sq.node.opacity = 0.25
    s.timeline = TL.Sequential(write)
    (w,) = warned(s)
    e = str(w.message)
    assert "no handle setter writes a shape's own opacity" in e
    assert "`mob.animate(run_time=0).set_opacity(0.25, family=False)`" in e and "`FadeOut(mob)`" in e
    assert "a fade ends at 0 or at full opacity, not at 0.25, so it draws otherwise" in e
    mob = P.Square()
    s = TL.Scene(fps=10, frame_clock="manim")
    s.timeline = TL.Sequential(P.Write(mob), mob.animate(run_time=0).set_opacity(0.25, family=False))
    clean(s)


def test_what_an_item_only_reads_is_named_too() -> None:
    """A spotlight's focus and a fade's target_position are among what the item names: an edit of
    one after the item is made shows from the first frame, before it."""
    for make, focus in ((lambda sq, d: P.FocusOn(d), P.Dot), (lambda sq, d: P.FadeIn(sq, target_position=d), P.Dot),
                        (lambda sq, d: P.FocusOn(d), lambda: P.VGroup(P.Dot()))):  # a group: a handle with no node
        sq, d = P.Square(), focus()
        s = TL.Scene(fps=10, frame_clock="manim")
        s.add(sq, d)
        item = make(sq, d)
        here = sys._getframe().f_lineno; d.shift(P.RIGHT)  # noqa: E702
        s.timeline = TL.Sequential(item)
        (w,) = warned(s)
        assert w.lineno == here
        e = str(w.message)  # it references `d`, and does not animate it
        assert "that references it was made" in e and f"before the first item that references {d!r} is made" in e, e
        assert "made to animate it" not in e


def test_a_setter_edit_is_named_once_at_its_line_and_a_later_node_write_still_at_the_item() -> None:
    sq = P.Square()
    s = TL.Scene(fps=10, frame_clock="manim")
    write = P.Write(sq)
    here = sys._getframe().f_lineno; sq.set_color(P.RED)  # noqa: E702
    s.timeline = TL.Sequential(write)
    assert [w.lineno for w in warned(s)] == [here]  # its fill and stroke are the setter's: not named again
    sq = P.Square()
    s = TL.Scene(fps=10, frame_clock="manim")
    at = sys._getframe().f_lineno; write = P.Write(sq)  # noqa: E702
    here = sys._getframe().f_lineno; sq.set_color(P.RED)  # noqa: E702
    sq.node.fill_color = (0.0, 0.0, 1.0)  # after the setter: the node's write, which it does not explain
    s.timeline = TL.Sequential(write)
    ws = warned(s)
    assert sorted(w.lineno for w in ws) == sorted([here, at]), [str(w.message) for w in ws]
    assert "has its fill_color written" in next(str(w.message) for w in ws if w.lineno == at)


def test_repeated_animations_and_resets_ask_each_item_its_family_once(monkeypatch) -> None:
    """Making N animations of a tracker, each reset after it, is read in one pass over the items."""
    from palladion.mobject import edits

    s, t = _tracked()
    items = []
    for _ in range(40):
        items.append(t.animate(run_time=0.1).set_value(1))
        t.set_value(0)
    s.timeline = TL.Sequential(*items)
    calls = [0]
    family = edits._family

    def counted(handles):
        calls[0] += 1
        return family(handles)

    monkeypatch.setattr(edits, "_family", counted)
    assert len(warned(s)) == 1  # one edit line, named once at the earliest animation
    assert calls[0] <= 5 * len(items), calls[0]  # was about N^3 / 2


def test_an_opacity_write_on_a_node_that_draws_nothing_of_its_own_names_a_fade_that_builds() -> None:
    """A core group's node paints nothing itself: no paint setter stands for its opacity, and
    the alternative named is a fade of what it holds, which builds."""
    from palladion.core import Group

    g = P.Mobject(Group(P.Square().node))
    s = TL.Scene(fps=10, frame_clock="manim")
    fade = P.FadeIn(g)
    g.node.opacity = 0.5
    s.timeline = TL.Sequential(fade)
    texts = [str(w.message) for w in warned(s)]
    assert any("draws nothing of its own" in t and "`FadeOut(mob)`" in t for t in texts), texts
    assert all("set_opacity" not in t for t in texts if "draws nothing" in t), texts
    assert any("a fade ends at 0 or at full opacity, not at 0.5, so it draws otherwise" in t for t in texts), texts
    g = P.Mobject(Group(P.Square().node))  # written to 0: a fade out ends there, and nothing is added
    s = TL.Scene(fps=10, frame_clock="manim")
    fade = P.FadeIn(g)
    g.node.opacity = 0.0
    s.timeline = TL.Sequential(fade)
    texts = [str(w.message) for w in warned(s) if "draws nothing" in str(w.message)]
    assert texts and all("a fade ends" not in t for t in texts), texts
    mob = P.Mobject(Group(P.Square().node))
    s = TL.Scene(fps=10, frame_clock="manim")
    s.timeline = TL.Sequential(P.FadeIn(mob), P.FadeOut(mob))
    clean(s)
