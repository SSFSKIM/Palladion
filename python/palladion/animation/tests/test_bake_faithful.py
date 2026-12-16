"""The bake's calls and call environment against the release's (M1's page, sections 1a and
4): each scene here is one the bake once built to a frame other than Manim's, or one it
built where a refusal stood. Each is now built as Manim draws it or refused by name, beside
a nearby scene that builds.

The loop reads the build's solve, and the built package is evaluated frame by frame
(`golden.Evaluated`): both need `pld-ir`."""

from __future__ import annotations

import copy
import functools
import pickle
import random
from types import SimpleNamespace

import numpy as np
import pytest

from palladion import Add, AddUpdater, ClearUpdaters, Dot, RemoveUpdater, ResumeUpdating, SuspendUpdating, VGroup, VMobject
from palladion.animation import bake
from palladion.animation.do import Do
from palladion.animation.schedule import BODY_RESUME
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

from . import golden
from .test_bake import _Fixed, baked, bounce_updater, dot, scene

FPS = 10
# the code of the bake's refusal of a read that varies with time
ANIMATED_READ = "BAKE_ANIMATED_READ"


def xs(got, key="translation"):
    """The samples of the scene's one baked track of `key`, component 0."""
    (t,) = [t for t in got.tracks if t.prop == key]
    return t.frames, [v[0] for v in t.values]


def shift_right(m, dt):
    m.shift(C.RIGHT * dt)


# -- the scene's lists: an updater runs only while its object is on them -------------------------

def test_an_updater_of_an_object_not_yet_on_the_scene_is_not_called(pld_ir, tmp_path):
    """Manim calls no updater of an object off the scene's lists: removed before the object
    comes on, the updater never runs, and the object enters where it was made."""
    d = dot("d")

    def to_three(m):
        m.set_x(3.0)

    d.add_updater(to_three)
    s = Scene(fps=FPS)
    s.timeline = Sequential(Wait(1), RemoveUpdater(d, to_three), Add(d, run_time=1))
    with bake.forced(s):
        got = baked(s)
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert got.tracks == ()
    assert [ev.prop("d", "translation", k)[0] for k in (10, 15, 20)] == [0.0, 0.0, 0.0]


def test_the_same_updater_of_an_object_on_the_scene_runs(pld_ir, tmp_path):
    d = dot("d")

    def to_three(m):
        m.set_x(3.0)

    d.add_updater(to_three)
    s = scene(d, timeline=Sequential(Wait(1), RemoveUpdater(d, to_three), Wait(1)))
    with bake.forced(s):
        got = baked(s)
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert xs(got) == ((0, 10), [3.0] * 11)
    assert [ev.prop("d", "translation", k)[0] for k in (0, 10, 20)] == [3.0, 3.0, 3.0]


def test_an_updater_runs_from_the_frame_its_object_comes_on(pld_ir):
    """An object that comes on partway through its updater's window is stepped from there:
    the release's stateful count starts where the object enters."""
    st = SimpleNamespace(k=0)

    def count(m):
        st.k += 1
        m.set_x(0.1 * st.k)

    d = dot("d")
    d.add_updater(count)
    s = Scene(fps=FPS)
    s.timeline = Sequential(Wait(0.3), Add(d), Wait(0.3))
    with bake.forced(s):
        got = baked(s)
    frames, values = xs(got)
    assert frames[0] == 3 and values[0] == pytest.approx(0.1)


def test_a_removal_and_reattachment_at_one_point_stay_two_windows_cut_to_the_lists(pld_ir):
    """An off-scene object's updater removed and attached again at one point: two attachment
    windows, each cut to the lists, so the updater first runs where the object comes on, its
    stateful count starting there (never over the span before it, as one merged window cut
    to nothing would give)."""
    st = SimpleNamespace(k=0)

    def count(m):
        st.k += 1
        m.set_x(0.1 * st.k)

    d = dot("d")
    d.add_updater(count)
    s = Scene(fps=FPS)
    s.timeline = Sequential(Wait(0.2), RemoveUpdater(d, count), AddUpdater(d, count), Wait(0.2), Add(d), Wait(0.2))
    with bake.forced(s):
        got = baked(s)
    frames, values = xs(got)
    assert frames == (4, 6) and values == pytest.approx([0.1, 0.2, 0.3])


# -- an ancestor whose own updating is suspended -------------------------------------------------

_BLOCKED = (r"is under VGroup\(<Dot key='c'>\), whose own updating the suspend_updating at test_bake_faithful\.py:\d+ leaves "
            r"suspended: Manim's update of VGroup\(<Dot key='c'>\) returns before it reaches <Dot key='c'>")


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_an_updater_under_an_ancestor_suspended_alone_is_refused(pld_ir, clock):
    c = dot("c")
    a = VGroup(c)
    c.add_updater(shift_right)
    a.suspend_updating(recursive=False)
    s = Scene(fps=FPS, frame_clock=clock)
    s.add(a)
    s.timeline = Sequential(Wait(0.3))
    with bake.forced(s), pytest.raises(UpdaterRefused, match=_BLOCKED):
        bake.record(s)


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_a_suspend_updating_item_on_an_ancestor_alone_is_refused(pld_ir, clock):
    c = dot("c")
    a = VGroup(c)
    c.add_updater(shift_right)
    s = Scene(fps=FPS, frame_clock=clock)
    s.add(a)
    s.timeline = Sequential(Wait(0.1), SuspendUpdating(a, recursive=False), Wait(0.2))
    with bake.forced(s), pytest.raises(UpdaterRefused, match=r"SuspendUpdating\(VGroup\(<Dot key='c'>\)\) at test_bake_faithful"
                                                             r"\.py:\d+ suspends VGroup\(<Dot key='c'>\)'s own updating alone, "
                                                             r"and <Dot key='c'> under it has an updater"):
        bake.record(s)


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_the_family_suspended_together_builds(pld_ir, clock):
    c = dot("c")
    a = VGroup(c)
    c.add_updater(shift_right)
    a.suspend_updating()
    s = Scene(fps=FPS, frame_clock=clock)
    s.add(a)
    s.timeline = Sequential(Wait(0.3))
    with bake.forced(s):
        got = baked(s)
        s.to_wire()
    assert got.tracks == ()


