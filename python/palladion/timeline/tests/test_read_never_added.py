"""A read of an object no scene added (`d2.always.next_to(d1, UP)`, or an updater's, of a `d1`
never added): Manim's updater reads it where it stands and never draws it, so the scene keeps
it, hidden, at its top level. Drawn as the scene with `d1` added and hidden by hand; refused
by name where it would move (it follows something) or where another scene holds it."""

from __future__ import annotations

import json
import re
import subprocess

import pytest

from palladion import (DOWN, RED, RIGHT, UP, AnimationGroup, Circle, ComplexValueTracker, Dot,  # noqa: F401
                       LaggedStart, Square, TransformFromCopy, ValueTracker, VGroup, Wait)
from palladion.animation.updaters import UpdaterRefused
from palladion.core.tests.layout_stage import assert_built
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential
from palladion.timeline.presence import ReadRefused


def _frames(pld_ir, s, name: str, frames=(0, 15, 29)) -> list:
    """The overlay's draws at each of `frames` of `s`, as `pld-ir snapshot` gives them."""
    assert_built(pld_ir.build(s, name))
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
    assert_built(pld_ir.build(_scene(form, False)))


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


def test_an_updater_of_the_object_never_added_does_not_run_under_manims_clock(pld_ir) -> None:
    """Manim runs no updater of an object it never added: the scene reaches no handle of it,
    so its updater writes no clip, and the node kept stands where it was made."""
    def case(updated: bool):
        s = Scene(fps=30, frame_clock="manim")
        d1 = Dot(key="d1").shift(RIGHT * 2)
        if updated:
            d1.add_updater(lambda m, dt: m.shift(UP * dt))
        d2 = Dot(key="d2")
        d2.always.next_to(d1, UP)
        s.add(d2)
        s.timeline = Sequential(Wait(1))
        return s

    assert _frames(pld_ir, case(True), "updated") == _frames(pld_ir, case(False), "still")


def _dot(add):
    d1 = Dot(key="d1")
    d1.add_updater(lambda m, dt: m.shift(UP * dt))
    d2 = Dot(key="d2")
    d2.always.next_to(d1, UP)
    return [d2, *([d1.set_opacity(0)] if add else [])]


def _tracker(add):
    gone = ValueTracker(0)
    gone.add_updater(lambda m, dt: m.increment_value(2 * dt))
    return [Dot((gone.value, 0, 0)), *([gone] if add else [])]


def _through_another(add):
    gone, twice = ValueTracker(0), ValueTracker(0)
    gone.add_updater(lambda m: m.set_value(1))
    twice.set_value(2 * gone.value)
    return [Dot((twice.value, 0, 0)), *([gone] if add else [])]


def _copied(add):
    made = ValueTracker(3)
    made.add_updater(lambda m, dt: m.increment_value(dt))
    gone = made.copy()
    return [Dot((gone.value, 0, 0)), *([gone] if add else [])]


def _group(add):
    pair = VGroup(Dot(key="a"), Dot(key="b").shift(RIGHT))
    pair.add_updater(lambda m, dt: m.shift(UP * dt))
    return [Dot(key="c").move_to(pair[1].live.get_center()), *([pair.set_opacity(0)] if add else [])]


@pytest.mark.parametrize("form, says", [
    (_dot, r"d1 never runs.*reads d1 .*it stands still.*`scene\.add\(d1\)`.*set_opacity\(0\)"),
    (_tracker, r"gone never runs.*its value stays 0 for the whole film.*`scene\.add\(gone\)` before the first play$"),
    (_through_another, r"`scene\.add\(gone\)`"), (_copied, r"the copy of made never runs.*stays 3"), (_group, r"`scene\.add\(pair\)`")])
def test_an_updater_read_that_never_runs_is_refused_with_its_line_and_the_line_to_write(form, says) -> None:
    """The scene puts a tracker it reads on itself, so nothing else would say that this one,
    which its updater should move, is still for the whole film."""
    def scene(add: bool):
        s = Scene(fps=30)
        s.add(*form(add))
        s.timeline = Sequential(Wait(1))
        return s

    with pytest.raises(UpdaterRefused, match=r"test_read_never_added\.py:\d+: this updater of .*" + says):
        scene(False).to_wire()
    if form is not _group:  # (a group's updater asks the runner for two builds)
        scene(True).to_wire()


