"""M1b (C3 V5): a baked step is served a value the timeline animates (a tracker a play drives), as the
scene built without its bakes evaluates it at the frame being stepped (`bake._Working.serve`), and every
served value is checked against the finished package (`bake.verify`, which `golden.Evaluated` runs). This is
the route back from Phase 1, which ships with serving off and a baked updater beside waits alone (main's ruling):
each test here turns it on (conftest.py's `route_back`).

The phase rule and the reach are tested on the loop's source directly, with a stand-in for the
evaluation and the clips' frames (no `pld-ir`); the scenes need `pld-ir` (the build, the solve)."""

from __future__ import annotations

import dataclasses
import json
import math
import re
import subprocess
import sys
import textwrap
from pathlib import Path
from types import SimpleNamespace

import pytest

from palladion import Dot, ValueTracker
from palladion.animation import bake, running
from palladion.animation.do import Do
from palladion.animation.schedule import AFTER_LOOP, BODY_RESUME, CALL_UPDATER, FINISH_RESUME, FIRST_FRAME, FRAME, \
    WAIT_ENTRY
from palladion.animation.updaters import UpdaterRefused
from palladion.core import Tracker
from palladion.expr import runtime_input
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential, Wait

from . import golden
from .m1b import cloud_common as K
from .m1b import cloud_sdk

pytestmark = pytest.mark.usefixtures("route_back")  # the route back, in every test here (conftest.py)


FPS = 10
ROOT = Path(__file__).resolve().parents[4]
GOLDEN = ROOT / "tests" / "parity" / "goldens" / "m1b_cloud.jsonl"  # tests/parity/generators/m1b_cloud.py's
GOLDEN_WAIT065 = ROOT / "tests" / "parity" / "goldens" / "m1b_cloud_wait065.jsonl"  # its run with a 0.65 s wait


# -- the source alone: a stand-in evaluation and clip frames ---------------------------------------------------

class _Package:
    """The evaluation's stand-in: a tracker's value at frame f is (100 + f, 0); a translation (f, 0, 0); else what
    `values` sets, `(pos, prop) -> {frame: value}`."""

    def __init__(self, n: int, values: dict | None = None):
        self.n, self.values = n, values or {}

    def value(self, pos, prop, frame):
        if not 0 <= frame <= 100:
            return None
        got = self.values.get((pos, prop), {}).get(frame)
        if got is not None:
            return got
        return (100.0 + frame, 0.0) if prop == "value" else (float(frame), 0.0, 0.0)

    def nodes(self) -> int:
        return self.n


@pytest.fixture
def frames(monkeypatch):
    """A clip's frames are its interval's own (`_span`), not the solve's."""
    monkeypatch.setattr(bake, "_frames", lambda compiler, x, what: x.frames)


def _span(a, b):
    return SimpleNamespace(frames=(a, b))


def tracker(key, *spans, base=None):
    t = Tracker(key=key)
    if base is not None:
        t.value = (base, 0.0)
    for a, b in spans:
        t.tween("value", to=(1.0, 0.0), during=_span(a, b))
    return t


def working(*nodes, frame=5, phase=FRAME):
    w = bake._Working(None)
    w.evaluation = _Package(len(nodes))
    w.positions = {id(n): (n, i) for i, n in enumerate(nodes)}
    w.frame, w.phase = frame, phase
    return w


def served(w, node, prop="value"):
    got = w.serve(node, prop)
    return None if got is None else got[0] - 100.0  # the frame whose value it is


def unproven(w, node, prop="value") -> bool:
    """Whether the read is refused for standing beside a write no release record proves (`bake._PROVEN`)."""
    return w.serve(node, prop) is None and w.why[(id(node), prop)].cause == "unproven"


def test_a_call_at_a_frames_own_calls_reads_the_frames_value(frames):
    t = tracker("t", (0, 10))
    w = working(t, frame=5)
    assert served(w, t) == 5
    (v,) = w.log.values()
    assert (v.node, v.prop, v.frame, v.phase, v.side, v.at, v.value) == (0, "value", 5, FRAME, "right", 5, (105.0, 0.0))


def test_the_first_frames_call_where_a_clip_starts_is_unproven(frames):
    """A first frame's call beside a play's begin there: no release record holds one (the exact clock's first frame)."""
    t = tracker("t", (5, 10))
    assert unproven(working(t, frame=5, phase=FIRST_FRAME), t)


@pytest.mark.parametrize("phase", [AFTER_LOOP, FINISH_RESUME])
def test_a_call_before_the_body_where_the_next_clip_starts_reads_the_held_value(frames, phase):
    """The after-loop call (the release's cloud); a finish's resume there has no release record."""
    t = tracker("t", (0, 10), (20, 30))
    w = working(t, frame=20, phase=phase)
    if phase == FINISH_RESUME:
        assert unproven(w, t)
        return
    assert served(w, t) == 19  # left(20): nothing moves it over (19, 20)
    assert [(v.side, v.at) for v in w.log.values()] == [("left", 19)]


def test_the_after_loop_call_where_a_clip_ends_reads_its_end(frames):
    """Manim CE 0.20.1 finishes every animation of the play before its after-loop call (scene/scene.py:1376-1380)."""
    t = tracker("t", (0, 10))
    w = working(t, frame=10, phase=AFTER_LOOP)
    assert served(w, t) == 10
    assert [(v.side, v.at) for v in w.log.values()] == [("left", 10)]


def test_a_finishs_resume_where_a_clip_ends_is_not_served(frames):
    """A finish's resume stands among the play's finishes, in the play's order (Manim CE 0.20.1: `finish()` of each
    animation in turn, scene/scene.py:1376-1378): one of another animation may read the tracker at its last
    interpolation or at its end (the release's finish_order rows: 2.7 or 3.0 by the order of the play's two
    animations). Refused by name, whatever the values (C3's ruling)."""
    t = tracker("t", (0, 10))
    w = working(t, frame=10, phase=FINISH_RESUME)
    w.evaluation = _Package(1, {(0, "value"): {9: (1.0, 0.0), 10: (1.0, 0.0)}})  # one value: refused all the same
    assert w.serve(t, "value") is None
    why = w.why[(id(t), "value")]
    assert why.cause == "merged", why
    assert re.fullmatch(r"at frame 10 Manim makes a write to what it follows \(the end of the animation of value of "
                        r"Tracker\['t'\] at test_bake_served\.py:\d+\), and this call stands among the play's "
                        r"finishes and clean-ups there; this build runs no finish's call where a clean-up at that "
                        r"frame writes what it follows", why)


@pytest.mark.parametrize("phase", [AFTER_LOOP, FINISH_RESUME, CALL_UPDATER, BODY_RESUME, bake.DO])
def test_back_to_back_clips_are_not_served_between_them(frames, phase):
    """The first animation's finish and the second's begin are two writes at frame 10: no call between them is
    served."""
    t = tracker("t", (0, 10), (10, 20))
    w = working(t, frame=10, phase=phase)
    assert w.serve(t, "value") is None
    why = w.why[(id(t), "value")]
    assert why.cause == ("merged-wait" if phase in (AFTER_LOOP, CALL_UPDATER, BODY_RESUME, bake.DO) else "merged"), why
    assert re.fullmatch(r"at frame 10 Manim makes 2 writes in turn to what it follows \(the end of the animation of "
                        r"value of Tracker\['t'\] at test_bake_served\.py:\d+; the start of the animation of value of "
                        r"Tracker\['t'\] at test_bake_served\.py:\d+\), and this call stands among them; this "
                        r"build runs no call between two writes at one frame", why), why
    assert w.log == {}


@pytest.mark.parametrize("phase", [CALL_UPDATER, BODY_RESUME, bake.DO])
def test_a_body_call_at_a_change_at_once_is_not_served(frames, phase):
    t = tracker("t", (15, 15))
    w = working(t, frame=15, phase=phase)
    assert w.serve(t, "value") is None
    assert "the change at once of value of Tracker['t'] at " in w.why[(id(t), "value")]
    assert "does not know whether this call comes before that change or after it" in w.why[(id(t), "value")]


@pytest.mark.parametrize("phase", [AFTER_LOOP, FINISH_RESUME])
def test_a_call_before_the_body_reads_the_value_before_a_change_at_once(frames, phase):
    """The after-loop call (the release's presence); a finish's resume there has no release record."""
    t = tracker("t", (15, 15))
    w = working(t, frame=15, phase=phase)
    assert unproven(w, t) if phase == FINISH_RESUME else served(w, t) == 14


def test_the_waits_entry_reads_the_frames_value_after_a_change_at_once(frames):
    t = tracker("t", (10, 10))
    w = working(t, frame=10, phase=WAIT_ENTRY)
    assert served(w, t) == 10
    assert [(v.side, v.at) for v in w.log.values()] == [("right", 10)]


def test_the_waits_entry_after_two_writes_is_not_served(frames):
    """The entry call stands after the body, so after both writes; at an instant of two, no call is served (C3's
    ruling), and no form is known to build."""
    t = tracker("t", (0, 10), (10, 10))
    w = working(t, frame=10, phase=WAIT_ENTRY)
    w.evaluation = _Package(1, {(0, "value"): {9: (1.0, 0.0), 10: (1.0, 0.0)}})
    assert w.serve(t, "value") is None and w.why[(id(t), "value")].cause == "merged"


def test_the_waits_entry_is_not_served_where_a_clip_starts_there(frames):
    t = tracker("t", (10, 20))
    w = working(t, frame=10, phase=WAIT_ENTRY)
    assert w.serve(t, "value") is None
    assert "starts at frame 10, after the wait's entry call there" in w.why[(id(t), "value")]


def test_a_change_at_frame_0_has_no_frame_before_it(frames):
    t = tracker("t", (0, 10))
    w = working(t, frame=0, phase=AFTER_LOOP)
    assert w.serve(t, "value") is None
    assert "changes it at frame 0, and the scene has no frame before that" in w.why[(id(t), "value")]


class _Facts:
    """The completed compile's stand-in (`bake._Compiled`): each clip with the origin `origins` gives it (by the
    clip), else the one the bake gives a clip it places itself."""

    def __init__(self, origins: dict, merged: dict | None = None):
        self.origins, self.merged = origins, merged or {}

    def fact(self, node, prop):
        from palladion.core.nodes import UNSET

        clips = tuple((c.interval.frames, self.merged.get(id(c), c),
                       self.origins.get(id(c), bake._origin(c.interval.frames))) for c in node.clips(prop))
        stored = node.stored(prop)
        return bake._fact_of(UNSET[node._prop(prop).pid] if stored is None else stored, clips)

    def parent(self, node):
        return node.parent


def _at_end_of_a_play(*, then=None):
    """t: a step at frame 10, which the compile pins to the end of a play there (a remover's presence step: a
    clean-up, before the play's after-loop call); with `then`, a change of t at frame 10 after it: "set" at once
    among the body's items, "begin" at once as the next play begins, "play" a play from frame 10."""
    t = tracker("t", (10, 10))
    origins = {id(t.clips("value")[0]): bake.CLEANUP}
    if then == "play":
        t.tween("value", to=(2.0, 0.0), during=_span(10, 20))
    elif then is not None:
        t.tween("value", to=(2.0, 0.0), during=_span(10, 10))
        origins[id(t.clips("value")[1])] = bake.BODY if then == "set" else bake.BEGIN
    return t, _Facts(origins)


def _judged(t, facts, phase):
    w = working(t, frame=10, phase=phase)
    w.compiled = facts
    return w


@pytest.mark.parametrize("phase", [AFTER_LOOP, CALL_UPDATER, BODY_RESUME, bake.DO])
def test_a_call_after_a_plays_clean_up_reads_the_value_after_it(frames, phase):
    """Manim cleans a play up (its finish, `clean_up_from_scene`: a remover leaves the list) before the play's
    after-loop call and before the body: those calls read the frame's own value, the clean-up's."""
    t, facts = _at_end_of_a_play()
    w = _judged(t, facts, phase)
    if phase != AFTER_LOOP:  # a body call or a Do beside a clean-up: no release record holds one
        assert unproven(w, t)
        return
    assert served(w, t) == 10
    assert [(v.side, v.at) for v in w.log.values()] == [("left", 10)]


@pytest.mark.parametrize("then", ["set", "begin", "play"])
def test_a_call_between_a_clean_up_and_a_later_change_at_its_frame_is_not_served(frames, then):
    """The after-loop call stands after the clean-up and before a change the body or the next play makes at that
    frame: the value it reads is no whole frame's, and the read is refused by name."""
    t, facts = _at_end_of_a_play(then=then)
    w = _judged(t, facts, AFTER_LOOP)
    assert w.serve(t, "value") is None
    why = w.why[(id(t), "value")]
    assert why.cause == "merged-wait", why
    assert re.fullmatch(r"at frame 10 Manim makes 2 writes in turn to what it follows \(the change at once of value of "
                        r"Tracker\['t'\] at .* \(a clean-up\); the (change at once|start of the animation) of value of "
                        r"Tracker\['t'\] at .*\), and this call stands among them; this build runs no call "
                        r"between two writes at one frame", why), why
    assert w.log == {}


def test_a_finishs_resume_at_a_clean_up_is_not_served(frames):
    """Manim finishes each animation of a play and cleans it up in turn, so a finish's resume may stand before a
    clean-up at its frame or after it: not served. No scene this build builds
    reaches it yet: a play that suspends an object's updaters calls them on its copies first, which is refused with
    the same remedy (`test_the_remedy_for_a_call_on_a_plays_copy_builds`)."""
    t, facts = _at_end_of_a_play()
    w = _judged(t, facts, FINISH_RESUME)
    assert w.serve(t, "value") is None
    assert w.why[(id(t), "value")].cause == "merged"


@pytest.mark.parametrize("phase", [CALL_UPDATER, BODY_RESUME, bake.DO])
def test_a_body_call_reads_the_value_before_the_next_plays_begin(frames, phase):
    """A change made as the next play begins (an introducer's presence step) comes after the body: a body call
    reads the value before it."""
    t = tracker("t", (0, 10), (15, 15))
    w = working(t, frame=15, phase=phase)
    w.compiled = _Facts({id(t.clips("value")[1]): bake.BEGIN})
    assert served(w, t) == 14 if phase == bake.DO else unproven(w, t)  # a Do: the release's time_left


# Presence writes the compile merges at one instant (`bake._Merged`): Manim CE 0.20.1 makes a play's clean-ups first
# (`Scene.play_internal`: each animation's `finish()` and `clean_up_from_scene` in turn, scene/scene.py:1376-1378), then
# its after-loop `update_mobjects(0)` (1379-1380), then the body in the script's order, then the next play's begin
# (`compile_animation_data`: 1308, 1327-1331). No call among them is served, whatever the values (C3's ruling).


def _merged_instant(labels):
    """t: the instant at frame 10 where the compile merged writes `labels`, frames 9 and 10 holding one value."""
    t = tracker("t", (10, 10))
    clip = t.clips("value")[0]
    events = [(bake.CLEANUP if i == 0 else bake.BODY, label) for i, label in enumerate(labels)]
    facts = _Facts({}, {id(clip): bake._Merged(clip, events)})
    return t, facts, _Package(1, {(0, "value"): {9: (1.0, 0.0), 10: (1.0, 0.0)}})


@pytest.mark.parametrize("phase", [AFTER_LOOP, WAIT_ENTRY, CALL_UPDATER, BODY_RESUME, bake.DO, FINISH_RESUME])
@pytest.mark.parametrize("labels", [["off", "on"], ["on", "on"], ["off", "on", "off"]])
def test_a_call_at_merged_presence_writes_is_refused_by_name(frames, phase, labels):
    """Whatever the writes leave (an Add's on beside a replacement's off may leave the value as it was: I3), and
    though frames 9 and 10 hold one value, a call among them is refused."""
    t, facts, package = _merged_instant(labels)
    w = working(t, frame=10, phase=phase)
    w.compiled, w.evaluation = facts, package
    assert w.serve(t, "value") is None
    why = w.why[(id(t), "value")]
    # a wait parts a clean-up before the after-loop call from one change after it; else no form builds
    assert why.cause == ("merged-wait" if phase == AFTER_LOOP and len(labels) == 2 else "merged"), why
    assert why.startswith(f"at frame 10 Manim makes {len(labels)} writes in turn to what it follows ({labels[0]} "
                          "(value of Tracker['t'])"), why
    assert why.endswith("and this call stands among them; this build runs no call "
                        + ("between two writes" if len(labels) == 2 else "among several writes") + " at one frame")


@pytest.mark.parametrize("phase", [FIRST_FRAME, FRAME])
def test_a_frames_own_call_at_merged_presence_writes_is_refused(frames, phase):
    """A frame's own calls stand after every write of the instant (scene/scene.py:1366-1367), but the frame this
    build draws at an instant of several writes is not known to be Manim's (an Add at a replacement's clean-up is
    drawn otherwise): refused by name (C3's ruling), and no form is known to build."""
    t, d = ValueTracker(0.0, key="t"), Dot()
    t.node.tween("value", to=(1.0, 0.0), during=_span(10, 10))
    clip = t.node.clips("value")[0]
    w = working(t.node, d.node, frame=10, phase=phase)
    w.compiled = _Facts({}, {id(clip): bake._Merged(clip, [(bake.CLEANUP, "off"), (bake.BODY, "on")])})
    w.evaluation = _Package(2, {(0, "value"): {9: (1.0, 0.0), 10: (1.0, 0.0)}})
    with pytest.raises(DiagnosticError) as e:
        bake.Builder(w).call(d, [(lambda m: m.set_x(t.get_value()), None)], 10)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: .* reads value of Tracker\['t'\], at frame 10 Manim makes 2 writes "
                        r"in turn to what it follows \(off \(value of Tracker\['t'\]\); on \(value of "
                        r"Tracker\['t'\]\)\), and this call is that frame's own; this build runs no frame's call at a "
                        r"frame of several writes, since the frame it draws there may not be the one Manim draws\. "
                        + _NO_FORM + _FIX, str(e.value), re.S), str(e.value)
    assert w.why[(id(t.node), "value")].cause == "merged"


def test_a_read_that_follows_merged_writes_through_another_value_is_refused(frames):
    """The reach is transitive: t2 = 2 * t, and t holds merged writes at frame 10. The read of t2 is refused,
    naming t's writes."""
    t, facts, package = _merged_instant(["off", "on"])
    t2 = tracker("t2", base=t.read("value") * 2.0)
    w = working(t, t2, frame=10, phase=AFTER_LOOP)
    package.n = 2
    w.compiled, w.evaluation = facts, package
    assert w.serve(t2, "value") is None
    assert w.why[(id(t2), "value")].startswith("at frame 10 Manim makes 2 writes in turn to what it follows (off "
                                                "(value of Tracker['t']); on (value of Tracker['t']))")


def test_two_writes_at_one_frame_are_refused_though_one_leaves_its_key_as_it_was(frames):
    """A hold that ends at frame 10 (its value the same at frames 9 and 10) beside a clean-up of another value read
    there: two writes, refused (no write is left out for leaving its value as it was)."""
    t = tracker("t", (10, 10))
    s_ = tracker("s", (0, 10))
    u = tracker("u", base=t.read("value") + s_.read("value"))
    w = working(t, s_, u, frame=10, phase=AFTER_LOOP)
    w.compiled = _Facts({id(t.clips("value")[0]): bake.CLEANUP})
    w.evaluation = _Package(3, {(1, "value"): {9: (5.0, 0.0), 10: (5.0, 0.0)}})
    assert w.serve(u, "value") is None and w.why[(id(u), "value")].cause == "merged"


def test_a_finish_beside_a_begin_of_another_read_value_is_refused(frames):
    """C1 of the round's read: u = t + s, t's animation ends at frame 10 and s's begins there with s unchanged: two
    writes, refused, where serving the frame before gives t's last interpolation and Manim's after-loop call reads
    its end."""
    t = tracker("t", (0, 10))
    s_ = tracker("s", (10, 20))
    u = tracker("u", base=t.read("value") + s_.read("value"))
    w = working(t, s_, u, frame=10, phase=AFTER_LOOP)
    w.evaluation = _Package(3, {(1, "value"): {9: (0.0, 0.0), 10: (0.0, 0.0)}})
    assert w.serve(u, "value") is None and w.why[(id(u), "value")].cause == "merged-wait"