# -- a working value across two windows -------------------------------------------------------------

def _two_windows(gap):
    d = dot("d")
    d.add_updater(shift_right)
    s = scene(d, timeline=Sequential(Wait(0.2), RemoveUpdater(d, shift_right), Wait(0.1), gap(d),
                                     AddUpdater(d, shift_right), Wait(0.2)))
    return s


def test_a_relative_step_after_an_animation_of_its_property_between_windows_is_refused(pld_ir):
    s = _two_windows(lambda d: d.animate(run_time=0.2).shift(C.RIGHT))
    with bake.forced(s), pytest.raises(DiagnosticError, match=ANIMATED_READ):
        bake.record(s)


def test_the_same_windows_around_an_animation_of_another_property_build(pld_ir, tmp_path):
    s = _two_windows(lambda d: d.animate(run_time=0.2).set_fill(opacity=0.2))
    with bake.forced(s):
        got = baked(s)
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    xt = sorted((t.frames, [v[0] for v in t.values]) for t in got.tracks if t.prop == "translation")
    assert [f for f, _ in xt] == [(0, 2), (5, 7)]
    assert xt[0][1] == pytest.approx([0.0, 0.1, 0.2]) and xt[1][1] == pytest.approx([0.2, 0.3, 0.4])
    assert ev.prop("d", "translation", 7)[0] == pytest.approx(0.4)


def test_a_second_window_an_animation_of_its_property_overlaps_is_refused(pld_ir):
    d = dot("d")
    d.add_updater(shift_right)
    s = scene(d, timeline=Sequential(Wait(0.2), RemoveUpdater(d, shift_right), Wait(0.1),
                                     AddUpdater(d, shift_right), d.animate(run_time=0.2).shift(C.UP)))
    # the .animate holds d within the updater's second window: the hold's refusal, or the two writers'
    with bake.forced(s), pytest.raises(UpdaterRefused, match="two writers of one property in one frame|suspends it "
                                                             "within its window: a bake does not step around a hold"):
        bake.record(s)


def test_an_animation_beginning_at_the_frame_of_an_updaters_last_step_is_two_writers(pld_ir):
    """The updater's last call of its window is that frame's step, not the end of the item
    before (after-loop or finish), so the .animate beginning there writes the same frame."""
    d = dot("d")
    d.add_updater(shift_right)
    s = scene(d, timeline=Sequential(Wait(0.2), RemoveUpdater(d, shift_right), d.animate(run_time=0.2).shift(C.UP)))
    with bake.forced(s), pytest.raises(UpdaterRefused, match="two writers of one property in one frame"):
        bake.record(s)


# -- the author's objects: state, saved methods, identity ---------------------------------------

def test_a_list_kept_on_the_object_is_the_objects_own(pld_ir):
    d = dot("d")
    d.history = []
    alias = d.history

    def step(m, dt):
        m.history.append(dt)
        m.set_x(float(len(m.history)))

    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    got = baked(s)
    assert xs(got) == ((0, 3), [1.0, 2.0, 3.0, 4.0])
    assert d.history is alias and len(alias) == 4


def test_a_private_number_rebound_on_the_object_is_kept(pld_ir):
    d = dot("d")
    d._age = 0

    def step(m):
        m._age += 1
        m.set_x(float(m._age))

    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with bake.forced(s):
        got = baked(s)
    assert xs(got) == ((0, 3), [1.0, 2.0, 3.0, 4.0])
    assert d._age == 4


def test_a_getter_saved_before_the_timeline_reads_the_frame(pld_ir):
    d = dot("d")
    read = d.get_fill_opacity

    def halve(m):
        m.set_fill(opacity=read() / 2)

    d.add_updater(halve)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with bake.forced(s):
        got = baked(s)
    assert xs(got, "fill_opacity") == ((0, 3), [0.5, 0.25, 0.125, 0.0625])


def test_a_getter_saved_before_the_timeline_reads_the_current_source():
    d = dot("d")
    read = d.get_fill_opacity

    def halve(m):
        m.set_fill(opacity=read() / 2)

    writes = bake.Builder(_Fixed({("d", "fill_opacity"): (0.8,)})).call(d, [(halve, None)], 0)
    assert writes[(id(d.node), "fill_opacity")][1] == (0.4,)


def test_the_getter_called_on_the_object_reads_the_source():
    d = dot("d")

    def halve(m):
        m.set_fill(opacity=d.get_fill_opacity() / 2)

    writes = bake.Builder(_Fixed({("d", "fill_opacity"): (0.8,)})).call(d, [(halve, None)], 0)
    assert writes[(id(d.node), "fill_opacity")][1] == (0.4,)


def test_the_getter_called_on_the_object_builds(pld_ir, tmp_path):
    d = dot("d")

    def halve(m):
        m.set_fill(opacity=d.get_fill_opacity() / 2)

    d.add_updater(halve)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with bake.forced(s):
        got = baked(s)
    assert xs(got, "fill_opacity") == ((0, 3), [0.5, 0.25, 0.125, 0.0625])


def test_the_argument_is_the_object_itself(pld_ir):
    d = dot("d")

    def place(m):
        m.set_x(1.0 if m is d else -1.0)

    d.add_updater(place)
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s):
        got = baked(s)
    assert xs(got) == ((0, 2), [1.0, 1.0, 1.0])


def test_a_step_that_reaches_its_objects_node_through_a_captured_name_is_refused(pld_ir):
    d = dot("d")

    def move(m):
        d.node.translation = (1.0, 0.0, 0.0)

    d.add_updater(move)
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s), pytest.raises(UpdaterRefused, match=r"writes translation of Dot\['d'\] while it steps, "
                                                             r"which reaches the node behind the object"):
        bake.record(s)


