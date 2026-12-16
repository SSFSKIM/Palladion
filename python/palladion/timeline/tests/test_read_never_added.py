"""A read of an object no scene added (`d2.always.next_to(d1, UP)`, or an updater's, of a `d1`
never added): Manim's updater reads it where it stands and never draws it, so the scene keeps
it, hidden, at its top level. Drawn as the scene with `d1` added and hidden by hand; refused
by name where it would move (it follows something) or where another scene holds it."""

from __future__ import annotations

import json
import re
import subprocess

import pytest

from palladion import (DOWN, RIGHT, UP, AnimationGroup, Circle, ComplexValueTracker, Dot,  # noqa: F401
                       LaggedStart, Square, TransformFromCopy, ValueTracker, VGroup, Wait)
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential
from palladion.timeline.presence import ReadRefused


def _frames(pld_ir, s, name: str, frames=(0, 15, 29)) -> list:
    """The overlay's draws at each of `frames` of `s`, as `pld-ir snapshot` gives them."""
    r = pld_ir.build(s, name)
    assert r.returncode == 0, r.stderr or r.stdout
    out = []
    for frame in frames:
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
def test_a_read_of_an_object_never_added_builds(form, pld_ir) -> None:
    r = pld_ir.build(_scene(form, False))
    assert r.returncode == 0, r.stderr or r.stdout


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


def _reads_following(remedy: bool, moves: bool = True):
    """`d2` reads `d1`, never added, which follows `x`, which the timeline moves (with `moves`); `remedy`:
    `.always` left out of the line that places `d1`, as worded."""
    s = Scene(fps=30)
    x = Square(key="x")
    d1 = Dot(key="d1")
    if remedy:
        d1.next_to(x, RIGHT)
    else:
        d1.always.next_to(x, RIGHT)
    d2 = Dot(key="d2")
    d2.always.next_to(d1, UP)
    s.add(x, d2)
    s.timeline = Sequential(x.animate.shift(UP) if moves else Wait(1))
    return s, d1


def test_a_read_of_an_object_never_added_that_follows_something_that_moves_names_its_line_with_numbers(pld_ir) -> None:
    """Manim's `d1.always.next_to(x, RIGHT)` places a `d1` it never adds once, at that line: written without
    `.always`, the scene builds, and `d2`, which reads it, stands still while `x` moves (every draw but `x`'s
    is the one where `x` stays)."""
    s, d1 = _reads_following(False)
    message = _refused(s.to_wire, r"this scene reads Dot 'd1', which nothing puts on screen, and Dot 'd1' holds a "
                                  r"value that follows Square 'x', which changes", d1.node.site)
    assert ("Write those values as numbers where Dot 'd1' is made or placed, which every morph from it and read of "
            "it then takes: `mob.f(...)` in place of `mob.always.f(...)`, and `other` in place of `other.live` (mob "
            "being Dot 'd1', other being Square 'x')") in message
    moved = _frames(pld_ir, _reads_following(True)[0], "moved")
    still = _frames(pld_ir, _reads_following(True, moves=False)[0], "still")

    def draws(frames):
        return [{d["entity"]: d for st in f["steps"] for d in st.get("draws", [])} for f in frames]

    for a, b in zip(draws(moved), draws(still), strict=True):
        assert a.keys() == b.keys() and len(a) == 2  # `x` and `d2`; `d1` is never drawn
    differ = {e for a, b in zip(draws(moved), draws(still), strict=True) for e in a if a[e] != b[e]}
    assert len(differ) == 1  # `x`'s alone


def test_a_read_of_an_object_never_added_that_follows_what_stands_still_builds(pld_ir) -> None:
    """`x` never moves, so `d1` kept off answers as Manim's does: nothing is refused (AD14)."""
    r = pld_ir.build(_reads_following(False, moves=False)[0])
    assert r.returncode == 0, r.stderr or r.stdout


def test_a_read_of_an_object_another_scene_added_names_a_copy_which_builds(pld_ir) -> None:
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
    r = pld_ir.build(case(True)[0])
    assert r.returncode == 0, r.stderr or r.stdout


class _Made(ValueTracker):
    """A tracker whose constructor takes what no copy could give it again."""

    def __init__(self, low, high):
        super().__init__((low + high) / 2, key="m")


