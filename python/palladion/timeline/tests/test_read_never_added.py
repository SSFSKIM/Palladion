"""A read of an object no scene added (`d2.always.next_to(d1, UP)`, or an updater's, of a `d1`
never added): Manim's updater reads it where it stands and never draws it, so the scene keeps
it, hidden, at its top level. Drawn as the scene with `d1` added and hidden by hand; refused
by name where it would move (it follows something) or where another scene holds it."""

from __future__ import annotations

import json
import re
import subprocess

import pytest

from palladion import DOWN, RIGHT, UP, Dot, Square, ValueTracker, VGroup, Wait  # noqa: F401
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential
from palladion.timeline.presence import ReadRefused


def _frames(pld_ir, s, name: str) -> list:
    """The overlay's draws at each frame of `s`, as `pld-ir snapshot` gives them."""
    assert pld_ir.build(s, name).returncode == 0
    out = []
    for frame in (0, 15, 29):
        r = subprocess.run([pld_ir.exe, "snapshot", str(pld_ir.tmp / f"{name}.pldn"), "--frame", str(frame)],
                           capture_output=True, text=True, check=True)
        out.append(json.loads(r.stdout)["overlay"])
    return out


def _scene(form: str, hand: bool):
    """`d2` (in a group `g` whose box `lab` reads) follows `d1`, never added; `hand`: `d1`
    added and hidden by hand, at the top level."""
    s = Scene(fps=30)
    d1 = Dot(key="d1").shift(RIGHT * 2)
    d2, sq, lab = Dot(key="d2"), Square(key="sq").shift(DOWN * 2), Dot(key="lab")
    if form == "always":
        d2.always.next_to(d1, UP)
    else:
        d2.add_updater(lambda m: m.next_to(d1, UP))
    g = VGroup(d2, sq)
    lab.always.next_to(g, UP)
    s.add(g, lab)
    if hand:  # after the others, where the kept node joins
        d1.visible = False
        s.add(d1)
    s.timeline = Sequential(Wait(1))
    return s


@pytest.mark.parametrize("form", ["always", "updater"])
def test_a_read_of_an_object_never_added_builds(form) -> None:
    _scene(form, False).to_wire()


@pytest.mark.parametrize("form", ["always", "updater"])
def test_it_draws_as_the_object_added_hidden_by_hand(form, pld_ir) -> None:
    """The kept node joins at the top level, so the box of `g`, which `lab` reads, is the one
    the hand-written scene reads: every frame's draws are equal."""
    assert _frames(pld_ir, _scene(form, False), "kept") == _frames(pld_ir, _scene(form, True), "hand")


def test_the_package_equals_the_hand_written_one_where_presence_writes_nothing_more() -> None:
    """A still scene (no timeline) of the always form: the package is the hand-written one's
    byte for byte, so nothing but the hidden node's own place differs anywhere."""
    def still(hand: bool):
        s = Scene(fps=30)
        d1 = Dot(key="d1").shift(RIGHT * 2)
        d2 = Dot(key="d2")
        d2.always.next_to(d1, UP)
        s.add(d2)
        if hand:  # after the others, where the kept node joins
            d1.visible = False
            s.add(d1)
        return s

    assert still(False).to_wire() == still(True).to_wire()


def test_an_updater_of_the_object_never_added_does_not_run(pld_ir) -> None:
    """Manim runs no updater of an object it never added: the scene reaches no handle of it,
    so its updater writes no clip, and the node kept stands where it was made."""
    def case(updated: bool):
        s = Scene(fps=30)
        d1 = Dot(key="d1").shift(RIGHT * 2)
        if updated:
            d1.add_updater(lambda m, dt: m.shift(UP * dt))
        d2 = Dot(key="d2")
        d2.always.next_to(d1, UP)
        s.add(d2)
        s.timeline = Sequential(Wait(1))
        return s

    assert _frames(pld_ir, case(True), "updated") == _frames(pld_ir, case(False), "still")


def _refused(build, match: str, site) -> str:
    with pytest.raises(ReadRefused, match=match) as info:
        build()
    e = info.value
    assert isinstance(e, DiagnosticError) and isinstance(e, ValueError) and e.code == "MANIM_FORM_UNSUPPORTED"
    assert (e.file, e.line) == tuple(site[:2])
    return str(e)


def test_a_read_of_an_object_never_added_that_follows_something_names_a_still_copy_which_builds() -> None:
    def case(remedy: bool):
        s = Scene(fps=30)
        x = Square(key="x")
        d1 = Dot(key="d1")
        still = d1.copy()  # the form as worded: a copy made before the line that makes it follow
        d1.always.next_to(x, RIGHT)
        d2 = Dot(key="d2")
        d2.always.next_to(still if remedy else d1, UP)
        s.add(x, d2)
        s.timeline = Sequential(Wait(1))
        return s, d1

    s, d1 = case(False)
    message = _refused(s.to_wire, r"this scene reads Dot 'd1', which nothing puts on screen, and Dot 'd1' holds a "
                                  r"value that follows another", d1.node.site)
    assert ("`still = mob.copy()` written before that line, and read `still` (mob being Dot 'd1')") in message
    case(True)[0].to_wire()


def test_a_read_of_an_object_another_scene_added_names_a_copy_which_builds() -> None:
    def case(remedy: bool):
        s, other = Scene(fps=30), Scene(fps=30)
        d1 = Dot(key="d1")
        other.add(d1)
        mob_copy = d1.copy()  # as worded
        d2 = Dot(key="d2")
        d2.always.next_to(mob_copy if remedy else d1, UP)
        s.add(d2)
        s.timeline = Sequential(Wait(1))
        return s, d1

    s, d1 = case(False)
    message = _refused(s.to_wire, r"this scene reads Dot 'd1', which another scene added", d1.node.site)
    assert re.search(r"make `mob_copy = mob\.copy\(\)` before the timeline and read `mob_copy` \(mob being Dot 'd1'\)",
                     message)
    case(True)[0].to_wire()


def test_a_tracker_of_another_scene_names_one_for_this_scene_which_builds() -> None:
    def case(remedy: bool):
        s, other = Scene(fps=30), Scene(fps=30)
        t = ValueTracker(2.0, key="t")
        other.add(t)
        mine = ValueTracker(t.base, key="t")  # as worded
        d = Dot(key="d")
        d.always.set_x((mine if remedy else t).get_value())
        s.add(d)
        s.timeline = Sequential(Wait(1))
        return s, t

    s, t = case(False)
    message = _refused(s.to_wire, r"this scene reads tracker 't', which is on another scene", t.node.site)
    assert "`ValueTracker(tracker.base)` before the timeline, and read that (tracker being 't')" in message
    case(True)[0].to_wire()