# -- the calls Manim makes once, at an item's instant -----------------------------------------------

def _stateful():
    st = SimpleNamespace(k=0)

    def count(m):
        st.k += 1
        m.set_x(0.1 * st.k)

    return count


_CALL_UPDATER = (r"AddUpdater\(<Dot key='d'>, count, call_updater=True\) at test_bake_faithful\.py:\d+: Manim calls "
                 r"the updater count once when it is attached, a zero step between two plays, which the default "
                 r"clock does not make\. Write AddUpdater\(<Dot key='d'>, count\) without call_updater=True\.$")


def test_call_updater_on_the_default_clock_is_refused_in_a_bake_scene(pld_ir):
    d = dot("d")
    count = _stateful()
    s = scene(d, timeline=Sequential(Wait(0.2), AddUpdater(d, count, call_updater=True), Wait(0.2)))
    with pytest.raises(UpdaterRefused, match=_CALL_UPDATER):
        bake.record(s)


def test_call_updater_on_the_default_clock_is_refused_beside_a_do(pld_ir):
    d = dot("d")
    count = _stateful()
    s = scene(d, timeline=Sequential(Wait(0.2), AddUpdater(d, count, call_updater=True), Do(lambda: None),
                                     Wait(0.2)))
    with pytest.raises(UpdaterRefused, match=_CALL_UPDATER):
        bake.record(s)


def test_the_item_without_call_updater_bakes(pld_ir):
    d = dot("d")
    count = _stateful()
    s = scene(d, timeline=Sequential(Wait(0.2), AddUpdater(d, count), Wait(0.2)))
    got = baked(s)
    assert xs(got) == ((2, 4), pytest.approx([0.1, 0.2, 0.3]))


_NO_FRAMES = (r"AddUpdater\(<Dot key='d'>, to_three, call_updater=True\) at test_bake_faithful\.py:\d+: Manim calls "
              r"the updater to_three once there, at frame 2, and it runs no frame of its own after that call \(it "
              r"is removed or suspended first\), so a bake has no samples to hold what the call writes\.")


def _to_three(m):
    m.set_x(3.0)


_to_three.__name__ = "to_three"


def test_call_updater_with_no_frames_of_its_own_on_the_frame_clock_is_refused(pld_ir):
    d = dot("d")
    d.add_updater(_stateful())
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    s.timeline = Sequential(Wait(0.2), AddUpdater(d, _to_three, call_updater=True), RemoveUpdater(d, _to_three),
                            Wait(0.2))
    with bake.forced(s), pytest.raises(UpdaterRefused, match=_NO_FRAMES):
        bake.record(s)


def test_a_second_attachment_called_at_the_join_and_then_cleared_is_refused(pld_ir):
    """A function attached twice at one instant, the second time with its call, then cleared and
    attached once again: Manim calls it there as its second attachment, which no run holds (the
    run after holds one attachment). The bake has no samples for that call: refused by name."""
    d = dot("d")
    d.add_updater(_stateful())
    count = _stateful()
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    s.timeline = Sequential(Wait(0.2), AddUpdater(d, count), AddUpdater(d, count, call_updater=True),
                            ClearUpdaters(d), AddUpdater(d, count), Wait(0.2))
    with bake.forced(s), pytest.raises(UpdaterRefused, match=r"AddUpdater\(<Dot key='d'>, count, "
                                                             r"call_updater=True\) at test_bake_faithful\.py:\d+: "
                                                             r"Manim calls the updater count once there, at frame 2"):
        bake.record(s)


def _one_right(m):
    m.shift(C.RIGHT)


_one_right.__name__ = "one_right"


def test_a_call_made_at_the_line_and_left_uncovered_does_not_cancel_a_later_resumes_call(pld_ir, tmp_path):
    """Before the timeline, a function attached, attached again with its call, cleared and
    attached once more: the call is made at the line, and no run holds it (the run holds one
    attachment). The timeline's later `ResumeUpdating(d)` calls the same function, and the bake
    makes that call: the line's call is known by its event, so it cancels no other call. The
    bounce dot does not trace, so the scene bakes, with the bake on as an author has it.

    CE 0.20.1 at 10 fps on the same script: 10 calls of the updater, at t = 0 (the call at the
    line), 0, 0, 0.1, 0.2, 0.2 (the resume), 0.2, 0.2, 0.3 and 0.4; its four frames draw d at
    x = 3, 4, 8 and 9 (without the resume's call: 3, 4, 7, 8)."""
    d, e = dot("d"), dot("e", 1.0)
    d.add_updater(_one_right)
    d.add_updater(_one_right, call_updater=True)
    d.clear_updaters()
    d.add_updater(_one_right)
    e.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e)
    s.timeline = Sequential(Wait(0.2), ResumeUpdating(d), Wait(0.2))
    line = d.get_x()  # the call at the line moved d's points; the bake's calls move its translation
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [line + ev.prop("d", "translation", k)[0] for k in range(4)] == pytest.approx([3.0, 4.0, 8.0, 9.0])


class _Helper:
    def right(self, m):
        m.shift(C.RIGHT)


def test_a_line_call_of_a_bound_method_is_not_made_again_for_an_equal_method_attached_later(pld_ir, tmp_path):
    """Each attribute lookup of `helper.right` makes an equal but distinct bound method: the line's
    `call_updater=True` call is its own attachment's, and the timeline's `AddUpdater(..., index=0)`
    of an equal method, placed before it in Manim's list, is another. The bake knows the line's
    call by that object, not by an equal one, so it does not make it again.

    CE 0.20.1 at 10 fps on the same script draws d at x = 5 and 7 (the line's call, then the wait's
    entry and first frame, each calling both)."""
    helper = _Helper()
    d, e = dot("d"), dot("e", 1.0)
    d.add_updater(helper.right, call_updater=True)
    e.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e)
    s.timeline = Sequential(AddUpdater(d, helper.right, index=0), Wait(0.2))
    line = d.get_x()  # the call at the line moved d's points; the bake's calls move its translation
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [line + ev.prop("d", "translation", k)[0] for k in range(2)] == pytest.approx([5.0, 7.0])