def test_the_reach_follows_an_expression_into_another_trackers_clips(frames):
    """A tracker with no clip whose base reads another tracker is served by that tracker's clips' phase."""
    t1 = tracker("t1", (0, 10), (20, 30))
    t2 = tracker("t2", base=t1.read("value") * 2.0)
    w = working(t1, t2, frame=20, phase=AFTER_LOOP)
    assert served(w, t2) == 19
    (v,) = w.log.values()
    assert v.node == 1 and v.key == "Tracker['t2']"


def test_a_reach_into_what_a_bake_writes_is_not_served(frames):
    t1 = tracker("t1", (0, 10))
    t2 = tracker("t2", base=t1.read("value") * 2.0)
    w = working(t1, t2, frame=5)
    w.written[(id(t1), "value")] = {0}
    assert w.serve(t2, "value") is None
    assert w.why[(id(t2), "value")] == "its value follows value of Tracker['t1'], which an updater's step writes"


def test_a_served_reach_a_bake_writes_into_later_is_refused_after_the_loop(frames):
    t1 = tracker("t1", (0, 10))
    t2 = tracker("t2", base=t1.read("value") * 2.0)
    w = working(t1, t2, frame=5)
    w.reader = "the updater follow"
    assert served(w, t2) == 5
    loop = bake._Loop.__new__(bake._Loop)
    loop.working, loop.writers, loop.sites = w, {(id(t1), "value"): {0}}, {}
    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: the updater follow reads value of "
                                              r"Tracker\['t2'\] at frame 5, a value an animation changes, and that "
                                              r"value follows value of Tracker\['t1'\], which an updater's step "
                                              r"writes: the scene does not show the value read once the step writes"):
        loop._refuse_served_cycle()


def test_a_box_in_the_reach_is_not_served(frames):
    d = Dot()
    t = tracker("t", base=d.node.read_box("anchor", 0))
    w = working(d.node, t, frame=5)
    assert w.serve(t, "value") is None
    assert w.why[(id(t), "value")] == ("its value follows the anchor box of Dot, which a step is not given as a "
                                        "number")


def test_a_runtime_input_in_the_reach_is_not_served(frames):
    t = tracker("t", base=runtime_input(0) + 1.0)
    w = working(t, frame=5)
    assert w.serve(t, "value") is None
    assert w.why[(id(t), "value")] == "its value follows a runtime input, which a step is not given as a number"


def test_a_step_clip_in_a_reach_is_an_internal_error(frames):
    t = tracker("t")
    t.step("value", lambda s: (s.value[0] + s.dt, 0.0), during=_span(0, 10))
    with pytest.raises(RuntimeError, match="internal: .* is a step clip in the reach of a read the bake serves"):
        working(t, frame=5).serve(t, "value")


def test_nothing_is_served_without_the_loops_evaluation(frames):
    t = tracker("t", (0, 10))
    w = bake._Working(None)
    w.frame = 5
    assert w.serve(t, "value") is None


# -- through a call: what the author's code sees ----------------------------------------------------------------

def test_a_step_reads_a_served_tracker_as_a_number(frames):
    t, d = ValueTracker(0.0, key="t"), Dot()
    t.node.tween("value", to=(1.0, 0.0), during=_span(0, 10))
    w = working(t.node, d.node, frame=5)
    seen = []

    def follow(m):
        seen.append(t.get_value())
        m.set_x(t.get_value())

    writes = bake.Builder(w).call(d, [(follow, None)], 5)
    assert seen == [105.0] and isinstance(seen[0], float)
    assert writes[(id(d.node), "translation")][1][0] == 105.0


def test_a_call_not_served_names_why(frames):
    t, d = ValueTracker(0.0, key="t"), Dot()
    t.node.tween("value", to=(1.0, 0.0), during=_span(0, 10))
    t.node.tween("value", to=(2.0, 0.0), during=_span(10, 20))
    w = working(t.node, d.node, frame=10, phase=AFTER_LOOP)
    # the facts are the loop's own reason (where the call stands), and the one remedy is that reason's
    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .* reads value of Tracker\['t'\], at frame 10 "
                                              r"Manim makes 2 writes in turn to what it follows \(the end of the "
                                              r"animation of value of Tracker\['t'\] at .*; the start of the animation "
                                              r"of value of Tracker\['t'\] at .*\), and this call stands among them; "
                                              r"this build runs no call between two writes at one frame\. Put a "
                                              r"Wait of one frame between this call "
                                              r"and the change after it at that frame \(it delays that change, and "
                                              r"everything after it, by one frame\)\. Fix: Apply the one remedy the "
                                              r"message gives"):
        bake.Builder(w).call(d, [(lambda m: m.set_x(t.get_value()), None)], 10)


def test_a_box_of_an_animated_object_is_not_served_in_a_step(frames):
    """A served value answers a property read only: the box of an object another clip moves stays a
    traced read, refused by name, though its translation could be served."""
    e, d = Dot(), Dot()
    e.node.tween("translation", to=(1.0, 0.0, 0.0), during=_span(0, 10))
    w = working(e.node, d.node, frame=5)
    assert w.serve(e.node, "translation") == (5.0, 0.0, 0.0)
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        bake.Builder(working(e.node, d.node, frame=5)).call(d, [(lambda m: m.set_x(float(e.get_x())), None)], 5)


def test_concrete_reads_serve_a_property_but_never_a_transform():
    class Source:
        def read(self, node, prop):
            return None

        def serve(self, node, prop):
            return {"translation": (2.0, 0.0, 0.0), "rotation": (0.0, 0.0, 0.0, 1.0), "angle": (0.0,),
                    "scale": (1.0, 1.0, 1.0)}.get(prop)

    d = Dot()
    reads = running.ConcreteReads(Source())
    assert reads.prop(d.node, "translation") == (2.0, 0.0, 0.0)
    assert reads.local(d.node) is None and reads.world(d.node) is None


# -- scenes (pld-ir) ----------------------------------------------------------------------------------------------

def _scene(*handles, timeline, clock="manim"):
    s = Scene(fps=FPS, frame_clock=clock)
    s.add(*handles)
    s.timeline = timeline
    return s


def _follower(t, seen=None):
    """A dt-updater that moves its dot to the tracker's value (forced through the bake)."""

    def follow(m, dt):
        v = t.get_value()
        if seen is not None:
            seen.append(v)
        m.set_x(v)

    return follow


def _two_compiles(s):
    with bake.forced(s):
        got = bake.record(s)
        bake.provide(s, got)
    return got


def _built(pld_ir, s, tmp_path, name="scene"):
    """Both compiles and the build, whose package `golden.Evaluated` verifies against what was served."""
    got = _two_compiles(s)
    with bake.forced(s):
        return got, golden.Evaluated(pld_ir, s, tmp_path, name)


def _ramps(gap: bool, clock: str = "manim", first: float = 1.0, wait: float = 1.0):
    t = ValueTracker(0.0, key="t")
    d = Dot()
    d.node.key = "d"
    d.add_updater(_follower(t))
    tl = [t.animate(run_time=1.0).set_value(first)] + ([Wait(wait)] if gap else []) + \
        [t.animate(run_time=1.0).set_value(2.0), Wait(0.5)]
    return _scene(d, timeline=Sequential(*tl), clock=clock)


@pytest.mark.parametrize("clock", ["manim", "exact"])
def test_a_scene_reading_an_animated_tracker_builds_and_draws_the_served_value(pld_ir, tmp_path, clock):
    if clock == "exact":  # the exact clock's first frame calls beside the ramp's begin: no release record holds it
        with bake.forced(s := _ramps(gap=True, clock=clock)), pytest.raises(DiagnosticError, match="no release record"):
            bake.record(s)
        return
    got, ev = _built(pld_ir, _ramps(gap=True, clock=clock), tmp_path)
    assert got.served and {v.key for v in got.served} == {"Tracker['t']"}
    for k in range(len(ev.frames)):  # the frame's last call reads the frame's value, and draws it
        assert ev.prop("d", "translation", k)[0] == pytest.approx(ev.prop("t", "value", k)[0], abs=1e-12), k


def test_the_after_loop_calls_read_the_value_just_before_the_frame(pld_ir, tmp_path):
    got, ev = _built(pld_ir, _ramps(gap=True), tmp_path)
    after = {(v.frame, v.side, v.at) for v in got.served if v.phase == AFTER_LOOP}
    assert (10, "left", 10) in after  # the first ramp ends at frame 10: its end value
    assert (20, "left", 19) in after  # the second starts at frame 20: the value held before it
    entry = {(v.frame, v.side, v.at) for v in got.served if v.phase == WAIT_ENTRY}
    assert (10, "right", 10) in entry
    held = next(v for v in got.served if v.phase == AFTER_LOOP and v.frame == 20)
    assert held.value[0] == ev.prop("t", "value", 19)[0] == 1.0


def test_back_to_back_animations_of_a_read_tracker_are_refused_where_they_meet(pld_ir):
    """The whole refusal: where the call stands is the dependency, and its one remedy (which builds:
    `test_the_remedy_for_back_to_back_animations_builds`)."""
    with bake.forced(s := _ramps(gap=False)), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: the updater follow at "
                        r"test_bake_served\.py:\d+ writes translation of Dot\['d'\] from .*, which reads value of "
                        r"Tracker\['t'\], at frame 10 Manim makes 2 writes in turn to what it follows \(the end of the "
                        r"animation of value of Tracker\['t'\] at test_bake_served\.py:\d+; the start of the animation "
                        r"of value of Tracker\['t'\] at test_bake_served\.py:\d+\), and this call stands among them; "
                        r"this build runs no call between two writes at one frame\. " + _WAIT + _FIX, str(e.value))


def test_the_remedy_for_back_to_back_animations_builds(pld_ir, tmp_path):
    """The fix line's remedy: a wait between the two animations."""
    _built(pld_ir, _ramps(gap=True), tmp_path)


def test_the_remedy_for_back_to_back_animations_builds_as_worded(pld_ir, tmp_path):
    """The remedy as the refusal words it, a Wait of one frame between the two animations
    (`test_back_to_back_animations_of_a_read_tracker_are_refused_where_they_meet`). It builds, and each frame draws
    the value it served."""
    got, ev = _built(pld_ir, _ramps(gap=True, wait=1 / FPS), tmp_path)
    assert any(v.phase == AFTER_LOOP and v.frame == 10 for v in got.served)
    for k in range(len(ev.frames)):
        assert ev.prop("d", "translation", k)[0] == pytest.approx(ev.prop("t", "value", k)[0], abs=1e-12), k


def _do_at_a_set(apart: bool):
    t = ValueTracker(0.0, key="t")
    d = Dot()
    d.node.key = "d"
    d.add_updater(lambda m, dt: m.set_x(0.0))  # reads nothing: the Do's read is the one judged
    seen = []
    tl = [Wait(1.0), t.animate(run_time=0).set_value(5.0)] + ([Wait(0.1)] if apart else []) + \
        [Do(lambda: seen.append(float(t.get_value()))), Wait(0.5)]
    return _scene(d, timeline=Sequential(*tl), clock="exact"), seen


def test_a_do_at_the_instant_a_read_tracker_is_set_is_refused(pld_ir):
    s, _ = _do_at_a_set(apart=False)
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: Do\(.*\) .*reads value of "
                                                              r"Tracker\['t'\], .*the change at once of value of "
                                                              r"Tracker\['t'\] at .* at frame 10, and this build does "
                                                              r"not know whether this call comes before that change "
                                                              r"or after it"):
        bake.record(s)


def test_the_remedy_for_a_do_at_a_set_builds_and_reads_the_set_value(pld_ir, tmp_path):
    """The fix line's remedy: the change moved by a frame from the Do."""
    s, seen = _do_at_a_set(apart=True)
    got, _ = _built(pld_ir, s, tmp_path)
    assert seen == [5.0]
    assert any(v.phase == bake.DO and v.value[0] == 5.0 for v in got.served)


def test_a_set_at_once_is_served_and_matches_the_release(pld_ir, tmp_path):
    """A tracker set at once (`.animate(run_time=0).set_value`) between a one-second wait and a 0.1 s wait, read by an
    updater at every call and by a `Do` after the short wait, reads what the release reads
    (tests/parity/goldens/m1b_served_release_set_at_once.jsonl): the set's form is on the allow-list by that row."""
    row = _release_rows("m1b_served_release_set_at_once.jsonl")[0]["calls"]
    for clock in ("manim", "exact"):  # the updater's calls on Manim's clock; the Do on the default clock (Manim's
        t = ValueTracker(0.0, key="t")  # places no Do among a frame's calls yet), where the updater reads nothing
        d = Dot()
        d.node.key = "d"
        calls, at_do = [], []

        def look(m, dt, t=t, calls=calls, reads=clock == "manim"):
            if reads:
                calls.append(float(t.get_value()))
            m.set_x(0.0)

        d.add_updater(look)
        do = [Do(lambda t=t, at_do=at_do: at_do.append(float(t.get_value())))] if clock == "exact" else []
        s = _scene(d, timeline=Sequential(Wait(1.0), t.animate(run_time=0).set_value(5.0), Wait(0.1), *do, Wait(0.5)),
                   clock=clock)
        _built(pld_ir, s, tmp_path, name=clock)
        if clock == "manim":
            assert calls == [c["value"] for c in row if c["in"] != "do"]
        else:
            assert at_do == [c["value"] for c in row if c["in"] == "do"]


def _once_row(scene: str) -> dict:
    return next(r for r in _release_rows("m1b_release_at_once.jsonl") if r["scene"] == scene)


@pytest.mark.parametrize("scene,opacity", [("set_fill_once_02", 0.2), ("set_fill_once_05", 0.5),
                                           ("set_fill_once_09", 0.9)])
def test_a_dots_fill_set_at_once_is_served_and_reads_what_the_release_reads(pld_ir, tmp_path, scene, opacity):
    """A dot's `.animate(run_time=0).set_fill(opacity=v)` between a one-second wait and a 0.1 s wait (Manim's
    `d.set_fill(opacity=v)` there), read by another dot's updater at every call: each call's dt and the fill opacity
    it reads are the release's (m1b_release_at_once.jsonl, whose record of that call admits the scene)."""
    d, m = Dot(), Dot()
    d.node.key, m.node.key = "d", "m"
    calls = []

    def look(mob, dt):
        calls.append([float(dt), float(d.get_fill_opacity())])
        mob.set_x(0.0)

    m.add_updater(look)
    s = _scene(d, m, timeline=Sequential(Wait(1.0), d.animate(run_time=0).set_fill(opacity=opacity), Wait(0.1),
                                         Wait(0.5)))
    _built(pld_ir, s, tmp_path)
    assert calls == [pytest.approx(c) for c in _once_row(scene)["calls"]]


def test_a_dots_x_set_at_once_after_a_call_that_reads_it_draws_what_the_release_draws(pld_ir, tmp_path):
    """test_bake_faithful.py's dot at once (`_instant_and_call(edit_first=False)`): d stepped right, its updater
    removed, then e's updater attached with a call that caches d's x, then d's x set to 4 at once. Each frame the
    release drew anew (not frame 2, a wait with nothing moving, which it repeats) holds the release's d.x and e.y
    (m1b_release_at_once.jsonl's set_x_once)."""
    from palladion import AddUpdater, RemoveUpdater
    from palladion.theme import constants as C

    d, e = Dot(), Dot((1.0, 0.0, 0.0))
    d.node.key, e.node.key = "d", "e"
    cache = []

    def step(m, dt):
        m.shift(C.RIGHT * dt)

    def follow(m, dt):
        if not cache:
            cache.append(d.get_x())
        m.set_y(cache[0])

    d.add_updater(step)
    s = _scene(d, e, timeline=Sequential(Wait(0.2), RemoveUpdater(d, step), Wait(0.1),
                                         AddUpdater(e, follow, call_updater=True), d.animate(run_time=0).set_x(4.0),
                                         Wait(0.2)))
    _, ev = _built(pld_ir, s, tmp_path)
    got = [[ev.prop("d", "translation", k)[0], ev.prop("e", "translation", k)[1]] for k in (0, 1, 3, 4)]
    assert got == [pytest.approx(r) for r in _once_row("set_x_once")["rows"]]


def test_a_dots_move_at_once_draws_what_the_release_draws(pld_ir, tmp_path):
    """A dot moved at once (`.animate(run_time=0).move_to(RIGHT)`, Manim's `e.move_to(RIGHT)`) between two waits
    beside a stepped dot: e's x at each frame is the release's (m1b_release_at_once.jsonl's move_to_once)."""
    from palladion.theme import constants as C

    d, e = Dot(), Dot()
    d.node.key, e.node.key = "d", "e"
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    s = _scene(d, e, timeline=Sequential(Wait(0.2), e.animate(run_time=0).move_to(C.RIGHT), Wait(0.2)))
    _, ev = _built(pld_ir, s, tmp_path)
    assert [[ev.prop("e", "translation", k)[0]] for k in range(4)] == \
        [pytest.approx(r) for r in _once_row("move_to_once")["rows"]]


def test_a_box_of_an_animated_object_stays_refused_and_its_remedy_builds(pld_ir, tmp_path):
    """Its remedy: read a tracker that moves with it instead of the object's position. (A shift a record runs moves
    the dot here, so the box read itself is what is refused; `.animate.set_x` no record runs refuses the scene.)"""
    from palladion.theme import constants as C

    t = ValueTracker(0.0, key="t")

    def make(move):
        e, d = Dot(), Dot()
        e.node.key, d.node.key = "e", "d"
        d.add_updater(lambda m, dt: m.set_y(e.get_x()))
        return _scene(d, e, timeline=Sequential(move(e.animate(run_time=1.0)), Wait(0.5)), clock="exact")

    s = make(lambda a: a.shift(C.RIGHT))
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*reads the anchor box of Dot"):
        bake.record(s)
    s = make(lambda a: a.set_x(1.0))
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_UPDATER_BESIDE_UNRECORDED_PLAY"):
        bake.record(s)
    d2 = Dot()
    d2.node.key = "d"
    d2.add_updater(lambda m, dt: m.set_y(t.get_value()))
    _built(pld_ir, _scene(d2, timeline=Sequential(Wait(0.5), t.animate(run_time=1.0).set_value(1.0), Wait(0.5)),
                          clock="exact"), tmp_path)


def test_a_read_that_follows_what_a_step_writes_is_refused_and_its_remedy_builds(pld_ir, tmp_path):
    """u animates to a target that reads w, which an updater writes: u's value follows a bake's write."""

    def make(follows: bool):
        w, u = ValueTracker(0.0, key="w"), ValueTracker(0.0, key="u")
        a, b = Dot(), Dot()
        a.node.key, b.node.key = "a", "b"
        a.add_updater(lambda m, dt: w.set_value(1.0))
        b.add_updater(lambda m, dt: m.set_x(u.get_value()))
        target = w.get_value() if follows else 2.0
        return _scene(a, b, w, u, timeline=Sequential(Wait(0.3), u.animate(run_time=1.0).set_value(target),
                                                       Wait(0.3)), clock="exact")

    # a target that reads a value is no number its record pins: the play is off the allow-list, and the scene is
    # refused whole first (the cause's own refusal and remedy:
    # test_each_cause_is_refused_with_its_own_facts_and_remedy_and_..._builds)
    with bake.forced(s := make(True)), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.search(r"BAKE_UPDATER_BESIDE_UNRECORDED_PLAY: .* plays " + _chain("set_value") + " at", str(e.value))
    _built(pld_ir, make(False), tmp_path)