def test_an_updater_taken_off_or_read_by_nothing_is_not_refused() -> None:
    s, off, unread = Scene(fps=30), ValueTracker(0), ValueTracker(0)
    for t in (off, unread):
        t.add_updater(lambda m, dt: m.increment_value(dt))
    off.clear_updaters()
    s.add(Dot((off.value, 0, 0)))
    s.timeline = Sequential(Wait(1))
    s.to_wire()


def _refused(build, match: str, site) -> str:
    with pytest.raises(ReadRefused, match=match) as info:
        build()
    e = info.value
    assert isinstance(e, DiagnosticError) and isinstance(e, ValueError) and e.code == "MANIM_FORM_UNSUPPORTED"
    assert (e.file, e.line) == tuple(site[:2])
    return str(e)


def _reads_following(remedy: bool, change: str = "shift", hand: bool = False):
    """`d2` reads `d1`, never added, which follows `x`; the timeline changes `x` (`change`: shifts it, fills
    it, or waits). `remedy`: `.always` left out of the line that places `d1`, as worded; `hand`: that, and
    `d1` added hidden by hand."""
    s = Scene(fps=30)
    x = Square(key="x")
    d1 = Dot(key="d1")
    if remedy or hand:
        d1.next_to(x, RIGHT)
    else:
        d1.always.next_to(x, RIGHT)
    d2 = Dot(key="d2")
    d2.always.next_to(d1, UP)
    s.add(x, d2)
    if hand:  # after the others, where the kept node joins
        d1.visible = False
        s.add(d1)
    s.timeline = Sequential({"shift": x.animate.shift(UP), "fill": x.animate.set_fill(RED, opacity=0.5),
                             "wait": Wait(1)}[change])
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
    still = _frames(pld_ir, _reads_following(True, "wait")[0], "still")

    def draws(frames):
        return [{d["entity"]: d for st in f["steps"] for d in st.get("draws", [])} for f in frames]

    for a, b in zip(draws(moved), draws(still), strict=True):
        assert a.keys() == b.keys() and len(a) == 2  # `x` and `d2`; `d1` is never drawn
    differ = {e for a, b in zip(draws(moved), draws(still), strict=True) for e in a if a[e] != b[e]}
    assert len(differ) == 1  # `x`'s alone


@pytest.mark.parametrize("change", ["wait", "fill"])
def test_a_read_of_an_object_never_added_that_follows_what_stands_still_draws_as_placed_by_hand(change,
                                                                                               pld_ir) -> None:
    """`x` never moves (it waits, or only its fill changes: no layout reads paint), so `d1` kept off answers
    as Manim's does: nothing is refused (AD14), and each frame is the one with `d1` placed by hand."""
    assert (_frames(pld_ir, _reads_following(False, change)[0], "kept")
            == _frames(pld_ir, _reads_following(False, change, hand=True)[0], "hand"))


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
    assert_built(pld_ir.build(case(True)[0]))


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
    assert_built(pld_ir.build(case(True)[0]))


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


def test_a_morph_from_an_object_never_added_that_follows_a_tracker_made_of_another_names_the_number_meant(
        pld_ir) -> None:
    """`t`'s base is `u`'s value, an expression: `t.base` would follow `u` too, so the refusal asks for the
    number meant there, and the morph starts from it (each frame as with that number by hand)."""
    def case(value: str):
        s = Scene(fps=30)
        u = ValueTracker(1.5, key="u")
        t = ValueTracker(u.get_value(), key="t")
        dot = Dot(point=(t.get_value() if value == "read" else 1.5, 0, 0), key="dot")
        s.add(u)
        s.timeline = Sequential(u.animate.set_value(3.0), TransformFromCopy(dot, Circle(key="target").shift(DOWN * 2)))
        return s, dot

    s, dot = case("read")
    message = _refused(s.to_wire, r"this scene morphs from Dot 'dot', which nothing puts on screen, and Dot 'dot' "
                                  r"holds a value that follows tracker 't', which changes", dot.node.site)
    assert message.split(" Fix:")[0].endswith(
        "then takes: the number it should hold there in place of `tracker.get_value()` (tracker being 't', whose "
        "base is itself an expression)") and "tracker.base" not in message
    assert_built(pld_ir.build(case("number")[0]))  # as worded: 1.5, the number meant where it is made