def test_call_updater_while_suspended_on_the_frame_clock_is_refused(pld_ir):
    d = dot("d")
    d.add_updater(_stateful())
    d.suspend_updating()
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    s.timeline = Sequential(Wait(0.2), AddUpdater(d, _to_three, call_updater=True), Wait(0.2))
    with bake.forced(s), pytest.raises(UpdaterRefused, match=_NO_FRAMES):
        bake.record(s)


def test_call_updater_whose_updater_runs_after_it_on_the_frame_clock_builds(pld_ir):
    d = dot("d")
    d.add_updater(_stateful())
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d)
    s.timeline = Sequential(Wait(0.2), AddUpdater(d, _to_three, call_updater=True), Wait(0.2))
    with bake.forced(s):
        baked(s)
        s.to_wire()


# -- a recursive resume before the timeline: Manim's order -------------------------------------------

def _resumed(clock):
    ticks = []
    p, c = dot("p"), dot("c", 1.0)
    p.add(c)

    def tick(m):
        ticks.append(len(ticks))

    def shade(m):
        m.set_fill(opacity=0.5 if ticks else 1.0, family=False)

    c.add_updater(tick)
    p.add_updater(shade)
    p.suspend_updating()
    p.resume_updating()
    s = Scene(fps=FPS, frame_clock=clock)
    s.add(p)
    s.timeline = Sequential(Wait(0.2))
    return s, p, ticks


def test_a_recursive_resume_at_the_line_calls_members_first_as_manim_does(pld_ir, tmp_path):
    s, p, ticks = _resumed("manim")
    assert ticks == [0, 1]  # Manim's order: the member, then the object, then the member again
    assert p.node.base("fill_opacity") == 0.5
    with bake.forced(s):
        baked(s)
        ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert ev.prop("p", "fill_opacity", 0)[0] == 0.5


def test_the_line_calls_of_a_recursive_resume_follow_manims_order(pld_ir, monkeypatch):
    """The default clock's frame-0 calls at the line, which the loop matches against those the
    line made: the member, the object, the member again."""
    from palladion.animation.schedule import Schedule

    s, p, _ = _resumed("exact")
    c = p.submobjects[0]
    seen = []
    real = Schedule._line_calls

    def line_calls(self):
        out = real(self)
        seen.append([id(call.bound) for _, call in out])
        return out

    monkeypatch.setattr(Schedule, "_line_calls", line_calls)
    with bake.forced(s):
        bake.record(s)
    assert seen and seen[0] == [id(c), id(p), id(c)]


def _same_each_build(make):
    """`make()`'s scene, forced to bake, recorded twice: each builds, and their samples match."""
    got = []
    for _ in range(2):
        s = make()
        with bake.forced(s):
            got.append(bake.record(s))
    assert got[0] == got[1]
    return got[0]


# -- generators and copies -----------------------------------------------------------------------

@pytest.mark.parametrize("make", [
    lambda: functools.partial(random.Random, None),
    lambda: functools.partial(random.Random),
    lambda: functools.partial(np.random.default_rng, seed=None),
    lambda: functools.partial(np.random.default_rng, None),
    lambda: functools.partial(functools.partial(np.random.default_rng), seed=None),
], ids=["random-none", "random-bare", "numpy-kw-none", "numpy-none", "nested"])
def test_a_partial_that_makes_an_unseeded_generator_builds_and_draws_the_same_each_build(pld_ir, make):
    rng = make()

    def jitter(m):
        g = rng()
        m.set_x(0.1 * g.random())

    def scene_of():
        d = dot("d")
        d.add_updater(jitter)
        return scene(d, timeline=Sequential(Wait(0.2)))

    _same_each_build(scene_of)


@pytest.mark.parametrize("call", [lambda: random.Random(x=None), lambda: np.random.default_rng(seed=None)],
                         ids=["random", "numpy"])
def test_a_seed_keyword_that_is_none_builds_and_draws_the_same_each_build(pld_ir, call):
    def jitter(m):
        g = call()
        m.set_x(0.1 * g.random())

    def scene_of():
        d = dot("d")
        d.add_updater(jitter)
        return scene(d, timeline=Sequential(Wait(0.2)))

    _same_each_build(scene_of)


@pytest.mark.parametrize("make", [
    lambda: functools.partial(random.Random, 7),
    lambda: functools.partial(np.random.default_rng, seed=7),
    lambda: (lambda: random.Random(x=7)),
    lambda: (lambda: np.random.default_rng(seed=7)),
], ids=["random", "numpy-kw", "random-kw", "numpy-call-kw"])
def test_a_seeded_generator_builds(pld_ir, make):
    rng = make()

    def jitter(m):
        g = rng()
        m.set_x(0.1 * g.random())

    d = dot("d")
    d.add_updater(jitter)
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s):
        baked(s)


def test_a_do_that_deep_copies_a_mobject_is_refused(pld_ir):
    d, template = dot("d"), dot("t")
    d.add_updater(shift_right)
    made = []
    s = scene(d, template, timeline=Sequential(Wait(0.2), Do(lambda: made.append(copy.deepcopy(template))),
                                               Wait(0.2)))
    with pytest.raises(DiagnosticError, match="BAKE_MAKES_MOBJECT") as e:
        bake.record(s)
    assert "makes a copy of Dot" in str(e.value) and made == []


@pytest.mark.parametrize("how", [copy.copy, copy.deepcopy], ids=["copy", "deepcopy"])
def test_a_step_that_copies_a_mobject_with_the_copy_module_is_refused(pld_ir, how):
    d = dot("d")
    kept = []

    def step(m):
        kept.append(how(m))

    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_MAKES_MOBJECT"):
        bake.record(s)