def test_time_read_in_a_step_stays_refused_and_its_remedy_builds(pld_ir, tmp_path):
    """time() is not served; the message's one remedy, the time read from a tracker of its own, builds, and reads
    the time of each call's frame."""
    from palladion.expr import time

    d = Dot()
    d.node.key = "d"
    d.add_updater(lambda m, dt: m.set_x(1.0 if float(time()) > 0.5 else 0.0))
    s = _scene(d, timeline=Sequential(Wait(1.0)), clock="exact")
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*the scene's time, a value a "
                                                              r"step is not given as a number\. Read the time from a "
                                                              r"ValueTracker of its own, ValueTracker\(time\(\)\) "
                                                              r"added to the scene, with get_value\(\)\." + _FIX):
        bake.record(s)
    now = ValueTracker(time(), key="now")
    seen = []

    def tick(m, dt):
        seen.append(float(now.get_value()))
        m.set_x(1.0 if seen[-1] > 0.5 else 0.0)

    e = Dot()
    e.node.key = "d"
    e.add_updater(tick)
    _built(pld_ir, _scene(e, now, timeline=Sequential(Wait(1.0)), clock="manim"), tmp_path)
    assert seen[:12] == pytest.approx(RELEASE_TIME_LEFT_U[:12], abs=1e-12)  # the release's wait: t is 0 there


def _on_copies(remedy: bool):
    """A dot whose updater sets its opacity from a tracker, and a play of the dot under Manim's clock."""
    from palladion import AddUpdater, RemoveUpdater

    t = ValueTracker(0.5, key="t")
    d = Dot()
    d.node.key = "d"
    reads = []

    def fade(m, dt):
        reads.append(t.get_value())
        m.set_opacity(t.get_value())

    d.add_updater(fade)
    shift = d.animate(run_time=0.5).shift((0.0, 1.0, 0.0))
    tl = [Wait(0.3), RemoveUpdater(d, fade), shift, AddUpdater(d, fade), Wait(0.3)] if remedy else [shift, Wait(0.3)]
    return _scene(d, timeline=Sequential(*tl)), reads


def test_a_call_on_a_plays_copy_is_refused_before_it_reads(pld_ir):
    """Under Manim's clock, a play of the updater's own object calls it on the play's copies: refused before the
    call runs, so nothing is read or served there."""
    s, reads = _on_copies(remedy=False)
    copy = (r"^the updater fade is called at frame 0 on the copy of <Dot key='d'> that "
            r"<Dot key='d'>\.animate\.shift\(\.\.\.\) at test_bake_served\.py:\d+ animates .* RemoveUpdater before it "
            r"and AddUpdater after it \(this also changes what Manim draws: the object stops following during that "
            r"play\)\.$")
    with bake.forced(s), pytest.raises(UpdaterRefused, match=copy):
        bake.record(s)
    assert reads == []


def test_the_remedy_for_a_call_on_a_plays_copy_builds(pld_ir, tmp_path):
    """The refusal's remedy: the updater taken off the object for that play."""
    s, reads = _on_copies(remedy=True)
    got, _ = _built(pld_ir, s, tmp_path)
    assert reads and all(r == 0.5 for r in reads)


# -- the reach is the completed compile's, against the release ------------------------------------------------------
#
# The release's values: tests/parity/generators/m1b_served_release.py under Manim CE 0.20.1 at 10 fps, each call
# Manim makes to the reading object's updater, in order (a wait or a play: the entry call (dt 0), the first frame's
# (dt 0), one a frame, the after-loop call (dt 0)).

RELEASE_PRESENCE = [False] * 12 + [True] * 12  # the dot on the scene's list: Wait(1), add(dot), Wait(1)
# the dot on the scene's list: FadeOut(dot) (its first frame, nine frames: on; its after-loop call, after the
# clean-up that removes it: off), then Wait(1) (off)
RELEASE_REMOVAL = [True] * 10 + [False] * 13
# the same fade, a one-frame wait (its entry, its first frame, its after-loop call), then add(dot) and Wait(1)
RELEASE_READDED_APART = [True] * 10 + [False] + [False] * 3 + [True] * 12
# time + t: t ramped to 1 (linear, one second), a frozen one-frame wait (no call), t ramped to 2, Wait(0.5)
RELEASE_BETWEEN_FROZEN = [0.0, 0.2, 0.4, 0.6000000000000001, 0.8, 1.0, 1.2000000000000002, 1.4, 1.6,
                          1.7999999999999998, 2.0,
                          2.0999999999999996, 2.3, 2.5, 2.7, 2.9000000000000004, 3.1000000000000005, 3.3000000000000007,
                          3.500000000000001, 3.7000000000000006, 3.9000000000000004, 4.1000000000000005,
                          4.1000000000000005, 4.1000000000000005, 4.200000000000001, 4.300000000000001, 4.4,
                          4.500000000000001, 4.600000000000001]
RELEASE_TIME_LEFT_DO = 0.9999999999999999  # time + t in the code between the one-second wait and the play
# time + t at each call Manim makes to the updater over the first wait (its entry, its first frame, nine frames,
# its after-loop call), then over the play that ramps t (linear: its first frame, nine frames, its after-loop call)
RELEASE_TIME_LEFT_U = [0.0, 0.0, 0.1, 0.2, 0.30000000000000004, 0.4, 0.5, 0.6, 0.7, 0.7999999999999999,
                       0.8999999999999999, 0.9999999999999999,
                       0.9999999999999999, 1.2, 1.4, 1.6, 1.8000000000000003, 2.0, 2.2, 2.4000000000000004,
                       2.6000000000000005, 2.8000000000000007, 3.0000000000000004]
# the same calls reading time * t
RELEASE_TIME_LEFT_MUL = [0.0] * 13 + [0.10999999999999999, 0.24, 0.39000000000000007, 0.56, 0.7500000000000001,
                                      0.9600000000000003, 1.1900000000000004, 1.4400000000000004, 1.7100000000000006,
                                      2.0000000000000004]
RELEASE_FADE = [  # (fill, stroke) of the square: set_fill(opacity=0.5), FadeOut, Wait(0.5); all linear, 1 s
    (1.0, 1.0), (0.9500000000000001, 1.0), (0.9, 1.0), (0.85, 1.0), (0.8, 1.0), (0.75, 1.0), (0.7, 1.0),
    (0.6499999999999999, 1.0), (0.6, 1.0), (0.55, 1.0), (0.5, 1.0),
    (0.5, 1.0), (0.45, 0.9), (0.4, 0.8), (0.35, 0.7), (0.3, 0.6), (0.25, 0.5),
    (0.19999999999999996, 0.3999999999999999),
    (0.14999999999999997, 0.29999999999999993), (0.09999999999999998, 0.19999999999999996),
    (0.04999999999999999, 0.09999999999999998), (0.5, 1.0),
    (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.5, 1.0), (0.5, 1.0),
]
# the same with a one-frame wait between the two plays (tests/parity/goldens/m1b_served_release_fade_apart.jsonl):
# its three calls hold the fill's end
RELEASE_FADE_APART = RELEASE_FADE[:11] + [(0.5, 1.0)] * 3 + RELEASE_FADE[11:]


def _presence_scene():
    """A dot whose `visible` is an expression (true throughout), added between two waits; another object's
    dt-updater reads whether it shows."""
    from palladion import Add

    k = ValueTracker(1.0, key="k")
    dot, m = Dot(), Dot()
    dot.node.key, m.node.key = "dot", "m"
    dot.visible = k.get_value() > 0.5
    seen = []

    def look(mob, dt):
        on = bool(dot.visible)
        seen.append(on)
        mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    return _scene(m, k, timeline=Sequential(Wait(1.0), Add(dot), Wait(1.0))), seen


def test_a_read_of_presence_follows_what_the_compile_generates_and_matches_the_release(pld_ir, tmp_path):
    """The dot's presence is a tracker the compile generates at its end (presence), with its own steps: the read's
    reach holds them, so the first wait's after-loop call, before the dot's introduction at that frame, sees it
    absent, as the release does; the second wait's entry sees it."""
    s, seen = _presence_scene()
    got, _ = _built(pld_ir, s, tmp_path)
    assert seen == RELEASE_PRESENCE
    after = next(v for v in got.served if v.phase == AFTER_LOOP and v.frame == 10)
    assert (after.side, after.at, after.value[0]) == ("left", 9, 0.0)


def _removal_scene(then: str | None = None, timed: bool = False, expr: bool = True):
    """The dot of `_presence_scene`, on the scene's list from the start, faded out (linear, one second) and so
    removed at the fade's end, then a one-second wait. With `then` "set", the tracker its `visible` reads is set
    at once to 0 right after the fade; "apart", a frame later; "frozen", after a frozen one-frame wait. With
    `timed`, its visibility reads time() + k > 0.5; without `expr`, its `visible` is its own number."""
    from palladion.expr import time

    from palladion import FadeOut
    from palladion.rate import linear

    k = ValueTracker(1.0, key="k")
    dot, m = Dot(), Dot()
    dot.node.key, m.node.key = "dot", "m"
    if expr:
        dot.visible = (time() + k.get_value() > 0.5) if timed else (k.get_value() > 0.5)
    seen = []

    def look(mob, dt):
        on = bool(dot.visible)
        seen.append(on)
        mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    tl = [FadeOut(dot, run_time=1.0, rate_func=linear)]
    if then is not None:
        gap = {"apart": [Wait(0.1)], "frozen": [Wait(0.1, frozen_frame=True)]}.get(then, [])
        tl += gap + [k.animate(run_time=0).set_value(0.0)]
    return _scene(dot, m, k, timeline=Sequential(*tl, Wait(1.0))), seen


def test_a_read_of_presence_after_a_removal_reads_the_clean_up_and_matches_the_release(pld_ir, tmp_path):
    """FadeOut removes the dot in its clean-up, which Manim makes before the play's after-loop call: that call
    sees it gone, as the release does (RELEASE_REMOVAL, tests/parity/generators/m1b_served_release.py's removal
    under CE 0.20.1: on at frame 9, off at the after-loop call), though the removal is at the instant the wait after
    it starts. The clean-up is the one write there to what the call reads."""
    s, seen = _removal_scene(expr=False)
    got, _ = _built(pld_ir, s, tmp_path)
    assert seen == RELEASE_REMOVAL
    after = next(v for v in got.served if v.phase == AFTER_LOOP and v.frame == 10)
    assert (after.side, after.at, after.value[0]) == ("left", 10, 0.0)


def test_a_read_of_presence_after_a_removal_with_a_visibility_expression_is_refused(pld_ir):
    """With `visible` an expression, a presence tracker holds the clean-up's off and the visibility predicate's hold
    over the fade ends at the same frame: two writes at one instant, refused by name (C3's ruling), though the
    release's after-loop call reads frame 10's value (RELEASE_REMOVAL)."""
    s, _ = _removal_scene()
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:\d+ .*, which reads visible "
                        r"of Dot\['dot'\], at frame 10 Manim makes 2 writes in turn to what it follows \(the change at "
                        r"once of value of Tracker at test_bake_served\.py:\d+ \(a clean-up\); the end of the "
                        r"animation of value of Tracker at test_bake_served\.py:\d+\), and this call stands among "
                        r"them; this build runs no call between two writes at one frame\. " + _NO_FORM + _FIX,
                        str(e.value)), str(e.value)


@pytest.mark.parametrize("timed", [False, True])
def test_a_read_between_a_clean_up_and_a_set_at_its_frame_is_refused(pld_ir, timed):
    """The after-loop call stands among the frame's writes to what it reads (the presence step's off, the end of the
    visibility predicate's hold over the fade, the set; with `timed`, the value follows the time too): refused by
    name, and no form is known to build (a frame between the fade and the set leaves two writes at the fade's
    end)."""
    s, _ = _removal_scene(then="set", timed=timed)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:"
                        r"\d+ .*, which reads visible of Dot\['dot'\], at frame 10 Manim makes \d writes in turn to "
                        r"what it follows \(the change at once of value of Tracker at test_bake_served\.py:\d+ \(a "
                        r"clean-up\); .*the change at once of value of Tracker\['k'\] at test_bake_served\.py:\d+"
                        r"\), and this call stands among them; "
                        r"this build runs no call (between two writes|among several writes) at one frame\. "
                        + _NO_FORM + _FIX, str(e.value)), str(e.value)


_NO_FORM = r"No form of a call at that frame that reads this value builds yet\."
_WAIT = (r"Put a Wait of one frame between this call and the change after it at that frame \(it delays that change, "
         r"and everything after it, by one frame\)\.")
_FROZEN = (r"Put a frozen wait of one frame, Wait\(1 / fps, frozen_frame=True\), between {where} \(it delays {what}, "
           r"and everything after {after}, by one frame, and no updater runs in that frame: the scene's time moves "
           r"on a "
           r"frame that no dt reaches an updater for, so one that adds up its dt falls a frame behind it for good; a "
           r"plain one-frame Wait would call it three times there\)\.")


def _readded(apart: bool, reads: bool = True):
    """A dot faded out (linear, one second), so removed in the fade's clean-up, and added back at once after it
    (`apart`: a frame later), then a one-second wait; another object's updater reads whether the dot shows (with
    `reads`; else it reads nothing of the dot)."""
    from palladion import Add, FadeOut
    from palladion.rate import linear

    dot, m = Dot(), Dot()
    dot.node.key, m.node.key = "dot", "m"
    seen = []

    def look(mob, dt):
        on = bool(dot.visible) if reads else True
        seen.append(on)
        mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    tl = [FadeOut(dot, run_time=1.0, rate_func=linear), *([Wait(0.1)] if apart else []), Add(dot), Wait(1.0)]
    return _scene(dot, m, timeline=Sequential(*tl)), seen


def test_a_clean_up_a_same_frame_add_hides_is_refused_where_a_call_reads_between_them(pld_ir, tmp_path):
    """The compile merges the fade's removal and the add at one instant and keeps the add: the package never shows
    the dot gone, which the fade's after-loop call sees (CE 0.20.1). That call is refused, the facts first; a scene
    that reads nothing there builds; the remedy, a frame between, builds and reads what CE reads."""
    s, _ = _readded(apart=False)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:\d+ .*, which reads visible "
                        r"of Dot\['dot'\], at frame 10 Manim makes 2 writes in turn to what it follows \(the "
                        r"clean-up's "
                        r"off at test_bake_served\.py:\d+ \(visible of Dot\['dot'\]\); the body's on at "
                        r"test_bake_served\.py:\d+ \(visible of Dot\['dot'\]\)\), and this call stands among them; "
                        r"this build runs no call between two writes at one frame\. " + _WAIT + _FIX,
                        str(e.value)), str(e.value)
    s, seen = _readded(apart=False, reads=False)
    _built(pld_ir, s, tmp_path, "unread")
    assert seen
    s, seen = _readded(apart=True)
    _built(pld_ir, s, tmp_path, "apart")
    assert seen == RELEASE_READDED_APART


# -- a play no release record ran whole: the whole scene refused, whatever its updaters read (C3's ruling) -----------

def _animate(key: str, *methods: str) -> str:
    """The checkpoint's name of an `.animate` play of the object keyed `key`: its chain as written, on the object as the
    messages name it."""
    return rf"\w+\['{key}'\]\.animate" + "".join(rf"\.{m}\(\.\.\.\)" for m in methods)


def _chain(*methods: str) -> str:
    """The per-scene refusal's name of an `.animate` play: the object as Python shows it, then its chain."""
    return r"\S+(?: key='\w+'>)?\.animate" + "".join(rf"\.{m}\(\.\.\.\)" for m in methods)


def _unrecorded_message(updater: str, play: str, file: str = "test_bake_served") -> str:
    """The per-scene refusal of a scene that attaches `updater` and plays `play` in a form no record ran."""
    return (rf".*{file}\.py:\d+: BAKE_UPDATER_BESIDE_UNRECORDED_PLAY: the scene attaches the updater {updater} at "
            rf"{file}\.py:\d+ and plays {play} at {file}\.py:\d+, in a form this build has not compared with Manim "
            r"CE\. Fix: No form of this updater builds yet in a scene that plays such an animation\.")


def _reading(subject, read, tl, *, at: int | None = None, added=True):
    """A scene where another object's updater reads `read(subject)` (at its `at`-th call only, else at every
    call) through timeline `tl`; returns the scene and what was read."""
    m = Dot()
    m.node.key = "m"
    calls, seen = [], []

    def look(mob, dt):
        calls.append(None)
        if at is None or len(calls) == at:
            seen.append(read(subject))
        mob.set_x(0.0)

    m.add_updater(look)
    return _scene(*([subject] if added else []), m, timeline=Sequential(*tl)), seen


def _dots(*xs):
    out = []
    for i, x in enumerate(xs):
        d = Dot()
        d.node.key = "abcdefgh"[i]
        d.set_x(x)
        out.append(d)
    return out


def _case(name):
    """`(scene, play class)` of each scene refused for a play that morphs or removes an object."""
    from palladion import Add, Circle, FadeOut, Square, Triangle, VGroup
    from palladion.animation import ReplacementTransform, Uncreate
    from palladion.morph import Transform, TransformFromCopy
    from palladion.morph.matching import TransformMatchingShapes
    from palladion.rate import linear
    from palladion.timeline import AnimationGroup

    lin = {"run_time": 1.0, "rate_func": linear}
    vis = (lambda x: bool(x.visible))
    if name == "a replacement's source, read before its play":
        a, b = _dots(-2.0, 2.0)
        return _reading(a, vis, [Wait(1.0), ReplacementTransform(a, b, **lin), Wait(1.0)])[0], "ReplacementTransform"
    if name == "a replacement's source never added":
        a, b = _dots(-2.0, 2.0)
        s, _ = _reading(a, vis, [Wait(1.0), ReplacementTransform(a, b, **lin), Wait(1.0)], added=False)
        return s, "ReplacementTransform"
    if name == "a source added back at its replacement's clean-up":
        a, b = _dots(-2.0, 2.0)
        s, _ = _reading(a, vis, [Wait(1.0), ReplacementTransform(a, b, **lin), Add(a), Wait(1.0)], at=23)
        return s, "ReplacementTransform"
    if name in ("a group's length after its alignment", "a group's members after its alignment"):
        src = VGroup(Square(1.0), Circle())
        target = VGroup(Triangle(), Circle(0.3), Square(0.4))
        read = len if "length" in name else (lambda x: [m for m in x])
        return _reading(src, read, [Wait(1.0), Transform(src, target, **lin), Wait(1.0)], at=23)[0], "Transform"
    if name == "an updater that reads nothing the play touches":
        a, b = _dots(-2.0, 2.0)
        t = ValueTracker(0.0, key="t")
        s, _ = _reading(t, lambda x: float(x.get_value()), [Wait(1.0), Transform(a, b, **lin), Wait(1.0)])
        s.add(a)
        return s, "Transform"
    if name == "TransformFromCopy":
        a, b = _dots(-2.0, 2.0)
        return _reading(a, vis, [Wait(1.0), TransformFromCopy(a, b, **lin), Wait(1.0)])[0], "TransformFromCopy"
    if name == "a Transform inside an AnimationGroup":
        a, b, c, d = _dots(-3.0, -1.0, 1.0, 3.0)
        s, _ = _reading(c, vis, [Wait(1.0), AnimationGroup(FadeOut(c, **lin), Transform(a, b, **lin)), Wait(1.0)])
        return s, "Transform"
    if name == "Uncreate":
        a = Square(1.0)
        a.node.key = "a"
        return _reading(a, vis, [Wait(1.0), Uncreate(a, **lin), Wait(1.0)])[0], "Uncreate"
    if name == "TransformMatchingShapes":
        src, target = VGroup(Square(1.0), Circle()), VGroup(Circle().shift([2.0, 0.0, 0.0]), Square(1.0))
        return _reading(src, len, [Wait(1.0), TransformMatchingShapes(src, target, **lin), Wait(1.0)])[0], \
            "TransformMatchingShapes"
    if name == "a fade out with a shift":
        (a,) = _dots(0.0)
        return _reading(a, vis, [Wait(1.0), FadeOut(a, shift=[1.0, 0.0, 0.0], **lin), Wait(1.0)])[0], "FadeOut"
    if name == "a fade in made a remover":
        from palladion import FadeIn

        (a,) = _dots(0.0)
        return _reading(a, vis, [Wait(1.0), FadeIn(a, remover=True, **lin), Wait(1.0)])[0], "FadeIn"
    if name == "an author's subclass of FadeOut":
        class _MyFadeOut(FadeOut):
            pass

        (a,) = _dots(0.0)
        return _reading(a, vis, [Wait(1.0), _MyFadeOut(a, **lin), Wait(1.0)])[0], "_MyFadeOut"
    raise AssertionError(name)