@pytest.mark.parametrize("cls", ["ValueTracker", "ComplexValueTracker", "subclass"])
def test_a_tracker_of_another_scene_names_its_copy_which_builds(cls, pld_ir) -> None:
    """`tracker.copy()` keeps the class and the base, and calls no constructor (a subclass's takes other
    arguments)."""
    def case(remedy: bool):
        s, other = Scene(fps=30), Scene(fps=30)
        t = {"ValueTracker": lambda: ValueTracker(2.0, key="t"), "ComplexValueTracker":
             lambda: ComplexValueTracker(1 + 2j, key="t"), "subclass": lambda: _Made(1.0, 3.0)}[cls]()
        other.add(t)
        other.timeline = Sequential(t.animate.set_value(5.0))
        tracker = t
        mine = tracker.copy()  # as worded
        assert type(mine) is type(t) and mine.base == t.base
        d = Dot(key="d")
        value = (mine if remedy else t).get_value()
        d.always.set_x(value.imag if cls == "ComplexValueTracker" else value)
        s.add(d)
        s.timeline = Sequential(Wait(1))
        return s, t

    s, t = case(False)
    key = t.node.key
    message = _refused(s.to_wire, rf"this scene reads tracker '{key}', which is on another scene", t.node.site)
    assert f"`mine = tracker.copy()` before the timeline, and read `mine` (tracker being '{key}')" in message
    r = pld_ir.build(case(True)[0])
    assert r.returncode == 0, r.stderr or r.stdout


def _morph_from(form: str, value: str, *, moving: bool = True, reader: bool = False, wrap: str = "none"):
    """`dot`, never added, made or placed from tracker `t` (`form`: in its constructor, or by `.always`); a
    TransformFromCopy morphs from it (a label reading it too, with `reader`). `value`: the tracker read as
    the author wrote it (`get_value`), its `base` as worded, or the number by hand; `moving`: the timeline
    moves `t` first."""
    s = Scene(fps=30)
    t = ValueTracker(1.5, key="t")
    x = {"get_value": lambda: t.get_value(), "base": lambda: t.base, "number": lambda: 1.5}[value]()
    if form == "constructor":
        dot = Dot(point=(x, 0, 0), key="dot")
    else:
        dot = Dot(key="dot")
        dot.always.set_x(x)
    target = Circle(key="target").shift(DOWN * 2)
    label = Dot(key="label")
    if reader:
        label.always.next_to(dot, UP)
    morph = TransformFromCopy(dot, target)
    played = {"none": morph, "group": AnimationGroup(morph), "lagged": LaggedStart(morph, Wait(0.5), lag_ratio=0.5)}
    s.add(t, label)
    s.timeline = Sequential(t.animate.set_value(3.0) if moving else Wait(1), played[wrap])
    return s, dot


MORPH_FRAMES = (30, 38, 45, 59)  # the morph's first frame, and on


@pytest.mark.parametrize("wrap", ["none", "group", "lagged"])
@pytest.mark.parametrize("reader", [False, True], ids=["source", "read through it"])
@pytest.mark.parametrize("form", ["constructor", "always"])
def test_a_morph_from_an_object_never_added_that_follows_a_moving_tracker_names_its_base_which_builds(
        form, reader, wrap, pld_ir) -> None:
    """The kept source is the bake's (`_keep_copied_sources`): one that follows a tracker the timeline moves
    would move where Manim's, never updated, keeps the value its line read. Written with the tracker's base,
    it is made at that number: the morph starts from there (each frame as with the number by hand), and a
    label reading it reads it there."""
    s, dot = _morph_from(form, "get_value", reader=reader, wrap=wrap)
    message = _refused(s.to_wire, r"this scene morphs from Dot 'dot', which nothing puts on screen, and Dot 'dot' "
                                  r"holds a value that follows tracker 't', which changes", dot.node.site)
    assert ("Write those values as numbers where Dot 'dot' is made or placed, which every morph from it and read of "
            "it then takes: `tracker.base` in place of `tracker.get_value()` (tracker being 't')") in message
    assert (_frames(pld_ir, _morph_from(form, "base", reader=reader, wrap=wrap)[0], "base", MORPH_FRAMES)
            == _frames(pld_ir, _morph_from(form, "number", reader=reader, wrap=wrap)[0], "number", MORPH_FRAMES))