def test_a_do_that_deep_copies_plain_state_builds(pld_ir):
    d = dot("d")
    d.add_updater(shift_right)
    state = {"a": [1, 2]}
    out = []
    s = scene(d, timeline=Sequential(Wait(0.2), Do(lambda: out.append(copy.deepcopy(state))), Wait(0.2)))
    baked(s)
    assert out == [{"a": [1, 2]}]


# -- a Do beside updaters that are no longer attached ---------------------------------------------

_NO_UPDATER = r"changes nothing any updater of this scene reads at build, since the scene has none"


def test_a_do_after_the_updaters_are_cleared_is_refused(pld_ir):
    d = dot("d")
    d.add_updater(shift_right)
    d.clear_updaters()
    s = scene(d, timeline=Sequential(Wait(0.2), Do(lambda: None), Wait(0.2)))
    with pytest.raises(UpdaterRefused, match=_NO_UPDATER):
        s.to_wire()


def test_a_do_beside_only_a_suspend_item_is_refused(pld_ir):
    d = dot("d")
    s = scene(d, timeline=Sequential(Wait(0.2), SuspendUpdating(d), Do(lambda: None), Wait(0.2)))
    with pytest.raises(UpdaterRefused, match=_NO_UPDATER):
        s.to_wire()


# -- the stand-in class: undone, invisible to the author, and the author's classes kept ---------

def _keyed(cls, key="d"):
    m = cls((0.0, 0.0, 0.0))
    m.node.key = key
    return m


def test_the_object_and_its_own_state_are_its_own_after_a_refusal_and_after_an_authors_exception(pld_ir):
    kept, other = [], dot("o")

    def leaks(m):
        kept.append(m)
        m.my_note = "x"  # a write of its own, then a refusal
        m.add(other)

    d = dot("d")
    d.add_updater(leaks)
    s = scene(d, other, timeline=Sequential(Wait(0.2)))
    with bake.forced(s), pytest.raises((UpdaterRefused, DiagnosticError), match=r"adds .*Dot key='o'.* to|adds a "
                                                                              r"member to <Dot key='d'>"):
        bake.record(s)
    assert kept[0] is d and type(d) is Dot and d.my_note == "x" and d.submobjects == []

    class Boom(Exception):
        pass

    def raises(m):
        kept.append(m)
        raise Boom()

    e = dot("e")
    e.add_updater(raises)
    s = scene(e, timeline=Sequential(Wait(0.2)))
    with bake.forced(s), pytest.raises(Boom):
        bake.record(s)
    assert kept[-1] is e and type(e) is Dot


def test_an_updater_calling_another_on_the_same_object_leaves_its_class_its_own(pld_ir):
    st = SimpleNamespace(k=0)

    def inner(m):
        st.k += 1
        m.set_x(0.1 * st.k)

    def outer(m):
        inner(m)
        inner(m)

    d = dot("d")
    d.add_updater(outer)
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s):
        got = baked(s)
    assert xs(got)[1] == pytest.approx([0.2, 0.4, 0.6])
    assert type(d) is Dot


def test_isinstance_type_and_class_hold_in_a_step(pld_ir):
    seen = []

    def look(m):
        seen.append((isinstance(m, Dot), isinstance(m, VMobject), m.__class__ is Dot, type(m) is Dot))
        m.set_x(1.0)

    d = dot("d")
    d.add_updater(look)
    s = scene(d, timeline=Sequential(Wait(0.1)))
    with bake.forced(s):
        baked(s)
    assert seen and all(x == (True, True, True, True) for x in seen)


@pytest.mark.parametrize("use", [lambda m: type(m)((0.0, 0.0, 0.0)), lambda m: m.__class__((0.0, 0.0, 0.0))],
                         ids=["type-call", "class-call"])
def test_making_an_object_of_the_objects_type_in_a_step_is_refused(pld_ir, use):
    def step(m):
        use(m)
        m.set_x(1.0)

    d = dot("d")
    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.1)))
    with bake.forced(s), pytest.raises((UpdaterRefused, DiagnosticError), match=r"makes a Dot while it steps"):
        bake.record(s)


def test_isinstance_in_place_of_type_builds(pld_ir):
    def step(m):
        m.set_x(1.0 if isinstance(m, Dot) else -1.0)

    d = dot("d")
    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.1)))
    with bake.forced(s):
        assert xs(baked(s)) == ((0, 1), [1.0, 1.0])


class Mover(Dot):
    """An author's subclass with a property over its own state."""

    @property
    def speed(self):
        return self._speed

    @speed.setter
    def speed(self, v):
        self._speed = v

    def advance(self):
        self.speed = self.speed + 1.0
        self.set_x(self.speed)


class Slotted(Dot):
    __slots__ = ("count",)


def test_an_authors_property_and_method_run_on_the_object_itself(pld_ir):
    d = _keyed(Mover)
    d.speed = 0.0
    d.add_updater(lambda m: m.advance())
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s):
        got = baked(s)
    assert xs(got) == ((0, 2), [1.0, 2.0, 3.0])
    assert d.speed == 3.0 and type(d) is Mover


def test_an_authors_slot_is_the_objects_own(pld_ir):
    d = _keyed(Slotted)
    d.count = 0

    def step(m):
        m.count += 1
        m.set_x(float(m.count))

    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s):
        got = baked(s)
    assert xs(got) == ((0, 2), [1.0, 2.0, 3.0])
    assert d.count == 3


def test_a_write_of_the_sdks_own_state_of_the_object_is_refused(pld_ir):
    def step(m):
        m._z_index = 3

    d = dot("d")
    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.1)))
    with bake.forced(s), pytest.raises(UpdaterRefused, match=r"sets _z_index on <Dot key='d'>, which the SDK keeps "
                                                             r"for the object itself"):
        bake.record(s)