_CASES = ["a replacement's source, read before its play", "a replacement's source never added",
          "a source added back at its replacement's clean-up", "a group's length after its alignment",
          "a group's members after its alignment", "an updater that reads nothing the play touches",
          "TransformFromCopy", "a Transform inside an AnimationGroup", "Uncreate", "TransformMatchingShapes",
          "a fade out with a shift", "a fade in made a remover", "an author's subclass of FadeOut"]


@pytest.mark.parametrize("name", _CASES)
def test_a_scene_with_a_play_that_morphs_or_removes_an_object_is_refused_whatever_its_updaters_read(pld_ir, name):
    """A scene whose updaters step in Python is refused by name where a play morphs an object (the Transform family,
    the matching and fading transforms, inside a group too) or removes one in a form no release record ran (C3's
    rulings), whatever its updaters read and wherever in the timeline: Python holds an object's members, points and
    presence as the author made them, and no read can be shown to follow such a play. The message names the updater
    and the play, and no form builds."""
    s, cls = _case(name)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_morphing_message("look", cls), str(e.value)), str(e.value)


def _morphing_message(updater: str, cls: str) -> str:
    """The per-scene refusal naming `updater` and the play `cls`: a morph, or a removal in a form no record ran."""
    if cls in ("Uncreate", "FadeOut", "FadeIn", "_MyFadeOut"):
        return _unrecorded_message(updater, cls)
    return (r".*test_bake_served\.py:\d+: BAKE_UPDATER_BESIDE_MORPH: the scene attaches the updater " + updater +
            r" at test_bake_served\.py:\d+ and plays " + cls + r" at test_bake_served\.py:\d+, which morphs an "
            r"object\. Fix: No form of this updater builds yet in a scene that morphs an object\.")


def test_the_per_scene_refusal_names_an_updater_the_scene_attaches(pld_ir):
    """The refusal names an updater that is attached, with its line: not one added and removed again before the
    timeline, and one the timeline adds (an `AddUpdater`) where no handle's calls leave one attached."""
    from palladion import AddUpdater
    from palladion.morph import Transform

    a, b = _dots(-2.0, 2.0)
    m = Dot()
    m.node.key = "m"

    def gone(mob, dt):
        mob.set_x(1.0)

    def late(mob, dt):
        mob.set_x(0.0)

    m.add_updater(gone)
    m.remove_updater(gone)
    s = _scene(a, m, timeline=Sequential(Wait(0.5), AddUpdater(m, late), Transform(a, b, run_time=1.0), Wait(0.5)))
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_morphing_message("late", "Transform"), str(e.value)), str(e.value)


def _off_the_list(name):
    """`(scene, play text)` of each scene refused for a play no record ran that morphs nothing and removes nothing."""
    from palladion import FadeIn
    from palladion.rate import linear

    lin = {"run_time": 1.0, "rate_func": linear}
    if name == "an .animate of increment_value":
        t = ValueTracker(0.0, key="t")
        s, _ = _reading(t, lambda x: float(x.get_value()), [Wait(1.0), t.animate(**lin).increment_value(1.0),
                                                            Wait(1.0)])
        return s, _chain("increment_value")
    if name == "a fade in with a shift":
        (a,) = _dots(0.0)
        s, _ = _reading(a, lambda x: bool(x.visible), [Wait(1.0), FadeIn(a, shift=[1.0, 0.0, 0.0], **lin), Wait(1.0)],
                        added=False)
        return s, "FadeIn"
    raise AssertionError(name)


@pytest.mark.parametrize("name", ["an .animate of increment_value", "a fade in with a shift"])
def test_a_scene_with_a_play_no_record_ran_is_refused_whatever_its_updaters_read(pld_ir, name):
    """In a scene with a baked updater every play is one a release record ran whole (`bake._served_play`, classes by
    identity), or the whole scene is refused by name, naming the play, and no form builds (C3's whole-scene rule)."""
    s, play = _off_the_list(name)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_unrecorded_message("look", play), str(e.value), re.S), str(e.value)


def _release_rows(name: str) -> list:
    """The rows (after the provenance line) of tests/parity/goldens/<name>."""
    lines = (ROOT / "tests" / "parity" / "goldens" / name).read_text().splitlines()
    return [json.loads(x) for x in lines[1:]]


def _shift_join(separated: bool):
    """tests/parity/goldens/m1b_v13_shift_separated.jsonl's scene: a dot shifted right twice (0.3 s each, the default
    rate; `separated`: a 0.1 s wait between), another dot's updater following its x."""
    from palladion.theme import constants as C

    a, b = Dot(), Dot()
    a.node.key, b.node.key = "a", "b"
    b.shift(C.UP)
    seen = []

    def follow(m, dt):
        x = float(a.get_x())
        m.set_x(x)
        seen.append(x)

    b.add_updater(follow)
    tl = [a.animate(run_time=0.3).shift(C.RIGHT), *([Wait(0.1)] if separated else []),
          a.animate(run_time=0.3).shift(C.RIGHT)]
    return _scene(a, b, timeline=Sequential(*tl)), seen


@pytest.mark.parametrize("separated", [True, False], ids=["separated", "joined"])
def test_a_read_of_a_shifted_objects_position_is_a_box_read(pld_ir, separated):
    """A shift by a constant vector at the default rate is on the allow-list (the release's shift_join, separated:
    tests/parity/goldens/m1b_v13_shift_separated.jsonl), but what the follower reads of the dot is its box, which this
    build serves for no object an animation moves: refused as a box read, not as a play off the list, in either
    form."""
    s, seen = _shift_join(separated)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater follow at test_bake_served\.py:\d+ .*reads the anchor box "
                        r"of Dot\['a'\], a box or position of an object an animation moves\. Read a ValueTracker that "
                        r"the same animation moves, with get_value\(\), not the object's box or position\." + _FIX,
                        str(e.value), re.S), str(e.value)
    assert not seen
    row = _release_rows("m1b_v13_shift_separated.jsonl")[0]
    assert row["case"] == "separated" and len(row["calls"]) == 11


def _fade_in():
    """tests/parity/goldens/m1b_served_release_fade_in.jsonl's scene: a square (fill 0.5) faded in (linear, one
    second) between two one-second waits, another object's updater reading whether it shows and its paint."""
    from palladion import FadeIn, Square
    from palladion.rate import linear

    a, m = Square().set_fill(opacity=0.5), Dot()
    a.node.key, m.node.key = "a", "m"
    seen = []

    def look(mob, dt):
        seen.append((bool(a.visible), float(a.get_fill_opacity()), float(a.get_stroke_opacity())))
        mob.set_x(0.0)

    m.add_updater(look)
    return _scene(m, timeline=Sequential(Wait(1.0), FadeIn(a, run_time=1.0, rate_func=linear), Wait(1.0))), seen


def test_a_read_through_a_fade_in_is_served_and_matches_the_release(pld_ir, tmp_path):
    """FadeIn (without shift, target position or scale) is on the allow-list by its release row
    (tests/parity/goldens/m1b_served_release_fade_in.jsonl): whether the square shows, and its fill and stroke
    opacity, read at every call through the wait before it, the fade and the wait after, as the release reads them."""
    s, seen = _fade_in()
    _built(pld_ir, s, tmp_path)
    row = _release_rows("m1b_served_release_fade_in.jsonl")[0]["calls"]
    assert len(seen) == len(row)
    for k, (ours, c) in enumerate(zip(seen, row, strict=True)):
        assert ours == pytest.approx((c["present"], c["fill"], c["stroke"]), abs=1e-12), (k, ours, c)


def _fade_default(fade_in: bool, cls=None):
    """tests/parity/goldens/m1b_served_release_fade_smooth.jsonl's scenes: the fade_in scene, or the square on the
    scene from the start faded out, each at the fade's default rate (smooth); `cls`: another class in the square's
    place (m1b_served_release_edges.jsonl's dot rows)."""
    from palladion import FadeIn, FadeOut, Square

    a, m = (cls or Square)().set_fill(opacity=0.5), Dot()
    a.node.key, m.node.key = "a", "m"
    seen = []

    def look(mob, dt):
        seen.append((bool(a.visible), float(a.get_fill_opacity()), float(a.get_stroke_opacity())))
        mob.set_x(0.0)

    m.add_updater(look)
    fade = FadeIn(a, run_time=1.0) if fade_in else FadeOut(a, run_time=1.0)
    return _scene(*([] if fade_in else [a]), m, timeline=Sequential(Wait(1.0), fade, Wait(1.0))), seen


@pytest.mark.parametrize("fade_in", [True, False], ids=["fade_in_smooth", "fade_out_smooth"])
def test_a_read_through_a_fade_at_its_default_rate_is_served_and_matches_the_release(pld_ir, tmp_path, fade_in):
    """The fades are on the allow-list at the linear rate and at their default (smooth) by the release's rows
    (tests/parity/goldens/m1b_served_release_fade_smooth.jsonl): whether the square shows, and its paint, read at
    every call, as the release reads them."""
    s, seen = _fade_default(fade_in)
    _built(pld_ir, s, tmp_path)
    rows = {r["scene"]: r["calls"] for r in _release_rows("m1b_served_release_fade_smooth.jsonl")}
    row = rows["fade_in_smooth" if fade_in else "fade_out_smooth"]
    assert len(seen) == len(row)
    for k, (ours, c) in enumerate(zip(seen, row, strict=True)):
        assert ours == pytest.approx((c["present"], c["fill"], c["stroke"]), abs=1e-12), (k, ours, c)


@pytest.mark.parametrize("fade_in", [True, False], ids=["fade_in_dot_smooth", "fade_out_dot_smooth"])
def test_a_read_through_a_fade_of_a_dot_at_its_default_rate_is_served_and_matches_the_release(pld_ir, tmp_path,
                                                                                              fade_in):
    """The rows of a dot faded at the default rate (m1b_served_release_edges.jsonl): whether it shows, and its paint,
    read at every call, as the release reads them."""
    s, seen = _fade_default(fade_in, Dot)
    _built(pld_ir, s, tmp_path)
    row = _edge_row("fade_in_dot_smooth" if fade_in else "fade_out_dot_smooth")["calls"]
    assert len(seen) == len(row)
    for k, (ours, c) in enumerate(zip(seen, row, strict=True)):
        assert ours == pytest.approx((c["present"], c["fill"], c["stroke"]), abs=1e-12), (k, ours, c)


def test_a_call_beside_one_write_of_a_kind_no_release_record_proves_is_refused(frames):
    """At a frame where the one write to what a body call reads is a clean-up (a play's end), no release record holds
    a body call beside it (`bake._PROVEN`): refused by name."""
    t = tracker("t", (0, 10))
    w = working(t, frame=10, phase=CALL_UPDATER)
    assert w.serve(t, "value") is None
    why = w.why[(id(t), "value")]
    assert why.cause == "unproven", why
    assert re.fullmatch(r"at frame 10 Manim makes a write to what it follows \(the end of the animation of value of "
                        r"Tracker\['t'\] at .*\), and this build has no release record of a call where this one "
                        r"stands beside such a write", why), why


# -- a call at an instant of several changes: refused only where its writes touch what Manim changes there --------

def _at_an_add(updater: str):
    """A tracker ramped over one second, then at its end (frame 10) a dot added again (Add), then a one-second wait:
    two changes at frame 10, the ramp's end and the Add. `updater`: on the added dot, a dt-only step ("subject"); on
    another dot, the same step ("unrelated"); on the added dot, a counter that writes nothing ("counter"); on another
    dot, a write of the added dot ("write")."""
    from palladion import Add
    from palladion.theme import constants as C
    from palladion.rate import linear

    t, d, e = ValueTracker(0.0, key="t"), Dot(), Dot()
    d.node.key, e.node.key = "d", "e"
    count = []

    def shift(m, dt):
        m.shift(C.RIGHT * dt)

    def counter(m, dt):
        count.append(dt)

    def push(m, dt):
        d.set_x(1.0)

    {"subject": (d, shift), "unrelated": (e, shift), "counter": (d, counter), "write": (e, push)}[updater][0] \
        .add_updater({"subject": shift, "unrelated": shift, "counter": counter, "write": push}[updater])
    tl = [t.animate(run_time=1.0, rate_func=linear).set_value(1.0), Add(d), Wait(1.0)]
    return _scene(t, d, e, timeline=Sequential(*tl)), count


@pytest.mark.parametrize("updater", ["unrelated", "counter"])
def test_a_call_at_an_instant_of_several_changes_that_touches_none_of_them_runs(pld_ir, tmp_path, updater):
    """A dt-only step of an object nothing changes at frame 10, or a counter that writes nothing, runs there as it
    does on main."""
    s, count = _at_an_add(updater)
    _built(pld_ir, s, tmp_path)
    assert updater != "counter" or count


@pytest.mark.parametrize("updater", ["subject", "write"])
def test_a_call_at_an_instant_of_several_changes_that_writes_what_one_changes_is_refused(pld_ir, updater):
    """At frame 10 Manim ends the ramp and adds the dot again; a call there that writes the dot (its own dt-only step,
    or another object's updater) stands among those changes in an order this build does not follow: refused by
    name."""
    s, _ = _at_an_add(updater)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_LIVE_OBJECT_WRITE: the updater (shift|push) writes translation of Dot\['d'\] at "
                        r"frame 10, where Manim makes 2 changes in turn, .*Add.* at test_bake_served\.py:\d+ changing "
                        r"Dot\['d'\] among them, and this call stands among them in an order this build does not "
                        r"follow\. No form of this write builds yet\..*", str(e.value), re.S), str(e.value)


def _finish_order(reverse: bool):
    """A dot whose updater follows a tracker in x (attached first), then one play of Indicate on it beside the
    tracker animated to 3 (linear, one second; `reverse`: the tracker's animation first), then a half-second wait."""
    from palladion.animation import Indicate
    from palladion.rate import linear
    from palladion.timeline import Parallel

    t, r = ValueTracker(0.0, key="t"), Dot()
    r.node.key = "r"
    seen = []

    def follow(m, dt):
        seen.append(float(t.get_value()))
        m.set_x(t.get_value())

    r.add_updater(follow)
    anims = [Indicate(r), t.animate(run_time=1.0, rate_func=linear).set_value(3.0)]
    if reverse:
        anims.reverse()
    return _scene(r, t, timeline=Sequential(Parallel(*anims), Wait(0.5))), seen


@pytest.mark.parametrize("reverse", [False, True])
def test_a_finishs_resume_beside_another_animation_of_what_it_reads_is_refused(pld_ir, reverse):
    """Manim finishes a play's animations one by one (scene/scene.py:1376-1380): Indicate's finish resumes the dot's
    updating, which calls the follower, before or after the tracker's finish by the play's order (the release's
    finish_order rows: 2.7 where Indicate is first, 3.0 where it is second). Neither is served: the play calls the
    follower on Indicate's copies first, which is refused before it reads, and the finish's resume, where it is
    reached, stands among the finishes
    (`test_a_finishs_resume_where_a_clip_ends_is_not_served`)."""
    s, seen = _finish_order(reverse)
    with bake.forced(s), pytest.raises((UpdaterRefused, DiagnosticError)):
        bake.record(s)
    assert 2.7 not in seen and 3.0 not in seen


def test_an_updater_following_a_tracker_during_its_animation_is_served_on_ordinary_frames(pld_ir, tmp_path):
    """Only an instant of several writes is refused: on a play's own frames the call stands after
    every interpolation (Manim CE 0.20.1, scene/scene.py:1366-1367), and reads that frame's value, served."""
    got, _ = _built(pld_ir, _ramps(gap=True), tmp_path)
    frames = [v for v in got.served if v.phase == FRAME]
    assert len(frames) >= 18 and all((v.side, v.at) == ("right", v.frame) for v in frames), frames


def _back_to_back_timed(frozen: bool):
    """u = time() + t, t ramped to 1 and then to 2 (linear, one second each; `frozen`: a frozen one-frame wait
    between), then a half-second wait; a dt-updater reads u."""
    from palladion.expr import time
    from palladion.rate import linear

    t = ValueTracker(0.0, key="t")
    u = ValueTracker(time() + t.get_value(), key="u")
    d = Dot()
    d.node.key = "d"
    seen = []

    def look(m, dt):
        seen.append(float(u.get_value()))
        m.set_x(0.0)

    d.add_updater(look)
    gap = [Wait(0.1, frozen_frame=True)] if frozen else []
    tl = [t.animate(run_time=1.0, rate_func=linear).set_value(1.0), *gap,
          t.animate(run_time=1.0, rate_func=linear).set_value(2.0), Wait(0.5)]
    return _scene(d, u, t, timeline=Sequential(*tl)), seen


def test_back_to_back_animations_of_a_value_that_reads_the_time_have_the_frozen_wait_remedy(pld_ir, tmp_path):
    """A plain wait between the two animations leaves the second starting right after that wait's after-loop call,
    which reads time + t between two frames: the one remedy is a frozen wait. It builds with the same updater, and
    reads what CE 0.20.1 reads with that remedy."""
    s, _ = _back_to_back_timed(frozen=False)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: .*reads value of Tracker\['u'\], at frame 10 Manim makes 2 writes in "
                        r"turn to what it follows \(the end of the animation of value of Tracker\['t'\] at .*; the "
                        r"start "
                        r"of the animation of value of Tracker\['t'\] at .*\), and this call stands among them; "
                        r"this build runs no call between two writes at one frame\. "
                        + _FROZEN.format(where="this call and the change after it at that frame", what="that change",
                                         after="it") + _FIX, str(e.value)), str(e.value)
    s, seen = _back_to_back_timed(frozen=True)
    _built(pld_ir, s, tmp_path)
    assert seen == pytest.approx(RELEASE_BETWEEN_FROZEN, abs=1e-12)


def _time_left(clock: str, remedy: bool = False, mul: bool = False):
    """u = time() + t, t a tracker at 0 that a play (linear) starts to move right after a one-second wait; read by
    the code between the wait and the play (a `Do`, on the default clock), or by a dt-updater (Manim's clock). The
    remedy: the time read from a tracker of its own and t from its own, and the two added."""
    from palladion.expr import time
    from palladion.rate import linear

    t = ValueTracker(0.0, key="t")
    u = ValueTracker(time() * t.get_value() if mul else time() + t.get_value(), key="u")
    now = ValueTracker(time(), key="now")
    d = Dot()
    d.node.key = "d"
    seen = []

    def read():
        if not remedy:
            return float(u.get_value())
        a, b = float(now.get_value()), float(t.get_value())
        return a * b if mul else a + b

    between = []
    if clock == "exact":
        d.add_updater(lambda m, dt: m.set_x(0.0))
        between = [Do(lambda: seen.append(read()))]
    else:
        def look(m, dt):
            seen.append(read())
            m.set_x(0.0)

        d.add_updater(look)
    tl = [Wait(1.0), *between, t.animate(run_time=1.0, rate_func=linear).set_value(1.0), Wait(0.5)]
    return _scene(d, u, t, now, timeline=Sequential(*tl), clock=clock), seen


@pytest.mark.parametrize("clock", ["exact", "manim"], ids=["a Do", "an after-loop call"])
def test_a_read_of_time_where_a_change_starts_is_refused_not_taken_from_the_frame_before(pld_ir, clock):
    """The time runs on between two frames, so the value just before a change at frame 10 is not frame 9's (0.9)
    but time 1.0 with t before the change (the release: 0.9999999999999999). That value is no frame's, and the
    read is refused by name, with its one remedy."""
    s, seen = _time_left(clock)
    remedy = _TIME_CHANGE
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*reads value of "
                                                              r"Tracker\['u'\], it follows the scene's time, "
                                                              r"which runs on from frame 9 to frame 10, and the "
                                                              r"animation of value of Tracker\['t'\] at .* changes "
                                                              r"it at frame 10, so the value just before that change "
                                                              r"is the value at neither frame\. " + remedy):
        bake.record(s)
    if clock == "exact":
        assert seen == []  # the Do read nothing