@pytest.mark.parametrize("reader", [False, True], ids=["source", "read through it"])
@pytest.mark.parametrize("form", ["constructor", "always"])
def test_a_morph_from_an_object_never_added_that_reads_a_tracker_nothing_moves_builds(form, reader, pld_ir) -> None:
    """A tracker no clip animates answers its base throughout: the source kept off stands where Manim's
    does, so nothing is refused (AD14), and each frame is the one with the number by hand."""
    assert (_frames(pld_ir, _morph_from(form, "get_value", moving=False, reader=reader)[0], "read", MORPH_FRAMES)
            == _frames(pld_ir, _morph_from(form, "number", moving=False, reader=reader)[0], "number", MORPH_FRAMES))


def test_a_morph_from_an_object_never_added_that_follows_time_names_a_number_which_builds(pld_ir) -> None:
    from palladion import expr as X

    def case(remedy: bool):
        s = Scene(fps=30)
        dot = Dot(key="dot")
        dot.set_x(0.0 if remedy else X.time())
        s.timeline = Sequential(Wait(1), TransformFromCopy(dot, Circle(key="target")))
        return s, dot

    s, dot = case(False)
    message = _refused(s.to_wire, r"this scene morphs from Dot 'dot', which nothing puts on screen, and Dot 'dot' "
                                  r"holds a value that follows time:",
                       dot.node.site)
    assert message.split(" Fix:")[0].endswith("then takes: a number in place of the expression")
    assert_built(pld_ir.build(case(True)[0]))





def _follows_a_member(remedy: bool, check, case: str = "pose") -> None:
    """`dot`, never added, placed by `.always` next to a member `b` of a row whose layout varies (`case`: a pose
    spreads the row; a pose grows a row nested beside `b`; the row's gap follows time, with the row on the
    scene, never added (kept off, hidden, for the read of `b`), or with `b` shifted by a clip first); `remedy`:
    the point written as numbers, as worded. `check(scene, dot)` runs with the row's layout recorded where
    Python reads one (a gap that is an expression has none)."""
    from contextlib import nullcontext

    from palladion import expr as X
    from palladion.layout import Flex
    from palladion.layout.measure import RecordedLayout, layout_request
    from palladion.layout.tests.test_vocabulary import rect
    from palladion.mobject import using_measure_provider

    a, b = rect(key="a"), rect(key="b")
    if case == "nested":
        inner = Flex(a, rect(key="a2"), gap=0.3, key="inner")
        row = Flex(inner, b, gap=0.2, key="row")
        grown = inner
        boxes = [(-1.75, -0.5, 1.75, 0.5, 0, 0, -0.5), (-1.75, -0.5, 0.55, 0.5, -0.6, 0, -0.5),
                 (-1.75, -0.5, -0.75, 0.5, -1.25, 0, -0.5), (-0.45, -0.5, 0.55, 0.5, 0.05, 0, -0.5),
                 (0.75, -0.5, 1.75, 0.5, 1.25, 0, -0.5)]
    else:
        row = Flex(a, b, gap=0.3 + 0.1 * X.time() if case.startswith("time") else 0.3, key="row")
        grown = row
        boxes = [(-1.15, -0.5, 1.15, 0.5, 0, 0, -0.5), (-1.15, -0.5, -0.15, 0.5, -0.65, 0, -0.5),
                 (0.15, -0.5, 1.15, 0.5, 0.65, 0, -0.5)]
    timed = case.startswith("time")
    recorded = nullcontext() if timed else using_measure_provider(RecordedLayout({layout_request(row): boxes}))
    with recorded:
        s = Scene(fps=30)
        dot = Dot(key="dot")
        if remedy:
            dot.move_to((0.65, 1.0, 0))
        else:
            dot.always.next_to(b, UP)
        if case != "time, never added":
            s.add(row)
        first = (b.animate.shift(UP * 0.5) if case == "time, b shifted" else Wait(1) if timed
                 else grown.animate.layout(gap=0.8))
        s.timeline = Sequential(first, TransformFromCopy(dot, Circle(key="target")))
        check(s, dot)