def test_the_same_state_under_a_name_of_its_own_builds(pld_ir):
    def step(m):
        m.my_z = 3
        m.set_x(1.0)

    d = dot("d")
    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.1)))
    with bake.forced(s):
        baked(s)
    assert d.my_z == 3


def test_a_step_that_pickles_its_object_is_refused(pld_ir):
    def step(m):
        pickle.dumps(m)

    d = dot("d")
    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.1)))
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_MAKES_MOBJECT"):
        bake.record(s)


# -- an ancestor left suspended while a member's updating is resumed ---------------------------------

_LEFT_SUSPENDED = (r"shift_right, attached to <Dot key='c'> at test_bake_faithful\.py:\d+, runs while VGroup\(<Dot key='c'>\) "
                   r"above it is suspended \(the (SuspendUpdating|suspend_updating) at test_bake_faithful\.py:\d+\): "
                   r"Manim's update of VGroup\(<Dot key='c'>\) returns before it reaches <Dot key='c'>")


def _member_resumed(clock, how, resume):
    c = dot("c")
    p = VGroup(c)
    c.add_updater(shift_right)
    s = Scene(fps=FPS, frame_clock=clock)
    s.add(p)
    if how == "line":
        p.suspend_updating()
        s.timeline = Sequential(Wait(0.2), resume(p, c), Wait(0.2))
    else:
        s.timeline = Sequential(Wait(0.2), SuspendUpdating(p), Wait(0.2), resume(p, c), Wait(0.2))
    return s


@pytest.mark.parametrize("how", ["item", "line"])
@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_a_member_resumed_alone_under_an_ancestor_left_suspended_is_refused(pld_ir, clock, how):
    """Manim's update of a suspended object returns before its members, however its suspension
    began (an item on the timeline, or a call before it, which head 1's check names): a
    member's own resume does not bring its updater back while the ancestor stays suspended."""
    s = _member_resumed(clock, how, lambda p, c: ResumeUpdating(c))
    with bake.forced(s), pytest.raises(UpdaterRefused, match=_LEFT_SUSPENDED if how == "item" else _BLOCKED):
        bake.record(s)


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_the_ancestor_resumed_with_its_family_builds(pld_ir, clock):
    s = _member_resumed(clock, "item", lambda p, c: ResumeUpdating(p))
    with bake.forced(s):
        got = baked(s)
    assert [t.frames for t in got.tracks if t.prop == "translation"] == [(0, 2), (4, 6)]


# -- a working value on the frame of an instant edit -------------------------------------------------

def _instant(edit, clock="exact"):
    d, e = dot("d"), dot("e", 1.0)
    d.add_updater(shift_right)
    cache = []

    def follow(m, dt):  # takes dt, so Manim's waits are not static
        if not cache:
            cache.append(d.get_x())  # read once, on its first call: the frame of the edit
        m.set_y(cache[0])

    s = Scene(fps=FPS, frame_clock=clock)
    s.add(d, e)
    s.timeline = Sequential(Wait(0.2), RemoveUpdater(d, shift_right), Wait(0.1), edit(d), AddUpdater(e, follow),
                            Wait(0.2))
    return s


@pytest.mark.parametrize("clock", ["exact", "manim"])
def test_a_read_after_an_instant_edit_of_a_baked_property_is_refused(pld_ir, clock):
    """The instant edit at the frame where the reader's window opens comes before the reader's
    first call there, so the bake's value from before it is not the release's."""
    s = _instant(lambda d: d.animate(run_time=0).set_x(4.0), clock)
    with bake.forced(s), pytest.raises(DiagnosticError, match=ANIMATED_READ):
        bake.record(s)


def test_a_read_after_an_instant_edit_of_another_property_builds(pld_ir):
    s = _instant(lambda d: d.animate(run_time=0).set_fill(opacity=0.2))
    with bake.forced(s):
        got = baked(s)
    (t,) = [t for t in got.tracks if t.prop == "translation" and t.frames[0] == 3]
    assert [v[1] for v in t.values] == pytest.approx([0.2, 0.2, 0.2])


def _instant_and_call(edit_first):
    """`follow`, attached by an item that also calls it at the instant (Manim's clock), caches
    d's x on that call; the instant edit of d stands before or after the item."""
    d, e = dot("d"), dot("e", 1.0)
    d.add_updater(shift_right)
    cache = []

    def follow(m, dt):  # takes dt, so Manim's waits are not static
        if not cache:
            cache.append(d.get_x())
        m.set_y(cache[0])

    edit, item = d.animate(run_time=0).set_x(4.0), AddUpdater(e, follow, call_updater=True)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e)
    s.timeline = Sequential(Wait(0.2), RemoveUpdater(d, shift_right), Wait(0.1),
                            *((edit, item) if edit_first else (item, edit)), Wait(0.2))
    return s


def test_a_call_an_item_makes_after_an_instant_edit_of_what_it_reads_is_refused(pld_ir):
    s = _instant_and_call(edit_first=True)
    with bake.forced(s), pytest.raises(DiagnosticError, match=ANIMATED_READ):
        bake.record(s)


def test_a_call_an_item_makes_before_an_instant_edit_reads_the_value_before_it(pld_ir):
    s = _instant_and_call(edit_first=False)
    with bake.forced(s):
        got = baked(s)
    (d_x,) = [t for t in got.tracks if t.prop == "translation" and t.frames[0] == 0]
    (e_y,) = [t for t in got.tracks if t.prop == "translation" and t.frames[0] == 3]
    assert [v[1] for v in e_y.values] == pytest.approx([d_x.values[-1][0]] * 3)  # d's x before the edit