_TIME_CHANGE = (r"Read the time from a ValueTracker of its own, ValueTracker\(time\(\)\) added to the scene, and the "
                r"rest of the value from ValueTrackers without the time, each with get_value\(\), and compute the "
                r"value from those reads as its expression does\.")


@pytest.mark.parametrize("clock", ["exact", "manim"], ids=["a Do", "an after-loop call"])
def test_a_product_of_time_is_recomputed_from_the_two_reads_and_reads_the_releases_values(pld_ir, tmp_path, clock):
    """u = time() * t: refused where t starts to change, with the one remedy, which computes the value from the two
    reads as the expression does (a product here, not a sum); it builds and reads CE 0.20.1's time * t."""
    s, _ = _time_left(clock, mul=True)
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*it follows the scene's time, "
                                                              r".*\. "
                                                              + _TIME_CHANGE):
        bake.record(s)
    s, seen = _time_left(clock, remedy=True, mul=True)
    _built(pld_ir, s, tmp_path)
    if clock == "exact":
        assert seen == [0.0]
    else:
        assert seen[:len(RELEASE_TIME_LEFT_MUL)] == pytest.approx(RELEASE_TIME_LEFT_MUL, abs=1e-12)


@pytest.mark.parametrize("clock", ["exact", "manim"], ids=["a Do", "an after-loop call"])
def test_the_remedy_for_a_read_of_time_at_a_change_builds_and_reads_the_releases_values(pld_ir, tmp_path, clock):
    """The remedy builds, changes no timing, and reads what the release's own read of time + t gives at each call
    (to the last bits of Manim's sum of its frames' times): the time tracker at the frame of the call, and t
    before the play that starts there."""
    s, seen = _time_left(clock, remedy=True)
    _built(pld_ir, s, tmp_path)
    if clock == "exact":
        assert seen == [pytest.approx(RELEASE_TIME_LEFT_DO, abs=1e-12)]
    else:
        assert seen[:len(RELEASE_TIME_LEFT_U)] == pytest.approx(RELEASE_TIME_LEFT_U, abs=1e-12)


def _fade(group: bool, apart: bool = False, stroke: bool = False):
    """A square whose fill is set to 0.5 and which then fades out (alone, or as the member of an object that holds
    it and that the fade takes; `apart`: a one-frame wait between the two), while another object's updater reads its
    fill and stroke opacity (`stroke`: its stroke opacity alone)."""
    from palladion import FadeOut, Square, VGroup
    from palladion.rate import linear

    a = Square().set_fill(opacity=1.0)
    a.node.key = "a"
    subject = a
    if group:  # as the release's row plays it (fade_group_apart): a VGroup of the square, a grouping with no node
        subject = VGroup(a)
    m = Dot()
    m.node.key = "m"
    seen = []

    def look(mob, dt):
        seen.append(float(a.get_stroke_opacity()) if stroke else
                    (float(a.get_fill_opacity()), float(a.get_stroke_opacity())))
        mob.set_x(0.0)

    m.add_updater(look)
    tl = [a.animate(run_time=1.0, rate_func=linear).set_fill(opacity=0.5), *([Wait(1 / FPS)] if apart else []),
          FadeOut(subject, run_time=1.0, rate_func=linear), Wait(0.5)]
    return _scene(subject, m, timeline=Sequential(*tl)), seen


@pytest.mark.parametrize("group", [False, True], ids=["the square faded", "the object holding it faded"])
def test_a_paint_read_under_a_fade_composes_the_opacity_and_matches_the_release(pld_ir, tmp_path, group):
    """A fade writes the node's opacity (or its holder's), which multiplies what the square paints; Manim's fade
    writes the paint itself. A paint read composes the two, so halfway through the fade the fill reads 0.25 and
    the stroke 0.5, as the release reads them, call by call. A frame between the two plays (the remedy of
    `test_a_paint_read_where_one_factor_ends_as_another_begins_is_refused`) keeps their writes apart."""
    s, seen = _fade(group, apart=True)
    got, _ = _built(pld_ir, s, tmp_path)
    assert len(seen) == len(RELEASE_FADE_APART)
    for k, (ours, theirs) in enumerate(zip(seen, RELEASE_FADE_APART, strict=True)):
        assert ours == pytest.approx(theirs, abs=1e-12), (k, ours, theirs)
    assert seen[19] == (0.25, 0.5)  # halfway: the fade's fifth frame
    assert {"opacity", "fill_opacity"} <= {v.prop for v in got.served}  # each factor served, and verified


@pytest.mark.parametrize("group", [False, True], ids=["the square faded", "the object holding it faded"])
def test_a_paint_read_where_one_factor_ends_as_another_begins_is_refused(pld_ir, group):
    """The fill's animation ends at frame 10 as the fade begins there: each factor of the paint read alone holds one
    write at that instant, but what is read, their product, holds two, so the call between them (the fill's
    after-loop call) is refused by name. Its remedy, a frame between the two plays, builds and reads what the
    release reads (`test_a_paint_read_under_a_fade_composes_the_opacity_and_matches_the_release`)."""
    s, _ = _fade(group)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:\d+ .*, which reads "
                        r"fill_opacity of Square\['a'\], at frame 10 Manim makes 2 writes in turn to what it follows "
                        r"\(the end of the animation of fill_opacity of Square\['a'\] at test_bake_served\.py:\d+; the "
                        r"start of the animation of opacity of .* at test_bake_served\.py:\d+\), and this call stands "
                        r"among them; this build runs no call between two writes at one frame\. " + _WAIT + _FIX,
                        str(e.value), re.S), str(e.value)


@pytest.mark.parametrize("group", [False, True], ids=["the square faded", "the object holding it faded"])
def test_a_paint_read_beside_two_plays_on_its_object_is_refused_though_its_reach_holds_one(pld_ir, tmp_path, group):
    """Read alone, the stroke's reach holds one write at frame 10, the fade's begin (the opacity it multiplies by),
    and none of the fill's animation, which ends there. But both plays change the square there, and Manim's play
    rewrites its whole object from its copies at its begin and its finish, so the call between them is refused as
    one among two writes, each play counted once (C3's ruling). The remedy, a frame between the two plays, builds
    and reads the release's stroke (RELEASE_FADE_APART)."""
    s, seen = _fade(group, stroke=True)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:\d+ .*, which reads "
                        r"stroke_opacity of Square\['a'\], at frame 10 Manim makes 2 writes in turn to what it follows "
                        r"\(the end of .*\.animate\.set_fill\(\.\.\.\) at test_bake_served\.py:\d+; the "
                        r"start of the animation of opacity of .* at test_bake_served\.py:\d+\), and this call stands "
                        r"among them; this build runs no call between two writes at one frame\. " + _WAIT + _FIX,
                        str(e.value), re.S), str(e.value)
    s, seen = _fade(group, apart=True, stroke=True)
    _built(pld_ir, s, tmp_path)
    assert seen == pytest.approx([stroke for _, stroke in RELEASE_FADE_APART], abs=1e-12)


def test_a_scene_whose_read_follows_what_a_play_no_record_ran_plays_is_refused(pld_ir):
    """A tracker whose value is an expression of another's, which a play no record ran animates (an `.animate` of
    `increment_value`): the whole scene is refused by name, naming the play, though no play touches the tracker
    read."""
    t = ValueTracker(0.0, key="t")
    u = ValueTracker(2 * t.get_value(), key="u")
    m = Dot()
    m.node.key = "m"
    seen = []

    def look(mob, dt):
        seen.append(float(u.get_value()))
        mob.set_x(0.0)

    m.add_updater(look)
    s = _scene(t, u, m, timeline=Sequential(Wait(0.5), t.animate(run_time=0.5).increment_value(1.0), Wait(0.5)))
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_unrecorded_message("look", _chain("increment_value")), str(e.value), re.S), str(e.value)
    assert not seen


def test_an_entry_of_the_allow_list_with_another_classs_presence_is_off_it():
    """An entry is its class with that class's own presence (Manim's introducer and remover flags): a fade or an Add
    made a remover, or a fade out made an introducer, is not the play its release record proves."""
    from palladion import Add, FadeIn, FadeOut, Square
    from palladion.rate import linear

    a, sq = Dot(), Square()
    assert bake._served_play(FadeIn(sq, rate_func=linear)) and bake._served_play(FadeOut(a, rate_func=linear)) and \
        bake._served_play(Add(a))
    assert not bake._served_play(FadeIn(sq, remover=True, rate_func=linear))
    assert not bake._served_play(FadeOut(a, introducer=True, rate_func=linear))
    assert not bake._served_play(Add(a, remover=True))


def _departures():
    """`(play, the record its form departs from)` for each parameter no record pins, beside each record's own form,
    which is served."""
    from palladion import Add, Circle, FadeIn, FadeOut, Square, VGroup, VMobject
    from palladion.rate import linear, smooth, there_and_back
    from palladion.theme import constants as C

    a, sq, t, u = Dot(), Square(), ValueTracker(0.0), ValueTracker(1.0)
    holder, holder_circle = VMobject(), VMobject()
    holder.add(Square())
    holder_circle.add(Circle())
    lin = {"run_time": 1.0, "rate_func": linear}
    once = "m1b_release_at_once.jsonl"
    fade_in, removal, cloud = "m1b_served_release_fade_in.jsonl (linear)", "removal (linear)", "m1b_cloud.jsonl"
    fill, shift = "m1b_served_release_fade_apart.jsonl's set_fill (linear)", "m1b_v13_shift_separated.jsonl (smooth)"
    served = [Add(a), FadeIn(sq, **lin), FadeOut(a, **lin), FadeIn(sq, run_time=1.0), FadeOut(sq, run_time=1.0),
              FadeOut(sq, **lin), FadeOut(VGroup(Square()), **lin),
              t.animate(run_time=1.0).set_value(1.0),
              t.animate(**lin).set_value(2.0), sq.animate(**lin).set_fill(opacity=0.5),
              a.animate(run_time=0.3).shift(C.RIGHT), Dot().animate(**lin).set_fill(opacity=0.2),
              Dot().animate(run_time=1.0).set_fill(opacity=0.2), FadeOut(Dot(), run_time=1.0), FadeIn(Dot(), run_time=1.0),
              Square().animate(run_time=0.3).shift(C.RIGHT),
              Add(a, run_time=1.0),  # m1b_release_holds.jsonl's add_timed: an Add held for a second
              # m1b_release_at_once.jsonl's: a dot's method called at once, at the arguments the release called it with
              a.animate(run_time=0).set_x(4.0), a.animate(run_time=0).move_to(C.RIGHT),
              Dot().animate(run_time=0).set_fill(opacity=0.5)]
    refused = [
        (FadeIn(sq, run_time=1.0, rate_func=there_and_back), fade_in),
        (FadeIn(sq, reverse_rate_function=True, **lin), fade_in),
        (FadeIn(sq, lag_ratio=0.5, **lin), fade_in),
        (FadeIn(sq, suspend_mobject_updating=False, **lin), fade_in),
        (FadeIn(sq, run_time=(0.5, 2.0), rate_func=linear), fade_in + ": an elastic run time"),
        (FadeIn(sq, scale=0.5, **lin), fade_in),
        (FadeOut(a, run_time=1.0, rate_func=there_and_back), removal),
        (FadeOut(a, target_position=[1.0, 0.0, 0.0], **lin), removal),
        (FadeOut(a, lag_ratio=0.2, **lin), removal),
        (Add(a, rate_func=linear), "presence"),
        (Add(a, run_time=1.0, rate_func=linear), "add_timed (smooth)"),
        (t.animate(run_time=1.0, rate_func=there_and_back).set_value(1.0), cloud),
        (t.animate(run_time=1.0, lag_ratio=0.5).set_value(1.0), cloud),
        (t.animate(run_time=1.0).set_value(u.get_value()), cloud + ": a value that is no number"),
        (sq.animate(run_time=1.0, rate_func=smooth).set_fill(opacity=0.5), fill),
        (sq.animate(**lin).set_fill(opacity=0.5, family=False), fill),
        (sq.animate(**lin).set_fill("#ff0000", opacity=0.5), fill),
        (a.animate(run_time=0.3, rate_func=linear).shift(C.RIGHT), shift),
        (a.animate(run_time=0.3, suspend_mobject_updating=False).shift(C.RIGHT), shift),
        (a.animate(run_time=0).set_x(3.0), once + ": set_x(4.0), its argument as given"),
        (a.animate(run_time=0).set_fill(opacity=0.3), once + ": opacity 0.2, 0.5 or 0.9"),
        (a.animate(run_time=0).set_fill(opacity=0.5, family=False), once),
        (a.animate(run_time=0, rate_func=linear).set_x(4.0), once + " (smooth)"),
        (a.animate(run_time=0).set_x(4.0).set_y(1.0), once + ": one call"),
        (sq.animate(run_time=0).set_x(4.0), once + ": a Dot"),
        # forms no single record has (its subject, or its subject with its rate)
        (Add(Circle()), "presence: a Dot, a Square"),
        (FadeOut(Circle(), **lin), removal + ": a Dot, a Square, a VGroup holding a Square"),
        (FadeOut(holder, **lin), "fade_group_apart: a VGroup holding a Square, not a VMobject"),
        (FadeOut(holder_circle, **lin), "fade_group_apart: a VGroup holding a Square"),
        (FadeOut(a, sq, **lin), removal + ": one subject"),
        (FadeIn(a, **lin), fade_in + ": a Square"),
        (t.animate(run_time=1.0).shift(C.RIGHT), shift + ": a Dot, not a tracker (Manim keeps its value in its point)"),
        (Circle().animate(run_time=0.3).shift(C.RIGHT), shift + ": a Dot or a Square"),
        (Circle().animate(**lin).set_fill(opacity=0.5), fill + ": a Square"),
    ]
    return served, refused


def test_shrink_to_center_is_no_remover_as_in_the_release():
    """Manim CE 0.20.1's ShrinkToCenter leaves its object on the scene (`is_remover()` is False): no morph and no
    remover here either (a scene with one is refused only as a play no record ran, not as a morph)."""
    from palladion import Square
    from palladion.animation import ShrinkToCenter
    from palladion.timeline.animation import manim_flags

    play = ShrinkToCenter(Square())
    assert not bake._morphs(play) and manim_flags(play)[1] is False


def test_a_shift_of_a_tracker_is_off_the_allow_list_and_its_scene_is_refused(pld_ir):
    """Manim keeps a tracker's value in its point's x, so shifting it moves its value (here from 1 to 2); this build's
    shift writes the tracker's translation and would serve 1. No record shifts a tracker, so the scene is refused
    by name."""
    from palladion.theme import constants as C

    t = ValueTracker(0.0, key="t")
    s, _ = _reading(t, lambda x: float(x.get_value()),
                    [t.animate.set_value(1.0), Wait(0.5), t.animate(run_time=0.3).shift(C.RIGHT), Wait(0.5)])
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_unrecorded_message("look", _chain("shift")), str(e.value), re.S), str(e.value)


def test_a_shift_of_a_tracker_never_set_is_refused_though_the_package_holds_no_clip_of_its_value(pld_ir):
    """Manim moves a tracker's value with its point, so a tracker at 1 shifted right reads 2 at the shift's end;
    this build's shift writes the tracker's translation, and its value has no clip, so the read would be the
    constant 1. The scene is refused whole, before any read (C3's whole-scene rule)."""
    from palladion.theme import constants as C

    t = ValueTracker(1.0, key="t")
    s, _ = _reading(t, lambda x: float(x.get_value()), [t.animate(run_time=0.3).shift(C.RIGHT), Wait(0.5)])
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_unrecorded_message("look", _chain("shift")), str(e.value), re.S), str(e.value)


def test_every_admission_traces_to_a_record_a_golden_row_ran():
    """Each play the list admits is admitted by one record: a `plays` entry of a row of one of the goldens
    (`bake._RECORD_FILES`), as the release ran that row (tests/parity/generators/_ce_plays.py)."""
    served, _ = _departures()
    for play in served:
        f, row, rec = bake._admitting(play)
        assert f in bake._RECORD_FILES
        rows = json.loads((ROOT / "tests" / "parity" / "goldens" / f).read_text())["cases"] if f.endswith(".json") \
            else _release_rows(f)
        assert any(r.get("scene", r.get("name", "counts")) == row and rec in r.get("plays", ()) for r in rows), \
            (play, f, row)


def test_a_fade_out_of_a_group_is_admitted_as_its_row_ran_it_and_a_pairing_no_row_ran_is_not():
    """fade_group's row plays FadeOut(VGroup(a)), a VGroup of a square: that form is admitted. A FadeOut of a dot at
    the default rate (smooth) is admitted only by rows that run that pairing (fade_out_dot_smooth's, and
    updater_calls.json's cases that fade a dot out): without them, the rows that run a dot (linear) and those that run
    the default rate (a square) admit no such pairing."""
    from palladion import FadeOut, Square, VGroup
    from palladion.rate import linear

    _, row, rec = bake._admitting(FadeOut(VGroup(Square()), run_time=1.0, rate_func=linear))
    assert row in ("fade_group", "fade_group_apart") and rec["subjects"] == [["VGroup", [["Square", []]]]]
    play = FadeOut(Dot(), run_time=1.0)
    assert bake._admitting(play)[1] == "fade_out_dot_smooth"
    others = [r for r in bake._records() if r[1] != "fade_out_dot_smooth" and r[0] != "updater_calls.json"]
    assert bake._admitting(play, others) is None
    assert bake._admitting(FadeOut(Dot(), run_time=1.0, rate_func=linear), others) is not None
    assert bake._admitting(FadeOut(Square(), run_time=1.0), others) is not None


def test_a_record_whose_row_is_deleted_stops_admitting():
    from palladion import FadeOut, Square

    play = FadeOut(Square(), run_time=1.0)  # fade_out_smooth's form, and only its row's
    records = bake._records()
    assert bake._admitting(play, records)[1] == "fade_out_smooth"
    assert bake._admitting(play, [r for r in records if r[1] != "fade_out_smooth"]) is None


def test_each_name_of_the_table_is_one_the_release_ran_and_resolves_one_to_one():
    """Each CE name of `bake._names()` is one a record uses (the release ran it, so it resolves on its side), each
    resolves to an object here, and no two names of a kind share one."""
    used = {k: set() for k in ("play", "call", "class", "rate", "method")}

    def classes(shape):
        used["class"].add(shape[0])
        for m in shape[1]:
            classes(m)

    for _, _, rec in bake._records():
        if "play" in rec:
            used["play"].add(rec["play"])
            used["rate"].add(rec["rate_func"])
        else:
            used["call"].add(rec["call"])
        for shape in rec["subjects"]:
            classes(shape)
        used["method"].update(m[0] for m in rec.get("methods", ()))
    for kind, table in bake._names().items():
        assert set(table) <= used[kind], (kind, set(table) - used[kind])
        assert all(o is not None for o in table.values()) and len({id(o) for o in table.values()}) == len(table)
    assert all(fn.__name__ == name for name, fn in bake._names()["method"].items())
    assert all(fn.__name__ == name.rpartition(".")[2]
               for name, fn in bake._names()["call"].items() if name != "Scene.add")