LAYOUT_CASES = ["pose", "nested", "time", "time, never added", "time, b shifted"]


@pytest.mark.parametrize("case", LAYOUT_CASES)
def test_a_morph_from_an_object_never_added_that_follows_what_a_layout_may_move_names_the_point_which_builds(
        case, pld_ir) -> None:
    """A layout moves what it places without a clip (a pose of the row, or of a row nested beside the member;
    a gap that follows time), and Python reads no layout that varies: the refusal names the point written as
    numbers. A row never added is kept for the read of `b` and laid out all the same, so it is asked once
    every kept tree is on the scene; a clip of `b` met first hides no layout behind it. pld-ir runs no layout
    stage, so a scene a pose lays out is refused at the close for that alone (`layout_stage`)."""
    def refused(s, dot) -> None:
        message = _refused(s.to_wire, r"this scene morphs from Dot 'dot', which nothing puts on screen, and Dot "
                                      r"'dot' holds a value that follows VMobject 'b', which a layout places and may "
                                      r"move", dot.node.site)
        assert message.split(" Fix:")[0].endswith(
            "then takes: `mob.move_to((x, y, 0))` in place of the call that places it by other (`mob.always.f(other, "
            "...)`, or one reading `other.live`), x and y the point it should stand at (mob being Dot 'dot', other "
            "being VMobject 'b')")

    def built(s, dot) -> None:
        assert_built(pld_ir.build(s), None if case.startswith("time") else "pose")

    _follows_a_member(False, refused, case)
    _follows_a_member(True, built, case)


@pytest.mark.parametrize("read", ["avoider", "obstacle"])
def test_a_morph_from_an_object_never_added_in_a_scene_that_avoids_counts_an_obstacles_fade(read, pld_ir) -> None:
    """An obstacle's footprint is what its fill and stroke opacity show, and an avoider is placed by it, so where
    a node avoids, a fade is not paint alone: a source reading the avoider (a layout places it: the point as
    numbers) or the fading obstacle itself (the method without `.always`) is refused, and each remedy builds
    (pld-ir runs no layout stage, so the avoider is refused at the close for that alone)."""
    def case(remedy: bool):
        s = Scene(fps=30)
        x = Square(key="x")
        label = Dot(key="label").shift(RIGHT * 2)
        label.node.set_avoid([(2, 0), (2, 2)], [x.node], clearance=0.1)
        dot = Dot(key="dot")
        other = label if read == "avoider" else x
        if not remedy:
            dot.always.next_to(other, UP)
        elif read == "avoider":
            dot.move_to((2.0, 1.0, 0))
        else:
            dot.next_to(other, UP)
        s.add(x, label)
        s.timeline = Sequential(x.animate.set_fill(opacity=0.0), TransformFromCopy(dot, Circle(key="target")))
        return s, dot

    s, dot = case(False)
    if read == "avoider":
        what, form = "Dot 'label', which a layout places and may move", "`mob.move_to((x, y, 0))` in place of"
    else:
        what, form = "Square 'x', which changes", "`mob.f(...)` in place of `mob.always.f(...)`"
    message = _refused(s.to_wire, r"this scene morphs from Dot 'dot', which nothing puts on screen, and Dot 'dot' "
                                  rf"holds a value that follows {re.escape(what)}", dot.node.site)
    assert form in message
    assert_built(pld_ir.build(case(True)[0]), "avoid")