def test_a_resume_after_an_instant_edit_is_not_one_call_with_the_frames_call_before_it(pld_ir):
    """Manim's clock: e's after-loop call stands before the boundary's instant edit of d, and the
    resume's call after it; the two are two calls, so the resume reads d after the edit."""
    d, e = dot("d"), dot("e", 1.0)
    d.add_updater(shift_right)

    def follow(m):
        m.set_y(d.get_x())

    e.add_updater(follow)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e)
    s.timeline = Sequential(Wait(0.2), RemoveUpdater(d, shift_right), Wait(0.2, frozen_frame=False),
                            d.animate(run_time=0).set_x(4.0), ResumeUpdating(e), Wait(0.2, frozen_frame=True))
    with bake.forced(s), pytest.raises(DiagnosticError, match=ANIMATED_READ):
        bake.record(s)


def test_a_resume_before_an_instant_edit_stands_at_its_own_item_not_every_calling_items(pld_ir, trace):
    """Manim's clock: e's resume, the instant edit of d, then an item calling f's updater: e's
    call stands at its own item, before the edit, so it reads d's x from before it (all the
    calling items' indices together straddled the edit, whose order was then not known). e reads
    d at its resume call alone, the only one of its calls the finding is about: the instant's
    calls after the edit read d's edited x, which the bake refuses (the test above)."""
    d, e, f = dot("d"), dot("e", 1.0), dot("f", 2.0)
    d.add_updater(shift_right)
    calls, seen = [], []

    def follow(m):
        calls.append(None)
        # e's calls: two at frame 0, one each at frames 1 and 2, then at the instant after the
        # suspended wait its resume (the fifth), two after the edit, and one each at frames 5, 6
        if len(calls) == 5:
            seen.append(d.get_x())
            m.set_y(seen[-1])

    def tick(m, dt):
        m.shift(C.UP * dt)

    e.add_updater(follow)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e, f)
    s.timeline = Sequential(Wait(0.2), RemoveUpdater(d, shift_right), SuspendUpdating(e), Wait(0.2),
                            ResumeUpdating(e), d.animate(run_time=0).set_x(4.0),
                            AddUpdater(f, tick, call_updater=True), Wait(0.2))
    with bake.forced(s):
        got = baked(s)
    d_x = [t for t in got.tracks if t.prop == "translation" and t.frames[0] == 0 and t.values[0][0] != 1.0]
    assert [c for c in trace if c[0] is e][4][1:] == (4, BODY_RESUME)  # the fifth call is frame 4's resume
    assert d_x and seen == [pytest.approx(d_x[0].values[-1][0])]  # d's x before the edit


@pytest.fixture
def trace(monkeypatch):
    """The bake's calls in the order it makes them: `(handle, frame, phase)` each."""
    got, real = [], bake._Loop._calls

    def _calls(self, calls, index, k, side):
        got.extend((run.handle, k, c.phase) for run, c in calls)
        return real(self, calls, index, k, side)

    monkeypatch.setattr(bake._Loop, "_calls", _calls)
    return got


def test_a_group_resume_calls_its_member_twice_both_at_the_resume_item(pld_ir, trace):
    """A recursive `ResumeUpdating` of a group calls its member's updater twice (the member's
    own resume, then the group's update of its family), both at the resume's place among the
    instant's items: before the instant edit of d after it, so both read d's x from before it."""
    d, e, f = dot("d"), dot("e", 1.0), dot("f", 2.0)
    g = VGroup(e)
    d.add_updater(shift_right)
    calls, seen = [], []

    def follow(m):
        calls.append(None)
        if len(calls) in (5, 6):  # the resume's two calls
            seen.append(d.get_x())
            m.set_y(seen[-1])

    def tick(m, dt):
        m.shift(C.UP * dt)

    e.add_updater(follow)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, g, f)
    s.timeline = Sequential(Wait(0.2), RemoveUpdater(d, shift_right), SuspendUpdating(g), Wait(0.2),
                            ResumeUpdating(g), d.animate(run_time=0).set_x(4.0),
                            AddUpdater(f, tick, call_updater=True), Wait(0.2))
    with bake.forced(s):
        got = baked(s)
    assert [c[1:] for c in trace if c[0] is e][4:6] == [(4, BODY_RESUME)] * 2
    d_x = [t for t in got.tracks if t.prop == "translation" and t.frames[0] == 0 and t.values[0][0] != 1.0]
    assert d_x and seen == [pytest.approx(d_x[0].values[-1][0])] * 2  # d's x before the edit, twice


@pytest.mark.parametrize("reader", [5, 6], ids=["first-resume", "second-resume"])
def test_two_resumes_around_an_instant_edit_keep_their_own_places(pld_ir, trace, reader):
    """Manim's clock: `ResumeUpdating(e)`, the instant edit of d, `ResumeUpdating(e)` again (a
    resume of an object not suspended still updates it). The first resume's call stands before
    the edit and reads d's x from before it; the second's stands after it, where d's x is the
    edited, animated value, which the bake refuses: it is not served the x from before the edit."""
    d, e = dot("d"), dot("e", 1.0)
    d.add_updater(shift_right)
    calls, seen = [], []

    def follow(m):
        calls.append(None)
        if len(calls) == reader:  # e's calls: four in the first wait, then the two resumes
            seen.append(d.get_x())
            m.set_y(seen[-1])

    e.add_updater(follow)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e)
    s.timeline = Sequential(Wait(0.2), RemoveUpdater(d, shift_right), SuspendUpdating(e), Wait(0.2),
                            ResumeUpdating(e), d.animate(run_time=0).set_x(4.0), ResumeUpdating(e), Wait(0.2))
    with bake.forced(s):
        if reader == 6:
            with pytest.raises(DiagnosticError, match=ANIMATED_READ):
                bake.record(s)
        else:
            baked(s)
            assert seen == [pytest.approx(0.1)]  # d's x before the edit
    assert [c[1:] for c in trace if c[0] is e][4:6] == [(4, BODY_RESUME)] * 2


# -- a generator's seed: the call's own arguments over a partial's ------------------------------------