# Each play, call and `.animate` method the table can admit, beside the Manim CE 0.20.1 source (under manim/) read as
# writing none of an object's submobjects (its family), its radius or its sheen_direction: the reads the checkpoint
# (`callform.Call.unanswered`) does not see, so a form that wrote one would be served a stale value. Shared by the
# Transforms: `Transform.begin` aligns the object with a copy of its target (animation/transform.py:199-211), which
# changes no structure where the target is a copy of the object; `Mobject.interpolate` (mobject/mobject.py:3006)
# writes points and `interpolate_color`, which interpolates sheen_direction (mobject/types/vectorized_mobject.py:
# 1868-1877) between two equal values. A new entry is read the same way before it joins.
_ADMISSIBLE = {
    ("play", "FadeIn"): "animation/fading.py:98: a _Fade (34) from a copy faded, shifted and scaled "
                        "(_create_faded_mobject, 77-96) to the object",
    ("play", "FadeOut"): "animation/fading.py:146: a _Fade to such a copy; its clean-up removes it from the scene's "
                         "list and interpolates to 0 (190-192)",
    ("play", "_MethodAnimation"): "animation/transform.py:442: a MoveToTarget to a copy the methods made, which its "
                                  "finish applies again (447-450); the methods are the table's",
    ("play", "Create"): "animation/creation.py:140: ShowPartial.interpolate_submobject's pointwise_become_partial "
                        "(mobject/types/vectorized_mobject.py:1892) writes points alone",
    ("play", "Add"): "animation/animation.py:641: its begin, finish and clean-up do nothing",
    ("play", "AnimationGroup"): "animation/composition.py:86-114: begins, finishes and cleans up its members (each "
                                "admitted on its own), and suspends and resumes its group's updating",
    ("play", "Wait"): "animation/animation.py:584: its begin, finish and clean-up do nothing (625-632)",
    ("play", "Indicate"): "animation/indication.py:125: a Transform to a copy scaled and coloured (create_target, "
                          "164-168)",
    ("call", "Scene.add"): "scene/scene.py:479: edits the scene's list, not the objects",
    ("call", "ValueTracker.set_value"): "mobject/value_tracker.py:88: writes points[0, 0]",
    ("call", "Mobject.set_x"): "mobject/mobject.py:1862: set_coord (1855), a shift",
    ("call", "Mobject.move_to"): "mobject/mobject.py:1880: a shift",
    ("call", "VMobject.set_fill"): "mobject/types/vectorized_mobject.py:277: the fill colour and opacity, down the "
                                   "family it has",
    ("method", "set_value"): "as the call ValueTracker.set_value",
    ("method", "set_fill"): "as the call VMobject.set_fill",
    ("method", "shift"): "mobject/mobject.py:1242: points alone",
}


def test_what_the_table_can_admit_is_a_closed_list_read_against_the_release():
    """A tripwire: the plays, calls and methods `bake._names()` can admit are `_ADMISSIBLE`'s, each read in the
    release's source as writing no structure, radius or sheen; one added to the table fails here until it is read
    and listed."""
    names = bake._names()
    assert {(k, n) for k in ("play", "call", "method") for n in names[k]} == set(_ADMISSIBLE)


def test_indicate_is_outside_the_morph_refusal():
    """Indicate is a Transform to a scaled, coloured copy of its object (`_ADMISSIBLE`): no morph, so a scene with one
    beside a baked updater is judged by its record, not refused as morphing."""
    from palladion.animation.indication import Indicate

    assert not bake._morphs(Indicate(Dot()))


def test_the_reference_forms_of_the_two_calls_are_pinned():
    """The parameters a record's call outside any play stands for here (`bake._references`): a change to `Add`'s
    own or to `.animate(run_time=0)`'s fails here, and does not widen what is admitted unseen."""
    from palladion.rate import smooth

    common = {"run_time": ("fixed", 0.0), "rate_func": smooth, "lag_ratio": 0.0, "reverse_rate_function": False}
    assert bake._references() == {
        "Scene.add": {**common, "suspend_mobject_updating": False, "flags": (True, False)},
        "at once": {**common, "suspend_mobject_updating": True, "flags": (False, False)}}


def _edge_row(scene: str) -> dict:
    return next(r for r in _release_rows("m1b_served_release_edges.jsonl") if r["scene"] == scene)


@pytest.mark.parametrize("scene", ["set_fill_zero", "set_fill_one", "set_fill_dot_linear", "set_fill_dot_smooth",
                                   "set_fill_dot_zero", "set_fill_dot_one"])
def test_a_set_fill_at_an_edge_of_its_range_reads_what_the_release_reads(pld_ir, tmp_path, scene):
    """`bake._GENERALISED`'s opacity range at its edges, and set_fill of a dot as the suite plays it: a square's or a
    dot's fill and stroke opacity at each call through a set_fill from 0.5 (to 0, to 1, or to 0.2 at either rate)
    are the release's."""
    from palladion import Square
    from palladion.rate import linear

    row = _edge_row(scene)
    play = next(p for p in row["plays"] if p.get("methods"))
    opacity, cls = play["methods"][0][2]["opacity"], {"Square": Square, "Dot": Dot}[play["subjects"][0][0]]
    rate = {"rate_func": linear} if play["rate_func"] == "linear" else {}
    a = cls().set_fill(opacity=0.5)
    a.node.key = "a"
    m = Dot()
    m.node.key = "m"
    seen = []

    def look(mob, dt):
        seen.append((float(a.get_fill_opacity()), float(a.get_stroke_opacity())))
        mob.set_x(0.0)

    m.add_updater(look)
    play = a.animate(run_time=1.0, **rate).set_fill(opacity=opacity)
    assert bake._served_play(play)
    _built(pld_ir, _scene(a, m, timeline=Sequential(play, Wait(0.5))), tmp_path)
    assert len(seen) == len(row["calls"])
    for k, (ours, c) in enumerate(zip(seen, row["calls"], strict=True)):
        assert ours == pytest.approx((c["fill"], c["stroke"]), abs=1e-12), (k, ours, c)


@pytest.mark.parametrize("scene", ["set_value_zero", "set_value_negative", "set_value_large"])
def test_a_set_value_at_an_edge_of_its_range_reads_what_the_release_reads(pld_ir, tmp_path, scene):
    """`bake._GENERALISED`'s target range at its edges: a tracker's value at each call through a set_value (the
    default rate) to 0, to -3 and to 1e6 is the release's."""
    row = _edge_row(scene)
    target = row["plays"][1]["methods"][0][1][0]
    t = ValueTracker(row["calls"][0]["value"], key="t")
    m = Dot()
    m.node.key = "m"
    seen = []

    def look(mob, dt):
        seen.append(float(t.get_value()))
        mob.set_x(0.0)

    m.add_updater(look)
    play = t.animate(run_time=1.0).set_value(target)
    assert bake._served_play(play)
    _built(pld_ir, _scene(t, m, timeline=Sequential(play, Wait(0.5))), tmp_path)
    assert len(seen) == len(row["calls"])
    for k, (ours, c) in enumerate(zip(seen, row["calls"], strict=True)):
        assert ours == pytest.approx(c["value"], rel=1e-12, abs=1e-12), (k, ours, c)


def _placed(scene: str):
    """m1b_served_release_edges.jsonl's placed scenes (the generator's `_Placed`): a group of two dots (one at the
    origin, one 1 up) or one dot, played between two 0.5 s waits, read by a third dot's updater at every call: whether
    it shows (a member's own visibility for a group: Manim's group is on the list where its members show), each
    dot's fill opacity, and where no play moves them (the fade out) each dot's position: a position an animation moves
    is a box read, refused by name (`test_a_read_of_a_shifted_objects_position_is_a_box_read`)."""
    import numpy as np

    from palladion import FadeIn, FadeOut, VGroup
    from palladion.rate import linear
    from palladion.theme import constants as C

    group = scene in ("fade_in_group_shift", "fade_out_group", "shift_group")
    dots = [Dot(), Dot((0.0, 1.0, 0.0))] if group else [Dot()]
    for d, k in zip(dots, "ab"):
        d.node.key = k
    subject = VGroup(*dots) if group else dots[0]
    play = {"fade_in_group_shift": lambda: FadeIn(subject, shift=2 * C.RIGHT, rate_func=linear, run_time=0.5),
            "fade_out_group": lambda: FadeOut(subject, rate_func=linear, run_time=0.5),
            "shift_group": lambda: subject.animate(run_time=0.5).shift(2 * C.RIGHT),
            "shift_odd": lambda: subject.animate(run_time=0.3).shift(np.array((0.0, -2.0, 1.0))),
            "shift_small": lambda: subject.animate(run_time=0.3).shift(np.array((0.001, -0.002, 0.0))),
            "shift_one_frame": lambda: subject.animate(run_time=0.1).shift(np.array((1.0, 0.0, 0.0))),
            "shift_long": lambda: subject.animate(run_time=3.0).shift(np.array((1.0, 0.0, 0.0)))}[scene]()
    m = Dot((0.0, -3.0, 0.0))
    m.node.key = "m"
    seen = []

    still = scene == "fade_out_group"

    def look(mob, dt):
        seen.append((bool(dots[0].visible), [[float(c) for c in d.get_center()] for d in dots] if still else None,
                     [float(d.get_fill_opacity()) for d in dots]))
        mob.set_x(0.0)

    m.add_updater(look)
    added = [] if scene == "fade_in_group_shift" else [subject]
    return _scene(*added, m, timeline=Sequential(Wait(0.5), play, Wait(0.5))), play, seen


@pytest.mark.parametrize("scene", ["fade_in_group_shift", "fade_out_group", "shift_group", "shift_odd", "shift_small",
                                   "shift_one_frame", "shift_long"])
def test_a_group_fade_and_a_shift_at_the_edges_of_its_range_read_what_the_release_reads(pld_ir, tmp_path, scene):
    """`bake._GENERALISED`'s vector and run-time ranges at their edges (a vector off the axes, a small one; one frame,
    three seconds) and a group of two dots faded in with a shift, faded out and shifted: whether the subject shows,
    and each dot's fill opacity (and its position where nothing moves it) at every call, are the release's
    (m1b_served_release_edges.jsonl); so is each dot's position as each frame draws it where it shows (the row's
    frame calls, whose dt is a float: a call outside the frames, a play's begin or end, has the integer 0), each the
    translation it draws from where it was made."""
    s, play, seen = _placed(scene)
    assert bake._served_play(play)
    _, ev = _built(pld_ir, s, tmp_path)
    row = _edge_row(scene)["calls"]
    assert len(seen) == len(row)
    for k, ((shows, at, fill), c) in enumerate(zip(seen, row, strict=True)):
        assert shows == c["present"], (k, shows, c)
        assert at is None or at == [pytest.approx(p, abs=1e-9) for p in c["at"]], (k, at, c)
        assert fill == pytest.approx(c["fill"], abs=1e-9), (k, fill, c)
    frames = [c for c in row if type(c["dt"]) is float]
    assert len(ev.frames) == len(frames) + 1  # the last, at the scene's end, Manim does not draw
    for k, c in enumerate(frames):
        if c["present"]:
            drawn = [ev.prop(key, "translation", k) for key in "ab"[:len(c["at"])]]  # from where each was made
            moved = [[p - o for p, o in zip(at, made)]
                     for at, made in zip(c["at"], ([0.0, 0.0, 0.0], [0.0, 1.0, 0.0]))]
            assert drawn == [pytest.approx(p, abs=1e-6) for p in moved], (k, drawn, c)


def test_a_shift_of_a_square_draws_what_the_release_draws(pld_ir, tmp_path):
    """m1b_served_release_edges.jsonl's shift_square: shift_separated's first shift and wait with a square in place of
    the shifted dot, beside a dot's updater. Its x, a box read where the shift moves it, is refused by name
    (`test_a_read_of_a_shifted_objects_position_is_a_box_read`), so the updater here reads nothing, and the square's x
    as each frame draws it is the release's at that frame's call (a float dt)."""
    from palladion import Square
    from palladion.theme import constants as C

    a, b = Square(), Dot((0.0, 1.0, 0.0))
    a.node.key, b.node.key = "a", "b"
    b.add_updater(lambda mob, dt: mob.set_x(0.0))
    play = a.animate(run_time=0.3).shift(C.RIGHT)
    assert bake._served_play(play)
    _, ev = _built(pld_ir, _scene(a, b, timeline=Sequential(play, Wait(0.1))), tmp_path)
    frames = [c for c in _edge_row("shift_square")["calls"] if type(c["dt"]) is float]
    assert [ev.prop("a", "translation", k)[0] for k in range(len(frames))] == \
        pytest.approx([c["x"] for c in frames], abs=1e-6)


def _tracker_read(read):
    """m1b_served_release_edges.jsonl's tracker_box: a tracker at 1 set to 2 (the default rate, 1 s) between two
    0.5 s waits, read as `read(t)` at every call."""
    t = ValueTracker(1.0, key="t")
    return _reading(t, read, [Wait(0.5), t.animate(run_time=1.0).set_value(2.0), Wait(0.5)], added=False)


def test_a_tracker_set_reads_its_value_as_the_release_reads_it(pld_ir, tmp_path):
    s, seen = _tracker_read(lambda t: float(t.get_value()))
    _built(pld_ir, s, tmp_path)
    assert seen == pytest.approx([c["value"] for c in _edge_row("tracker_box")["calls"]], abs=1e-12)


@pytest.mark.parametrize("read", ["get_x", "get_center"])
def test_a_trackers_position_is_refused_where_a_play_sets_it(pld_ir, read):
    """The release's tracker keeps its value as its point, so its x and its centre's x move with the set
    (tracker_box's `x` and `center_x` equal its `value` at every call); this build's tracker holds its value apart from
    its position, so the read is refused by name (the reads' checkpoint, `callform.Call.unanswered`)."""
    row = _edge_row("tracker_box")["calls"]
    assert all(c["x"] == c["value"] == c["center_x"] for c in row)
    s, _ = _tracker_read(lambda t: float(t.get_x()) if read == "get_x" else float(t.get_center()[0]))
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*reads the position of "
                                                              r".*, a ValueTracker\. Manim CE keeps a tracker's value "
                                                              r"as its point, so its position moves with "):
        bake.record(s)


def test_a_trackers_position_is_refused_where_no_play_touches_it(pld_ir):
    """No play touches the tracker, yet the release reads its value (1) as its x; this build would read its position
    (0), so the read is refused by name all the same."""
    t = ValueTracker(1.0, key="t")
    s, _ = _reading(t, lambda t: float(t.get_x()), [Wait(0.5)], added=False)
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*reads the position of .*, a "
                                                              r"ValueTracker\. Manim CE keeps a tracker's value as its "
                                                              r"point, so its position is its value"):
        bake.record(s)


def _group_fill(read):
    """m1b_served_release_edges.jsonl's group_fill: a group of a square at fill 0.2 set to fill 1 (linear, 1 s)
    between two 0.5 s waits, read as `read(group, square)` at every call."""
    from palladion import Square, VGroup
    from palladion.rate import linear

    sq = Square()
    sq.node.key = "sq"
    g = VGroup(sq).set_fill(opacity=0.2)
    play = g.animate(run_time=1.0, rate_func=linear).set_fill(opacity=1.0)
    return _reading(g, lambda g: read(g, sq), [Wait(0.5), play, Wait(0.5)])


def test_a_member_of_a_group_whose_fill_is_set_reads_what_the_release_reads(pld_ir, tmp_path):
    s, seen = _group_fill(lambda g, sq: float(sq.get_fill_opacity()))
    _built(pld_ir, s, tmp_path)
    assert seen == pytest.approx([c["member"] for c in _edge_row("group_fill")["calls"]], abs=1e-12)


def test_a_groups_own_fill_is_refused_where_a_play_sets_its_family(pld_ir):
    """The group draws nothing of its own, and the release's own fill of it is not its member's as the set runs
    (group_fill's `group` and `member` part there), so the read is refused by name (the reads' checkpoint)."""
    row = _edge_row("group_fill")["calls"]
    assert any(c["group"] != c["member"] for c in row)
    s, _ = _group_fill(lambda g, sq: float(g.get_fill_opacity()))
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*reads the .* of .*VGroup.*, "
                                                              r"which .* plays, and this build does not carry that "
                                                              r"value from the play to the updater"):
        bake.record(s)


@pytest.mark.parametrize("cache", ["cold", "warm"])
def test_the_reference_forms_are_the_constructors_own_whatever_default_a_script_set(cache):
    """`Add.set_default(...)` changes what `Add(...)` makes, not what the records stand for: the references are read
    off the original constructors whether they were first read before the default was set or after it; a play made
    under that default is not the reference's form, so it is not admitted."""
    from palladion.animation.add import Add
    from palladion.mobject.animate import AnimationBuilder
    from palladion.rate import linear

    want = bake._references()
    if cache == "cold":
        bake._RELEASE.pop("references", None)
    Add.set_default(rate_func=linear)
    AnimationBuilder.set_default(rate_func=linear)
    try:
        assert bake._references() == want
        assert not bake._served_play(Add(Dot()))
    finally:
        Add.set_default()
        AnimationBuilder.set_default()
    assert bake._references() == want and bake._served_play(Add(Dot()))


def test_a_numpy_number_is_a_record_number():
    """A NumPy scalar or 0-d array given where a record holds a number is that number (`bake._json`), so a set to
    `np.float64(2.0)` is the set to 2.0 its record admits."""
    import numpy as np

    assert bake._json(np.float64(0.5)) == 0.5 and bake._json(np.array(0.5)) == 0.5
    assert bake._json(np.int64(2)) == 2.0 and bake._json(np.bool_(True)) is True
    assert bake._json(np.array([1, 2.5])) == [1.0, 2.5]
    t = ValueTracker(0.0)
    assert bake._served_play(t.animate(run_time=1.0).set_value(np.float64(2.0)))
    assert bake._served_play(Dot().animate(run_time=0).set_x(np.float64(4.0)))


def test_a_traced_scene_never_meets_the_whole_scene_rule(pld_ir, monkeypatch):
    """The whole-scene rule is the bake path's alone: a scene whose updater traces plays an animation no record has
    (a fade in of a circle) beside it and builds as it did before the rule, never entering it."""
    from palladion import Circle, FadeIn
    from palladion.theme import constants as C

    def entered(*a, **k):
        raise AssertionError("a traced scene entered the bake's whole-scene rule")

    monkeypatch.setattr(bake, "_refuse_unrecorded", entered)
    d = Dot()
    d.node.key = "d"
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    play = FadeIn(Circle(), run_time=0.5)
    assert not bake._served_play(play)
    s = _scene(d, timeline=Sequential(Wait(0.3), play, Wait(0.3)), clock="exact")
    with pytest.raises(UpdaterRefused, match="no Python stepped bake"):
        bake.record(s)
    assert s.to_wire()


def test_the_shift_record_runs_the_scene_of_v13s_golden_and_reads_the_same():
    """The shift's record is m1b_served_release_edges.jsonl's shift_separated row, the scene of
    m1b_v13_shift_separated.jsonl (which the shift tests compare with): the two runs read the same x at each call."""
    mine = _edge_row("shift_separated")
    assert [c["x"] for c in mine["calls"]] == _release_rows("m1b_v13_shift_separated.jsonl")[0]["calls"]


def test_the_release_values_held_here_are_the_rows_goldens():
    """The RELEASE_ values this file holds are m1b_served_release_rows.jsonl's, whose rows' plays are records."""
    rows = {r["scene"]: r["calls"] for r in _release_rows("m1b_served_release_rows.jsonl")}
    assert [c["present"] for c in rows["presence"]] == RELEASE_PRESENCE
    assert [c["present"] for c in rows["removal"]] == RELEASE_REMOVAL
    assert [c["present"] for c in rows["readded_apart"]] == RELEASE_READDED_APART
    assert [c["u"] for c in rows["between_frozen"]] == RELEASE_BETWEEN_FROZEN
    assert [c["u"] for c in rows["time_left"] if c["in"] != "do"] == RELEASE_TIME_LEFT_U
    assert [c["u"] for c in rows["time_left"] if c["in"] == "do"] == [RELEASE_TIME_LEFT_DO]
    assert [c["u"] for c in rows["time_left_mul"] if c["in"] != "do"] == RELEASE_TIME_LEFT_MUL
    assert [(c["fill"], c["stroke"]) for c in rows["fade"]] == RELEASE_FADE


def test_a_play_is_on_the_allow_list_only_with_every_parameter_its_record_pins():
    """One check for the whole list (`bake._admitting`): a play is admitted only where one release record has its
    whole form, each value generalised only as `bake._GENERALISED` declares. Each record's own form is
    served; each departure, from the record named beside it, is off the list (a fade in at there_and_back ends
    transparent in Manim's paint, where this build would leave the opacity it multiplies by at 0)."""
    served, refused = _departures()
    for play in served:
        assert bake._served_play(play), play
    for play, record in refused:
        assert not bake._served_play(play), (play, record)