def _never_added_layout(remedy: bool, case: str):
    """A row never added whose own layout varies (`case`: its gap follows time, read through its member `b` by
    an added `d2`, or `b` morphed from; or `label`, never added, avoids `x`, read by `d2`). `remedy`: that layout
    made fixed where its node is made, as worded (the gap the number it holds then; the avoid left out).
    Returns the scene, the reader (or the source) and what the refusal names: the node read and the one
    whose layout varies."""
    from contextlib import nullcontext

    from palladion import expr as X
    from palladion.layout import Flex
    from palladion.layout.measure import RecordedLayout, layout_request
    from palladion.layout.tests.test_vocabulary import rect
    from palladion.mobject import using_measure_provider

    s = Scene(fps=30)
    if case == "avoid":
        x, label, d2 = Square(key="x"), Dot(key="label").shift(RIGHT * 2), Dot(key="d2")
        if not remedy:
            label.node.set_avoid([(2, 0), (2, 2)], [x.node], clearance=0.1)
        d2.always.next_to(label, UP)
        s.add(x, d2)
        s.timeline = Sequential(Wait(1))
        return s, d2, label, label
    a, b = rect(key="a"), rect(key="b")
    row = Flex(a, b, gap=0.3 if remedy else 0.3 + 0.1 * X.time(), key="row")
    boxes = [(-1.15, -0.5, 1.15, 0.5, 0, 0, -0.5), (-1.15, -0.5, -0.15, 0.5, -0.65, 0, -0.5),
             (0.15, -0.5, 1.15, 0.5, 0.65, 0, -0.5)]
    with using_measure_provider(RecordedLayout({layout_request(row): boxes})) if remedy else nullcontext():
        if case == "morph":  # from the member: a container has no points to morph
            s.timeline = Sequential(Wait(1), TransformFromCopy(b, Circle(key="target").shift(DOWN * 2)))
            return s, b, b, row
        d2 = Dot(key="d2")
        d2.always.next_to(b, UP)
        s.add(d2)
        s.timeline = Sequential(Wait(1))
        return s, d2, b, row


@pytest.mark.parametrize("case", ["read", "morph", "avoid"])
def test_a_tree_kept_off_whose_own_layout_varies_names_that_layout_fixed_where_it_is_made(case, pld_ir) -> None:
    """Manim never lays out again an object it never added: a row it never adds stands as made, and so does
    the member a reader follows. Kept off here, the build would lay it out at every frame, so a layout of its
    own that varies is refused, at the reader's line (a morph's source, at its own), naming that layout made
    fixed where its node is made; written so, it builds, and the reader stands still (each frame the same)."""
    s, reader, read, laid = _never_added_layout(False, case)
    verb = "morphs from" if case == "morph" else "reads"
    held = "" if read is laid else f", which {_name_of(laid)} lays out"
    why, fix = {"avoid": ("it avoids, and the layout stage places it by its obstacles",
                          "leave out its avoid (its `set_avoid(...)`)")}.get(
        case, ("its gap is an expression", "`gap=` the number it holds when it is made, in place of the expression"))
    site = laid.node.site
    message = _refused(s.to_wire, re.escape(f"this scene {verb} {_name_of(read)}, which nothing puts on screen{held}, "
                                            f"and the layout of {_name_of(laid)} varies ({why})"), reader.node.site)
    assert message.split(" Fix:")[0].endswith(
        f": Manim never lays out again an object it never added, so {_name_of(read)} stands where that layout put it "
        f"when made, and kept off here it would move. Fix that layout where {_name_of(laid)} is made, at "
        f"{site[0]}:{site[1]}, which every read of it then takes: {fix}"), message
    frames = _frames(pld_ir, _never_added_layout(True, case)[0], "fixed")  # built as worded
    if case != "morph":  # `d2`, which reads it, is drawn standing throughout
        assert frames[0] == frames[1] == frames[2] and frames[0]["steps"][0].get("draws"), frames[0]


def _name_of(handle) -> str:
    n = handle.node
    return n.type_name if n.key is None else f"{n.type_name} {n.key!r}"