@pytest.mark.parametrize("make", [
    lambda: functools.partial(np.random.default_rng, seed=7)(seed=None),
    lambda: functools.partial(random.Random, x=7)(x=None),
    lambda: functools.partial(np.random.default_rng, seed=7)(**{"seed": None}),
], ids=["numpy", "random", "spread"])
def test_a_partials_seed_overridden_with_none_builds_and_draws_the_same_each_build(pld_ir, make):
    def jitter(m):
        g = make()
        m.set_x(0.1 * g.random())

    def scene_of():
        d = dot("d")
        d.add_updater(jitter)
        return scene(d, timeline=Sequential(Wait(0.2)))

    _same_each_build(scene_of)


@pytest.mark.parametrize("make", [
    lambda: functools.partial(np.random.default_rng, seed=None)(seed=7),
    lambda: functools.partial(random.Random, x=None)(x=7),
], ids=["numpy", "random"])
def test_a_partials_missing_seed_given_at_the_call_builds(pld_ir, make):
    def jitter(m):
        g = make()
        m.set_x(0.1 * g.random())

    d = dot("d")
    d.add_updater(jitter)
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s):
        baked(s)


def test_a_philox_made_with_a_key_is_seeded(pld_ir):
    def jitter(m):
        m.set_x(0.1 * np.random.Generator(np.random.Philox(key=7)).random())

    d = dot("d")
    d.add_updater(jitter)
    s = scene(d, timeline=Sequential(Wait(0.2)))
    with bake.forced(s):
        baked(s)


def test_a_seed_spread_from_a_dict_builds_as_the_named_seed_does(pld_ir):
    """A seed passed through `**` is the generator's seed: the step draws what the same seed
    named at the call draws."""
    kw = {"seed": 7}

    def spread(m):
        m.set_x(0.1 * np.random.default_rng(**kw).random())

    def named(m):
        m.set_x(0.1 * np.random.default_rng(7).random())

    def scene_of(step):
        def make():
            d = dot("d")
            d.add_updater(step)
            return scene(d, timeline=Sequential(Wait(0.2)))
        return make

    values = lambda got: [t.values for t in got.tracks]  # noqa: E731
    assert values(_same_each_build(scene_of(spread))) == values(_same_each_build(scene_of(named)))


# -- which updater of a handle's call wrote the value refused ---------------------------------------

def _follow_and_shade(follow):
    d, e = dot("d"), dot("e")

    def shade(m):
        m.set_fill(opacity=0.5)

    d.add_updater(follow(e))
    d.add_updater(shade)
    return scene(d, e, timeline=Sequential(e.animate(run_time=0.3).shift(C.UP)))


def _follows(e):
    def follow(m):
        m.set_y(e.get_y())

    return follow


def _follow_of(e, m):
    m.set_y(e.get_y())


def test_an_animated_read_is_named_by_the_updater_that_made_it(pld_ir):
    s = _follow_and_shade(_follows)
    with bake.forced(s), pytest.raises(DiagnosticError, match=ANIMATED_READ) as e:
        bake.record(s)
    assert "the updater follow at test_bake_faithful.py:" in str(e.value) and "shade" not in str(e.value)


def test_an_animated_component_is_named_by_its_updater_beside_another_of_the_same_property(pld_ir):
    """The follower makes y from an animated value; the shifter, after it, moves x: the
    refusal of the y component names the follower, though both change the translation."""
    d, e = dot("d"), dot("e")

    def follow(m):
        m.set_y(e.get_y())

    def nudge(m):
        m.shift(C.RIGHT * 0.1)

    d.add_updater(follow)
    d.add_updater(nudge)
    s = scene(d, e, timeline=Sequential(e.animate(run_time=0.3).shift(C.UP)))
    with bake.forced(s), pytest.raises(DiagnosticError, match=ANIMATED_READ) as err:
        bake.record(s)
    assert "the updater follow at test_bake_faithful.py:" in str(err.value) and "nudge" not in str(err.value)


def test_an_animated_read_by_a_partial_is_named_with_its_functions_line(pld_ir):
    s = _follow_and_shade(lambda e: functools.partial(_follow_of, e))
    with bake.forced(s), pytest.raises(DiagnosticError, match=ANIMATED_READ) as e:
        bake.record(s)
    assert "the updater _follow_of at test_bake_faithful.py:" in str(e.value) and "an unknown line" not in str(e.value)


# -- an author's class runs as itself -----------------------------------------------------------

class Kinded(Dot):
    def __init_subclass__(cls, *, kind, **kwargs):
        super().__init_subclass__(**kwargs)


def test_an_authors_class_with_a_class_keyword_steps_as_itself():
    k = _keyed(Kinded, "k")
    seen = []

    def step(m):
        seen.append(type(m))
        m.set_x(2.0)

    source = _Fixed({("k", p): v for p, v in (("translation", (0.0, 0.0, 0.0)), ("rotation", (0.0, 0.0, 0.0, 1.0)),
                                              ("angle", (0.0,)), ("scale", (1.0, 1.0, 1.0)))})
    writes = bake.Builder(source).call(k, [(step, None)], 0)
    assert seen == [Kinded] and type(k) is Kinded
    assert writes[(id(k.node), "translation")][1][0] == 2.0


def test_a_builder_call_inside_a_step_is_refused_and_leaves_the_call_whole():
    d, other = dot("d"), dot("o")
    seen = []

    def inner(m):
        m.set_x(9.0)

    def outer(m):
        try:
            bake.Builder(_Fixed({})).call(other, [(inner, None)], 0)
        except RuntimeError as e:
            seen.append(str(e))
        m.set_x(2.0)

    source = _Fixed({(k, p): v for k in ("d", "o") for p, v in (("translation", (0.0, 0.0, 0.0)),
                                                                ("rotation", (0.0, 0.0, 0.0, 1.0)),
                                                                ("angle", (0.0,)), ("scale", (1.0, 1.0, 1.0)))})
    writes = bake.Builder(source).call(d, [(outer, None)], 0)
    assert seen and "while another runs" in seen[0]
    assert writes[(id(d.node), "translation")][1][0] == 2.0
    assert d.get_x() == 0.0 and other.get_x() == 0.0