def test_every_keyword_of_a_listed_class_is_a_parameter_the_check_reads():
    """A keyword added to a listed class later cannot pass the check unread: each keyword of the constructors of every
    play class the table names (and of Manim's base keywords and `.animate`'s) is one `bake._parameters` reads (or
    `bake._form`: a container's group and members, a wait's frozen frame), or is listed here as one that changes
    nothing drawn."""
    import inspect

    from palladion import Indicate
    from palladion.animation._base import ManimAnimation
    from palladion.mobject.animate import ANIMATION_ARGS

    read = set(bake._parameters(Indicate(Dot()))) | set(bake._parameters(bake._names()["play"]["FadeIn"](Dot())))
    read |= {"remover", "introducer"}  # the two flags, as `flags`
    read |= {"shift_vector", "shift", "scale", "target_position", "run_time", "group", "animations", "frozen_frame"}
    inert = {"self", "mobjects", "mobject", "vmobject", "kwargs", "name", "key", "fade_in"}
    names = set(ANIMATION_ARGS)
    for cls in (*bake._names()["play"].values(), ManimAnimation):
        names |= set(inspect.signature(cls.__init__).parameters)
    assert names - inert <= read, names - inert - read


def _shift_by_a_value():
    """A dot shifted by a tracker's value (an expression, no constant), and another dot whose updater follows a
    tracker set apart from it."""
    from palladion.theme import constants as C

    t, v = ValueTracker(1.0, key="t"), ValueTracker(0.0, key="v")
    a, m = Dot(), Dot()
    a.node.key, m.node.key = "a", "m"
    m.shift(C.UP)
    m.add_updater(_follower(v))
    shift = a.animate(run_time=0.5).shift((t.get_value(), 0.0, 0.0))
    tl = Sequential(v.animate(run_time=0.5).set_value(1.0), Wait(0.5), shift, Wait(0.5))
    return _scene(t, v, a, m, timeline=tl), shift


def test_a_shift_by_a_value_is_off_the_allow_list_and_its_scene_is_refused(pld_ir):
    """A tracker's value is a read of its node, bound at Time whether or not a play sets it, so the shift's vector has
    no constant value: such a shift is off the allow-list, and the scene beside it is refused whole, though its
    updater reads nothing the shift plays (C3's whole-scene rule; on trunk this scene builds)."""
    s, shift = _shift_by_a_value()
    assert shift._calls[0][1][0][0].has_time
    assert not bake._served_play(shift)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_unrecorded_message("follow", _chain("shift")), str(e.value), re.S), str(e.value)


def test_a_shift_by_an_expression_is_judged_by_its_binding_time(pld_ir, tmp_path):
    """An expression bound at Constant folds to its number, which is matched and range-checked as a literal
    (`bake._json`): a shift by one is admitted, and its scene builds beside a baked updater. One bound at RuntimeInput
    or at Time has no value at build, so the shift is off the allow-list."""
    from palladion.expr import const, runtime_input, time
    from palladion.theme import constants as C

    a = Dot()
    a.node.key = "a"
    constant = a.animate(run_time=0.3).shift((const(1.0) + const(1.0), 0.0, 0.0))
    assert bake._served_play(constant)
    assert bake._served_play(Dot().animate(run_time=0.3).shift(C.RIGHT * const(2.0)))
    s, _ = _reading(a, lambda x: 0.0, [Wait(0.2), constant, Wait(0.2)])
    _built(pld_ir, s, tmp_path)
    assert not bake._served_play(Dot().animate(run_time=0.3).shift((runtime_input(0), 0.0, 0.0)))
    assert not bake._served_play(Dot().animate(run_time=0.3).shift((time(), 0.0, 0.0)))


def test_a_read_through_a_fade_in_at_a_rate_no_record_pins_is_refused(pld_ir):
    """A fade in at there_and_back, then a fill animated back to 1, read by another object's updater: Manim ends the
    fade transparent in the square's paint, and its fill animates back to 1; this build would leave the opacity the
    paint is multiplied by at 0 and serve 0. The fade is off the allow-list (fade_in's record is linear), so the
    scene is refused by name."""
    from palladion import FadeIn, Square
    from palladion.rate import there_and_back

    a = Square().set_fill(opacity=0.5)
    a.node.key = "a"
    s, _ = _reading(a, lambda x: float(x.get_fill_opacity()),
                    [FadeIn(a, run_time=1.0, rate_func=there_and_back), Wait(0.5),
                     a.animate(run_time=1.0).set_fill(opacity=1.0), Wait(0.5)], added=False)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_unrecorded_message("look", "FadeIn"), str(e.value), re.S), str(e.value)


def _two_plays_one_line(parallel: bool):
    """A square whose fill animates to 0.5 while the object holding it fades out, both linear over one second: one
    after the other on one line (the fill ending at frame 10 as the fade begins), or as two branches of a `Parallel`
    that is a root child (both beginning at frame 5); another object's updater reads the square's stroke opacity."""
    from palladion import FadeOut, Square, VGroup
    from palladion.rate import linear
    from palladion.timeline import Parallel

    a = Square().set_fill(opacity=1.0)
    a.node.key = "a"
    holder = VGroup(a)
    lin = {"run_time": 1.0, "rate_func": linear}
    if parallel:  # Manim's clock draws no object two animations of one play write: the default clock, after a wait
        tl = Sequential(Wait(0.5), Parallel(a.animate(**lin).set_fill(opacity=0.5), FadeOut(holder, **lin)), Wait(0.5))
    else:
        tl = Sequential(a.animate(**lin).set_fill(opacity=0.5), FadeOut(holder, **lin), Wait(0.5))
    m = Dot()
    m.node.key = "m"

    def look(mob, dt):
        float(a.get_stroke_opacity())
        mob.set_x(0.0)

    m.add_updater(look)
    s = _scene(holder, m, timeline=Sequential(Wait(0.5)), clock="exact" if parallel else "manim")
    s.timeline = tl
    return s


@pytest.mark.parametrize("parallel", [False, True], ids=["one line", "two branches of a Parallel"])
def test_two_plays_on_one_line_or_in_two_branches_are_two_writes(pld_ir, parallel):
    """Each play is counted once by its own identity, never by its line (two plays written on one line are two), and
    a clip resolved to a group (a branch of a root child `Parallel` under the frame clock) counts as its own write:
    the stroke read where the fill ends and the fade begins or ends is two writes, refused by name."""
    s = _two_plays_one_line(parallel)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:\d+ .*reads stroke_opacity of "
                        r"Square\['a'\], at frame %d Manim makes 2 writes in turn to what it follows .*"
                        % (5 if parallel else 10), str(e.value), re.S), str(e.value)


def test_a_write_resolved_to_a_group_is_its_own_and_never_stands_for_a_play_on_the_object(frames, monkeypatch):
    """A clip whose item resolves to a group (a branch of a root `Parallel` under the frame clock resolves to the
    `Parallel`) counts as a write of its own: a play that ends on the object read there is not taken for it, so the
    two are two writes (refused); resolved to that very play, they are one (served beside a play's end)."""
    t = tracker("t", (0, 10))
    leaf, other = SimpleNamespace(site=("author.py", 3)), SimpleNamespace(site=("author.py", 4))
    group = SimpleNamespace(items=[leaf, other], site=("author.py", 2))
    for resolved, refused in ((group, True), (leaf, False)):
        w = working(t, frame=10, phase=AFTER_LOOP)
        w.compiler = SimpleNamespace(items=[])
        w._leaf_edges = {10: [(leaf, {id(t)}, 0, 10)]}
        monkeypatch.setattr(w, "item_of", lambda c, resolved=resolved: resolved)
        got = w.serve(t, "value")
        assert (got is None) == refused, (resolved, got)
        if refused:
            assert w.why[(id(t), "value")].cause in ("merged", "merged-wait", "merged-frozen")


def test_the_per_scene_rule_refuses_a_group_length_main_reads_as_the_release_does(pld_ir):
    """The rule's measured cost (an AD14 loss): the length of a group through a TransformMatchingShapes of it is 2 at
    every one of the release's 35 calls (tests/parity/goldens/m1b_served_release_tms_length.jsonl), and main
    (dbe15449a) builds the scene and reads 2 at each; here the scene is refused, whatever its updater reads."""
    rows = _release_rows("m1b_served_release_tms_length.jsonl")[0]["calls"]
    assert len(rows) == 35 and {c["length"] for c in rows} == {2}
    s, cls = _case("TransformMatchingShapes")
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(_morphing_message("look", cls), str(e.value)), str(e.value)


def test_a_paint_a_bake_writes_under_a_fade_is_not_given(frames):
    """Where a bake writes the paint and an opacity above it varies, Manim's fade rewrites the paint itself in the
    frame: the step's own value is not the one Manim reads, so the read is not given, and why is named."""
    from palladion import Square

    a = Square()
    a.node.tween("opacity", to=(0.0,), during=_span(0, 10))
    w = working(a.node, frame=5)
    w.values[(id(a.node), "fill_opacity")], w.last[(id(a.node), "fill_opacity")] = (0.5,), 5
    w.after[(id(a.node), "fill_opacity")] = bake.BEFORE
    assert w.read(a.node, "fill_opacity") is None and w.serve(a.node, "fill_opacity") is None
    assert "a fade changes the opacity of" in w.why[(id(a.node), "fill_opacity")]
    assert w._read(a.node, "fill_opacity") == (0.5,)


def test_the_reach_is_the_completed_compiles(pld_ir):
    """What the loop judges a read by is the compile without the bakes as it ends: the dot's `visible` reads the
    presence tracker the compile made (with its steps), which the loop's own compile has not made yet."""
    s, _ = _presence_scene()
    with bake.forced(s):
        c = bake._without_bakes(s)
    dot = next(n for n in c.order if getattr(n, "key", None) == "dot")
    f = c.fact(dot, "visible")
    steps = [(fr, origin) for n, p in f.reads for fr, _, origin in c.fact(n, p).clips]
    assert ((10, 10), bake.BODY) in steps  # the introduction, at the first wait's end: the body's Add
    s, _ = _removal_scene()
    with bake.forced(s):
        c = bake._without_bakes(s)
    dot = next(n for n in c.order if getattr(n, "key", None) == "dot")
    steps = [(fr, origin) for n, p in c.fact(dot, "visible").reads for fr, _, origin in c.fact(n, p).clips]
    assert ((10, 10), bake.CLEANUP) in steps  # the removal, in the fade's clean-up


# -- BAKE_ANIMATED_READ: one remedy per cause, each building ---------------------------------------------------------

def _cause_scene(cause: str, remedy: bool):
    from palladion.expr import time

    seen: list = []
    if cause == "runtime":
        s = Scene(fps=FPS, frame_clock="exact")
        u = ValueTracker(1.0 if remedy else s.core.runtime_input("x", 0.0, min=0.0, max=2.0) + 1.0, key="u")

        def look(m, dt):
            seen.append(u.get_value())
            m.set_x(u.get_value())

        d = Dot()
        d.node.key = "d"
        d.add_updater(look)
        s.add(d, u)
        s.timeline = Sequential(Wait(0.5))
        return s, seen
    if cause == "time-in-a-do":
        d = Dot()
        d.node.key = "d"
        d.add_updater(lambda m, dt: m.set_x(0.0))
        now = ValueTracker(time(), key="now")
        read = (lambda: seen.append(float(now.get_value()))) if remedy else (lambda: seen.append(float(time())))
        return _scene(d, now, timeline=Sequential(Wait(1.0), Do(read), Wait(0.5)), clock="exact"), seen
    if cause == "frame0":
        t = ValueTracker(0.0, key="t")
        d = Dot()
        d.node.key = "d"
        d.add_updater(lambda m, dt: m.set_x(0.0))
        lead = [Wait(0.1)] if remedy else []
        return _scene(d, t, timeline=Sequential(Do(lambda: seen.append(float(t.get_value()))), *lead,
                                                t.animate(run_time=1.0).set_value(1.0), Wait(0.5)),
                      clock="exact"), seen
    raise AssertionError(cause)


@pytest.mark.parametrize("cause", ["runtime", "time-in-a-do", "frame0"])
def test_each_cause_is_refused_with_its_own_facts_and_remedy_and_the_remedy_builds(pld_ir, tmp_path, cause):
    s, _ = _cause_scene(cause, remedy=False)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    text = str(e.value)
    print(f"CAUSE {cause}: {text}")
    assert re.fullmatch(_CAUSE_TEXT[cause], text), text
    s, seen = _cause_scene(cause, remedy=True)
    _built(pld_ir, s, tmp_path)
    want = {"runtime": [1.0] * len(seen), "time-in-a-do": [pytest.approx(RELEASE_TIME_LEFT_DO, abs=1e-12)],
            "frame0": [0.0]}[cause]
    assert seen and seen == want, seen


_FIX = re.escape(" Fix: Apply the one remedy the message gives: it is chosen by what the value read depends on (an "
                 "animated box or position, time, a value an updater writes, a runtime input, or where the call stands "
                 "against a change of the value). Where the message says no form of this builds yet, none does.")
_CAUSE_TEXT = {
    "runtime": (r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: .*reads value of Tracker\['u'\], its value follows "
                r"a runtime input, which a step is not given as a number\. Give "
                r"a number in place of the runtime input \(the scene then no longer takes that input\)\." + _FIX),
    "time-in-a-do": (r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: Do\(.*\) .*uses .* as a number \(float\(\)\) "
                     r"while it steps, which reads the scene's time, a value a step is not given as a number\. "
                     r"Read the time from a ValueTracker of its own, "
                     r"ValueTracker\(time\(\)\) added to the scene, with get_value\(\)\." + _FIX),
    "frame0": (r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: Do\(.*\) .*reads value of Tracker\['t'\], the "
               r"animation of value of Tracker\['t'\] at test_bake_served\.py:\d+ changes it at frame 0, and the "
               r"scene has no frame before that\. Start that change a frame "
               r"later, with a Wait of one frame before it \(it delays that change, and everything after it, by one "
               r"frame\)\." + _FIX),
}


# -- verify: the finished package against what was served ---------------------------------------------------------

def test_a_package_that_evaluates_a_served_value_otherwise_fails_by_name(pld_ir, tmp_path):
    got, ev = _built(pld_ir, _ramps(gap=True), tmp_path, "true")
    bake.verify(got, ev.package)  # the package built from it holds every served value
    v = got.served[len(got.served) // 2]
    tampered = dataclasses.replace(got, served=(dataclasses.replace(v, value=(v.value[0] + 1.0, *v.value[1:])),))
    with pytest.raises(DiagnosticError, match=rf"BAKE_SERVED_READ_DIFFERS: this build gave an updater call value of "
                                              rf"Tracker\['t'\] at frame {v.frame} as .*, and the package built "
                                              rf"evaluates it as .* at frame {v.at}\."):
        bake.verify(tampered, ev.package)
    _, other = _built(pld_ir, _ramps(gap=True, first=1.5), tmp_path, "other")  # its first ramp ends elsewhere
    with pytest.raises(DiagnosticError, match="BAKE_SERVED_READ_DIFFERS"):
        bake.verify(got, other.package)


def _tampered(got):
    """`got` with one served value off by its last bit."""
    import math

    v = got.served[len(got.served) // 2]
    bad = dataclasses.replace(v, value=(math.nextafter(v.value[0], math.inf), *v.value[1:]))
    return dataclasses.replace(got, served=tuple(bad if w is v else w for w in got.served)), v


def _built_wire(pld_ir, wire: bytes, tmp_path, name: str) -> Path:
    w, pkg = tmp_path / f"{name}.wire", tmp_path / f"{name}.pldn"
    w.write_bytes(wire)
    subprocess.run([pld_ir, "build", str(w), "-o", str(pkg)], check=True, capture_output=True)
    return pkg


def _compiled(s, samples):
    bake.provide(s, samples)
    with bake.forced(s):
        return bake.compiled(s)


def test_a_tampered_sample_fails_the_build_of_the_compile_that_played_it(pld_ir, tmp_path):
    """The build path itself: the samples provided, the compile that plays them (`bake.compiled`, which gives its
    wire with the verification it owes), `pld-ir build` of its wire, and the build's acceptance of the package with
    that record (`bake.accept`): a served value off by one bit refuses the package."""
    s = _ramps(gap=True)
    with bake.forced(s):
        got = bake.record(s)
    bad, v = _tampered(got)
    wire, record = _compiled(s, bad)
    assert record.samples is bad
    pkg = _built_wire(pld_ir, wire, tmp_path, "tampered")
    with pytest.raises(DiagnosticError, match=rf"BAKE_SERVED_READ_DIFFERS: this build gave an updater call value of "
                                              rf"Tracker\['t'\] at frame {v.frame} as .*, and the package built "
                                              rf"evaluates it as .* at frame {v.at}\."):
        bake.accept(record, pkg)
    wire, record = _compiled(s, got)  # the samples as recorded: the same path accepts its package
    bake.accept(record, _built_wire(pld_ir, wire, tmp_path, "true"))
    with pytest.raises(TypeError, match="Verification"):
        bake.accept(s, pkg)  # never the scene: what a later compile played is not this package's


def test_each_wire_is_accepted_with_the_record_of_the_compile_that_made_it(pld_ir, tmp_path):
    """Acceptance is bound to the compile, not to the scene: two wires compiled before either is accepted each
    check their own samples; a later compile that fails (given no samples, or failing after it played them) leaves
    no record, and the earlier ones stand; a compile that plays none (a scene with no bake) owes nothing."""
    from palladion.core import scene as core_scene

    s = _ramps(gap=True)
    with bake.forced(s):
        got = bake.record(s)
    bad, _ = _tampered(got)
    wire_bad, bad_record = _compiled(s, bad)
    wire_good, good_record = _compiled(s, got)
    pkg_bad = _built_wire(pld_ir, wire_bad, tmp_path, "bad")
    pkg_good = _built_wire(pld_ir, wire_good, tmp_path, "good")
    bake.accept(good_record, pkg_good)
    with pytest.raises(DiagnosticError, match="BAKE_SERVED_READ_DIFFERS"):
        bake.accept(bad_record, pkg_bad)
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_NEEDS_RUNNER"):
        bake.compiled(s)  # a later compile of the scene given no samples: it fails, and leaves no record
    plain = _scene(Dot(), timeline=Sequential(Wait(0.5)), clock="exact")  # no bake: nothing is played
    wire_plain, plain_record = bake.compiled(plain)
    assert plain_record is bake.NOTHING
    bake.accept(plain_record, _built_wire(pld_ir, wire_plain, tmp_path, "plain"))

    def fails(core, wire, node_index):
        raise RuntimeError("the compile fails after it played the samples")

    bake.provide(s, got)
    core_scene.WRITTEN_CHECKS.append(fails)
    try:
        with bake.forced(s), pytest.raises(RuntimeError, match="fails after it played"):
            bake.compiled(s)
    finally:
        core_scene.WRITTEN_CHECKS.remove(fails)
    with pytest.raises(DiagnosticError, match="BAKE_SERVED_READ_DIFFERS"):
        bake.accept(bad_record, pkg_bad)  # its own record still: the failed compile's samples went nowhere
    bake.accept(good_record, pkg_good)


def test_the_release_grid_accepts_its_package_as_a_build_does(pld_ir, tmp_path, monkeypatch):
    """The release grid's baked path builds through `release_grid.evaluate`, which accepts the package with the
    compile's record: a played sample that differs is the case's error, not a match."""
    from . import release_grid as G

    s = _ramps(gap=True)
    with bake.forced(s):
        got = bake.record(s)
    bad, _ = _tampered(got)
    wire, record = _compiled(s, bad)
    with pytest.raises(DiagnosticError, match="BAKE_SERVED_READ_DIFFERS"):
        G.evaluate(pld_ir, wire, tmp_path, record)


_RUNNER_SCRIPT = textwrap.dedent('''
    import dataclasses, math, sys
    from palladion import Dot, ValueTracker
    from palladion.animation import bake
    from palladion.timeline import Scene, Sequential, Wait

    t = ValueTracker(0.0, key="t")
    d = Dot()
    d.node.key = "d"
    seen = []

    def follow(m, dt):
        seen.append(t.get_value())
        m.set_x(t.get_value())

    d.add_updater(follow)
    scene = Scene(fps=10, frame_clock="manim")
    scene.add(d)
    scene.timeline = Sequential(t.animate(run_time=1.0).set_value(1.0), Wait(1.0),
                                t.animate(run_time=1.0).set_value(2.0), Wait(0.5))
    with bake.forced(scene):
        got = bake.record(scene)
        if sys.argv[1] == "tampered":
            v = got.served[len(got.served) // 2]
            bad = dataclasses.replace(v, value=(math.nextafter(v.value[0], math.inf), *v.value[1:]))
            got = dataclasses.replace(got, served=tuple(bad if w is v else w for w in got.served))
        bake.provide(scene, got)  # at the script's top level: the runner's compile plays them
''')


@pytest.mark.parametrize("tampered", [False, True], ids=["as recorded", "tampered"])
def test_the_runner_accepts_a_package_built_from_provided_samples(pld_ir, tmp_path, monkeypatch, tampered):
    """A script that provides samples at its top level reaches the runner's build with them (the runner's compile
    plays them): the runner checks the served values against the package it built, and a value that differs is
    the run's error, by name. The build is `pld-ir build` here, in the daemon's place."""
    import runpy

    from palladion import runner

    def build(self, wire, package):
        return subprocess.run([pld_ir, "build", "/dev/stdin", "-o", str(package)], input=wire,
                              capture_output=True).returncode == 0

    monkeypatch.setattr(runner.Runner, "build", build)
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "m1b"}))
    script = tmp_path / "provided.py"
    script.write_text(_RUNNER_SCRIPT)
    monkeypatch.setattr(sys, "argv", [str(script), "tampered" if tampered else "true"])
    scene = runpy.run_path(str(script))["scene"]
    out = tmp_path / "out"
    out.mkdir()
    before = b"a package an earlier run published"
    (out / "provided.pldn").write_bytes(before)
    with bake.forced(scene):
        status = runner.run(scene, ["--out", str(out)], script=script)
    report = json.loads((out / "report.json").read_text())
    assert sorted(p.name for p in out.iterdir() if "pldn" in p.name) == ["provided.pldn"]  # no staging left
    if not tampered:
        assert status == runner.EXIT_OK, report
        assert (out / "provided.pldn").read_bytes() != before  # built, accepted, then put in its place
        return
    assert status == runner.EXIT_ERROR
    assert report["diagnostic"]["code"] == "BAKE_SERVED_READ_DIFFERS", report
    assert (out / "provided.pldn").read_bytes() == before  # a refused package is never published