@pytest.mark.parametrize("reader", [False, True], ids=["source", "read through it"])
@pytest.mark.parametrize("form", ["constructor", "always"])
def test_a_morph_from_an_object_never_added_that_reads_a_tracker_nothing_moves_builds(form, reader, pld_ir) -> None:
    """A tracker no clip animates answers its base throughout: the source kept off stands where Manim's
    does, so nothing is refused (AD14), and each frame is the one with the number by hand."""
    assert (_frames(pld_ir, _morph_from(form, "get_value", moving=False, reader=reader)[0], "read", MORPH_FRAMES)
            == _frames(pld_ir, _morph_from(form, "number", moving=False, reader=reader)[0], "number", MORPH_FRAMES))


@pytest.mark.parametrize("leaf", ["time", "runtime input"])
def test_a_morph_from_an_object_never_added_that_follows_time_or_an_input_names_a_number_which_builds(
        leaf, pld_ir) -> None:
    from palladion import expr as X

    def case(remedy: bool):
        s = Scene(fps=30)
        dot = Dot(key="dot")
        dot.set_x(0.0 if remedy else X.time() if leaf == "time" else s.core.runtime_input("k", 0.5))
        s.timeline = Sequential(Wait(1), TransformFromCopy(dot, Circle(key="target")))
        return s, dot

    s, dot = case(False)
    message = _refused(s.to_wire, rf"this scene morphs from Dot 'dot', which nothing puts on screen, and Dot 'dot' "
                                  rf"holds a value that follows {'time' if leaf == 'time' else 'a runtime input'}:",
                       dot.node.site)
    assert message.split(" Fix:")[0].endswith("then takes: a number in place of the expression")
    r = pld_ir.build(case(True)[0])
    assert r.returncode == 0, r.stderr or r.stdout




def _follows_a_member(remedy: bool, check) -> None:
    """`dot`, never added, placed by `.always` next to a member of a row that a layout pose spreads (`remedy`:
    `.always` left out, as worded); `check(scene, dot)` runs with the row's layout recorded."""
    from palladion.layout import Flex
    from palladion.layout.measure import RecordedLayout, layout_request
    from palladion.layout.tests.test_vocabulary import rect
    from palladion.mobject import using_measure_provider

    a, b = rect(key="a"), rect(key="b")
    row = Flex(a, b, gap=0.3, key="row")
    boxes = [(-1.15, -0.5, 1.15, 0.5, 0, 0, -0.5), (-1.15, -0.5, -0.15, 0.5, -0.65, 0, -0.5),
             (0.15, -0.5, 1.15, 0.5, 0.65, 0, -0.5)]
    with using_measure_provider(RecordedLayout({layout_request(row): boxes})):
        s = Scene(fps=30)
        dot = Dot(key="dot")
        if remedy:
            dot.next_to(b, UP)
        else:
            dot.always.next_to(b, UP)
        s.add(row)
        s.timeline = Sequential(row.animate.layout(gap=0.8), TransformFromCopy(dot, Circle(key="target")))
        check(s, dot)


def test_a_morph_from_an_object_never_added_that_follows_what_a_layout_pose_moves_names_its_line_which_builds(
        pld_ir) -> None:
    """A pose moves the row's members without a clip: what reads one changes too. pld-ir runs no layout stage,
    so the pose's row is refused at the close alone, past every check (as `test_avoid` reads it)."""
    def refused(s, dot) -> None:
        message = _refused(s.to_wire, r"this scene morphs from Dot 'dot', which nothing puts on screen, and Dot "
                                      r"'dot' holds a value that follows VMobject 'b', which changes", dot.node.site)
        assert "`mob.f(...)` in place of `mob.always.f(...)`" in message

    def built(s, dot) -> None:
        r = pld_ir.build(s)
        assert r.returncode == 0 or ("is placed by the layout stage (a declared pose with sets lays it out)" in
                                     r.stderr and len(r.stderr.strip().splitlines()) == 1), r.stderr

    _follows_a_member(False, refused)
    _follows_a_member(True, built)