def test_a_run_that_cannot_publish_its_package_fails_by_name_and_leaves_no_staging(pld_ir, tmp_path, monkeypatch):
    """The package accepted at its sibling path, and a directory where it is to be published: `os.replace` fails,
    and the run ends as a failure with a report naming the error (no traceback past the run), the directory as it
    was, and no staging file left."""
    import runpy

    from palladion import runner

    def build(self, wire, package):
        return subprocess.run([pld_ir, "build", "/dev/stdin", "-o", str(package)], input=wire,
                              capture_output=True).returncode == 0

    monkeypatch.setattr(runner.Runner, "build", build)
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "m1b"}))
    script = tmp_path / "provided.py"
    script.write_text(_RUNNER_SCRIPT)
    monkeypatch.setattr(sys, "argv", [str(script), "true"])
    scene = runpy.run_path(str(script))["scene"]
    out = tmp_path / "out"
    (out / "provided.pldn").mkdir(parents=True)
    (out / "provided.pldn" / "kept").write_text("a directory in the package's place")
    with bake.forced(scene):
        status = runner.run(scene, ["--out", str(out)], script=script)
    report = json.loads((out / "report.json").read_text())
    assert status == runner.EXIT_ERROR, report
    assert report["status"] == runner.EXIT_ERROR
    assert report["publish_error"].startswith(f"publishing {out / 'provided.pldn'}: "), report
    assert (out / "provided.pldn" / "kept").read_text() == "a directory in the package's place"
    assert [p.name for p in out.iterdir() if "staging" in p.name] == []


def test_a_run_whose_output_turns_read_only_after_staging_keeps_its_failure_and_names_the_staging(
        pld_ir, tmp_path, monkeypatch, capsys):
    """The package staged, then the output directory made read-only: publishing fails, the staging file cannot be
    removed, and neither can the report be written. The run still ends as the failure it is (no traceback past
    it), with the publishing error, the staging file left and the report's failure on stderr."""
    import os
    import runpy
    import stat

    from palladion import runner

    if os.geteuid() == 0:
        pytest.skip("a read-only directory does not stop root")
    out = tmp_path / "out"

    def build(self, wire, package):
        ok = subprocess.run([pld_ir, "build", "/dev/stdin", "-o", str(package)], input=wire,
                            capture_output=True).returncode == 0
        out.chmod(stat.S_IRUSR | stat.S_IXUSR | stat.S_IRGRP | stat.S_IXGRP | stat.S_IROTH | stat.S_IXOTH)
        return ok

    monkeypatch.setattr(runner.Runner, "build", build)
    (tmp_path / ".git").mkdir()
    (tmp_path / "palladion.json").write_text(json.dumps({"format": "palladion.project/1", "project": "m1b"}))
    script = tmp_path / "provided.py"
    script.write_text(_RUNNER_SCRIPT)
    monkeypatch.setattr(sys, "argv", [str(script), "true"])
    scene = runpy.run_path(str(script))["scene"]
    out.mkdir()
    try:
        with bake.forced(scene):
            status = runner.run(scene, ["--out", str(out)], script=script)
        err = capsys.readouterr().err
        assert status == runner.EXIT_ERROR, err
        left = [p for p in out.iterdir() if "staging" in p.name]
        assert len(left) == 1, err
        assert f"palladion: publishing {out / 'provided.pldn'}: " in err, err
        assert f"palladion: a staged package is left at {left[0]}: " in err, err
        assert f"palladion: the report could not be written to {out}: " in err, err
        assert "Traceback" not in err, err
        assert not (out / "report.json").exists()
    finally:
        out.chmod(stat.S_IRWXU)


def _sparse():
    """t ramped over 30 s (linear), read by a dt-updater only at its first five calls and its last five: the
    served values fall on frames 0-4 and 296-300, with a long gap between."""
    from palladion.rate import linear

    t = ValueTracker(0.0, key="t")
    d = Dot()
    d.node.key = "d"
    calls = []

    def look(m, dt):
        calls.append(None)
        n = len(calls)
        m.set_x(t.get_value() if n <= 5 or n > 297 else 0.0)

    d.add_updater(look)
    return _scene(d, timeline=Sequential(t.animate(run_time=30.0, rate_func=linear).set_value(1.0)))


def test_verify_evaluates_only_frames_that_hold_checks_with_the_same_verdicts(pld_ir, tmp_path, monkeypatch):
    """The frames between two that hold checks are not evaluated where the gap is longer than a process start
    costs: no gap frame is asked of `pld-ir evaluate`. Split or evaluated whole, the checks are the same: the
    package verifies, and a value off by its last bit fails with the same message."""
    got, ev = _built(pld_ir, _sparse(), tmp_path)
    ats = sorted({v.at for v in got.served})
    assert ats[0] <= 4 and ats[-1] >= 296 and not any(10 <= a <= 290 for a in ats), ats
    asked = []
    real = bake._evaluated_lines

    def recorded(exe, package, frames=None):
        asked.append(frames)
        return real(exe, package, frames)

    monkeypatch.setattr(bake, "_evaluated_lines", recorded)
    bake.verify(got, ev.package)
    assert len(asked) == 2 and not any(a <= f < b for a, b in asked for f in range(ats[0] + 1, ats[-1])
                                       if f not in ats), asked
    late = max(got.served, key=lambda v: v.at)
    bad = dataclasses.replace(got, served=tuple(
        dataclasses.replace(v, value=(math.nextafter(v.value[0], math.inf), *v.value[1:])) if v is late else v
        for v in got.served))
    messages = []
    for gap in (bake._GAP_FRAMES, 10 ** 9):  # split, then one range over the whole span
        monkeypatch.setattr(bake, "_GAP_FRAMES", gap)
        bake.verify(got, ev.package)
        with pytest.raises(DiagnosticError, match="BAKE_SERVED_READ_DIFFERS") as e:
            bake.verify(bad, ev.package)
        messages.append(str(e.value))
    assert messages[0] == messages[1]
    assert asked[-1] == (ats[0], ats[-1] + 1)  # unsplit: the whole span, in one process


def test_the_runs_of_frames_verify_evaluates():
    g = bake._GAP_FRAMES
    far = 4 + 2 * g + 3  # g + 1 frames past the first run's end: a run of its own
    assert bake._runs([3, 3, 4, 4 + g + 1, 4 + g + 1, far]) == [(3, 4 + g + 2), (far, far + 1)]
    assert bake._runs([0, 5]) == [(0, 6)] and bake._runs([7]) == [(7, 8)]


def test_a_package_shorter_than_the_served_frames_fails_by_name(pld_ir, tmp_path):
    """`pld-ir evaluate` refuses a range past the package's end before it prints a frame: that refusal is the
    build's by name (the package has no such frame), not a failure of the tool."""
    got, ev = _built(pld_ir, _ramps(gap=True), tmp_path)
    last = got.served[-1]
    past = dataclasses.replace(last, frame=last.frame + 1000, at=last.at + 1000)
    with pytest.raises(DiagnosticError, match=rf"BAKE_SERVED_READ_DIFFERS: this build gave an updater call value of "
                                              rf"Tracker\['t'\] at frame {past.frame}, and the package built has "
                                              rf"no frame {past.at}\."):
        bake.verify(dataclasses.replace(got, served=(*got.served, past)), ev.package)
    with pytest.raises(RuntimeError, match="pld-ir dump") as other:  # any other failure: the tool's own
        bake.verify(got, tmp_path / "missing.pldn")
    assert not isinstance(other.value, DiagnosticError)


def _fake_pld_ir(tmp_path, monkeypatch, line: str, err: str, code: int):
    exe = tmp_path / "pld-ir"
    dump = json.dumps({"composition": {"timing": {"root": 0}}, "baked": {"solved": [{"start": 0, "end": 0}]}})
    exe.write_text(f"#!/bin/sh\nif [ \"$1\" = dump ]; then printf '%s\\n' '{dump}'; exit 0; fi\n"
                   f"printf '%s\\n' '{line}'\necho '{err}' >&2\nexit {code}\n")
    exe.chmod(0o755)
    monkeypatch.setenv("PALLADION_PLD_IR", str(exe))


def test_verify_reads_the_evaluation_to_its_end_and_checks_how_it_exits(tmp_path, monkeypatch):
    """A tool that prints every frame asked and then fails is a failure: the stream is read to its end, where the
    tool's exit is checked, never closed after the last frame wanted."""
    v = bake.Served(0, "Tracker['t']", "value", 0, FRAME, "right", 0, (1.0, 0.0))
    line = json.dumps({"frame": 0, "nodes": {"1": {"properties": {"value": ["0x1.0p+0", "0x0.0p+0"]}}}})
    _fake_pld_ir(tmp_path, monkeypatch, line, "boom", 0)
    bake.verify(bake.Samples((), (v,)), tmp_path / "p.pldn")  # it exits 0: accepted
    _fake_pld_ir(tmp_path, monkeypatch, line, "boom", 3)
    with pytest.raises(RuntimeError, match="boom"):
        bake.verify(bake.Samples((), (v,)), tmp_path / "p.pldn")


# -- the third compile: what it runs, and its nodes ---------------------------------------------------------------

def test_the_compile_without_the_bakes_runs_no_step_and_no_do(pld_ir, monkeypatch):
    s, seen = _do_at_a_set(apart=True)
    calls = []
    monkeypatch.setattr(bake.Builder, "call", lambda *a, **k: calls.append(a))
    monkeypatch.setattr(bake.Builder, "run_do", lambda *a, **k: calls.append(a))
    with bake.forced(s):
        c = bake._without_bakes(s)
    assert isinstance(c.wire, bytes) and c.order and calls == [] and seen == []


@pytest.mark.parametrize("clock", ["manim", "exact"])
def test_a_refusal_in_the_loop_leaves_a_layout_addition_as_it_was(pld_ir, clock):
    """The compile without the bakes is a transaction at the hand-over: a layout container's `animate.add` adopts
    its member there, and a refusal leaves the member as it was before the record (out of the row, its layout
    settings its own), as any failed compile does. No record runs a layout container's `animate.add`, so the scene
    is refused whole (C3's whole-scene rule) before its loop's own refusal is met; the state stays as it was."""
    from palladion.expr import time
    from palladion.layout import Flex
    from palladion.layout.tests.test_vocabulary import rect

    a, x = rect(key="a"), rect(key="x")
    x.node.set_layout_item(grow=1.0)
    row = Flex(a, key="row")
    d = Dot()
    d.add_updater(lambda m, dt: m.set_x(1.0 if float(time()) > 0.5 else 0.0))  # refused in the loop
    s = _scene(row, d, timeline=Sequential(row.animate.add(x), Wait(1.0)), clock=clock)
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_UPDATER_BESIDE_UNRECORDED_PLAY"):
        bake.record(s)
    assert row.submobjects == [a] and x.node.parent is None and x.node.layout_item == {"grow": 1.0}
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_UPDATER_BESIDE_UNRECORDED_PLAY"):
        bake.record(s)  # and again: the same refusal, from the same state
    assert row.submobjects == [a] and x.node.parent is None and x.node.layout_item == {"grow": 1.0}


def test_the_evaluations_nodes_are_the_nodes_the_compile_emitted_by_key(pld_ir, tmp_path):
    """The package's nodes, in order, are the nodes the compile without the bakes emitted (the loop's
    `_Working.positions`): checked by key, and the evaluation's lines name them in that order."""
    s = cloud_sdk.make("manim")
    c = bake._without_bakes(s)
    wire, order = c.wire, c.order
    (tmp_path / "plain.wire").write_bytes(wire)
    pkg = tmp_path / "plain.pldn"
    subprocess.run([pld_ir, "build", str(tmp_path / "plain.wire"), "-o", str(pkg)], check=True, capture_output=True)
    dump = json.loads(subprocess.run([pld_ir, "dump", str(pkg)], capture_output=True, text=True, check=True).stdout)
    nodes = dump["composition"]["nodes"]
    assert [n.get("key") for n in nodes] == [getattr(n, "key", None) for n in order]
    assert {"b", "f", "e0", "e11"} <= {n.get("key") for n in nodes}
    first = next(bake._evaluated_lines(pld_ir, str(pkg), (0, 1)))
    assert list(json.loads(first)["nodes"]) == [str(n["id"]) for n in nodes]


# -- the cloud (S09-like): two trackers the timeline ramps, read by a dt-updater ---------------------------------

def _cloud_dots(ev, frame):
    """Each dot's centre (its box's, in world coordinates, as Manim's `get_x` and `get_y` take it) and opacity."""
    out = []
    for i in range(K.N):
        pts = ev.points(f"e{i}", frame)
        centre = (pts.min(axis=0) + pts.max(axis=0)) / 2
        out.append([float(centre[0]), float(centre[1]), ev.prop(f"e{i}", "fill_opacity", frame)[0]])
    return out


@pytest.mark.parametrize("clock", ["manim", "exact"])
def test_the_cloud_builds_on_either_clock(pld_ir, tmp_path, clock):
    s = cloud_sdk.make(clock)
    got = bake.record(s)  # the updater does not trace: a bake scene of its own
    bake.provide(s, got)
    ev = golden.Evaluated(pld_ir, s, tmp_path, clock)  # every served value verified here
    assert {(v.key, v.prop) for v in got.served} == {("Tracker['b']", "value"), ("Tracker['f']", "value")}
    lit = [k for k in range(len(ev.frames)) if any(o > 0 for _, _, o in _cloud_dots(ev, k))]
    assert lit, "the cloud emits once brightness and frequency rise"


@pytest.mark.parametrize("golden_path,extra,count", [(GOLDEN, None, 65), (GOLDEN_WAIT065, 0.65, 72)],
                         ids=["cloud", "cloud and a 0.65 s wait"])
def test_the_cloud_draws_the_releases_dots(pld_ir, tmp_path, golden_path, extra, count):
    """Frame by frame under Manim's clock: the trackers, and each dot's position and opacity, as the release drew
    them (with a closing 0.65 s wait, which Manim plays as len(arange(0, 0.65, 0.1)) = 7 frames, not frozen as
    6). Both sides run `cloud_common.step` on the trackers' values, so a dot differs only where those differ.

    The tolerance (C3's ruling): positions within 1e-12 absolute and the trackers within 1e-14 relative, both
    far below one pixel at 1080p (about 0.0074 units); opacity, and so every emission (a dot on or parked),
    exact. Why not bit for bit: only the last bit of numpy's `smooth` of the release's frame alpha against the
    engine's evaluation of the same rate is in play, and a position sums such values times dt. The test prints
    whether the run matched bit for bit."""
    if not golden_path.is_file():
        pytest.skip(f"no release golden at {golden_path} (tests/parity/generators/m1b_cloud.py)")
    lines = [json.loads(x) for x in golden_path.read_text().splitlines() if x.strip()]
    frames = [x for x in lines if "frame" in x]
    counts = next(x["counts"] for x in lines if "counts" in x)
    assert sum(c["frames"] for c in counts) == len(frames) == count
    s = cloud_sdk.make("manim", extra_wait=extra)
    got = bake.record(s)
    bake.provide(s, got)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert len(ev.frames) == count + 1  # the scene's frames, which the release draws, and the frame at its end
    exact = True
    for rec in frames:
        k = rec["frame"]
        for name in ("b", "f"):
            ours = ev.prop(name, "value", k)[0]
            assert ours == pytest.approx(rec[name], rel=1e-14, abs=1e-15), (k, name, ours, rec[name])
            exact = exact and ours == rec[name]
        for i, (a, b) in enumerate(zip(_cloud_dots(ev, k), rec["dots"], strict=True)):
            assert a[2] == b[2], (k, i, a, b)  # on or parked: the emission is the same
            assert a[0] == pytest.approx(b[0], abs=1e-12) and a[1] == pytest.approx(b[1], abs=1e-12), (k, i, a, b)
            exact = exact and a == b
    print(f"the cloud against the release: {'bit for bit' if exact else 'within the tolerances'}")


# -- determinism: two fresh builder runs, one package ---------------------------------------------------------------

_CLOUD_TWICE = textwrap.dedent('''
    import hashlib, subprocess, sys
    sys.path.insert(0, sys.argv[1])
    from palladion.animation import bake
    from palladion.animation.tests.m1b import cloud_sdk

    bake._SERVING = True  # the route back (conftest.py's `route_back`)
    bake._refuse_beside_animation = lambda c, h, whole=True, **_: bake._refuse_unrecorded(c, h, whole)
    for clock in ("manim", "exact"):
        s = cloud_sdk.make(clock)
        got = bake.record(s)
        bake.provide(s, got)
        wire, record = bake.compiled(s)
        # the build of the wire, accepted as a build accepts one: every served value checked against it
        pkg = f"{clock}.pldn"
        subprocess.run([sys.argv[2], "build", "/dev/stdin", "-o", pkg], input=wire, check=True, capture_output=True)
        bake.accept(record, pkg)
        print(clock, len(got.served), hashlib.sha256(wire).hexdigest())
''')


def test_a_cloud_with_served_reads_builds_to_the_same_bytes_in_two_fresh_processes(pld_ir, tmp_path):
    import os

    script = tmp_path / "twice.py"
    script.write_text(_CLOUD_TWICE)
    env = {**os.environ, "PYTHONHASHSEED": "0", "PALLADION_PLD_IR": pld_ir}
    runs = [subprocess.run([sys.executable, str(script), str(ROOT / "python"), pld_ir], capture_output=True,
                           text=True, env=env, check=True, cwd=tmp_path).stdout.splitlines() for _ in range(2)]
    assert runs[0] == runs[1]
    assert all(int(line.split()[1]) > 0 for line in runs[0])  # each run was served reads
