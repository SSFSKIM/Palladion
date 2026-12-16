"""M1b (C3 V5): a baked step is served a value the timeline animates (a tracker a play drives), as the
scene built without its bakes evaluates it at the frame being stepped (`bake._Working.serve`), and every
served value is checked against the finished package (`bake.verify`, which `golden.Evaluated` runs).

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


def test_a_call_at_a_frames_own_calls_reads_the_frames_value(frames):
    t = tracker("t", (0, 10))
    w = working(t, frame=5)
    assert served(w, t) == 5
    (v,) = w.log.values()
    assert (v.node, v.prop, v.frame, v.phase, v.side, v.at, v.value) == (0, "value", 5, FRAME, "right", 5, (105.0, 0.0))


def test_the_first_frames_call_where_a_clip_starts_reads_after_its_begin(frames):
    t = tracker("t", (5, 10))
    assert served(working(t, frame=5, phase=FIRST_FRAME), t) == 5


@pytest.mark.parametrize("phase", [AFTER_LOOP, FINISH_RESUME])
def test_a_call_before_the_body_where_the_next_clip_starts_reads_the_held_value(frames, phase):
    t = tracker("t", (0, 10), (20, 30))
    w = working(t, frame=20, phase=phase)
    assert served(w, t) == 19  # left(20): nothing moves it over (19, 20)
    assert [(v.side, v.at) for v in w.log.values()] == [("left", 19)]


def test_the_after_loop_call_where_a_clip_ends_reads_its_end(frames):
    """Manim CE 0.20.1 finishes every animation of the play before its after-loop call (scene/scene.py:1376-1380)."""
    t = tracker("t", (0, 10))
    w = working(t, frame=10, phase=AFTER_LOOP)
    assert served(w, t) == 10
    assert [(v.side, v.at) for v in w.log.values()] == [("left", 10)]


def test_a_finishs_resume_where_a_clip_ends_is_not_served_unless_the_value_holds(frames):
    """A finish's resume stands among the play's finishes, in the play's order (Manim CE 0.20.1: `finish()` of each
    animation in turn, scene/scene.py:1376-1378): one of another animation may read the tracker at its last
    interpolation or at its end (the release's finish_order rows: 2.7 or 3.0 by the order of the play's two
    animations). Refused where the value differs across the frame; served where it holds one value."""
    t = tracker("t", (0, 10))
    w = working(t, frame=10, phase=FINISH_RESUME)
    assert w.serve(t, "value") is None
    why = w.why[(id(t), "value")]
    assert why.cause == "instant-finish", why
    assert re.fullmatch(r"at frame 10 Manim makes a write to what it follows \(the end of the animation of value of "
                        r"Tracker\['t'\] at test_bake_served\.py:\d+\): it holds \(109\.0, 0\.0\) at frame 9 and "
                        r"\(110\.0, 0\.0\) at frame 10, so the value this call reads there depends on where it stands "
                        r"against it", why), why
    w = working(t, frame=10, phase=FINISH_RESUME)
    w.evaluation = _Package(1, {(0, "value"): {9: (1.0, 0.0), 10: (1.0, 0.0)}})
    assert w.serve(t, "value") == (1.0, 0.0)


@pytest.mark.parametrize("phase", [AFTER_LOOP, FINISH_RESUME, CALL_UPDATER, BODY_RESUME, bake.DO])
def test_back_to_back_clips_are_not_served_between_them(frames, phase):
    """The first animation's finish and the second's begin are two writes at frame 10, and the value differs across
    them."""
    t = tracker("t", (0, 10), (10, 20))
    w = working(t, frame=10, phase=phase)
    assert w.serve(t, "value") is None
    why = w.why[(id(t), "value")]
    assert why.cause == ("instant-finish" if phase == FINISH_RESUME else "instant"), why
    assert re.fullmatch(r"at frame 10 Manim makes 2 writes in turn to what it follows \(the end of the animation of "
                        r"value of Tracker\['t'\] at test_bake_served\.py:\d+; the start of the animation of value of "
                        r"Tracker\['t'\] at test_bake_served\.py:\d+\): it holds \(109\.0, 0\.0\) at frame 9 and "
                        r"\(110\.0, 0\.0\) at frame 10, so the value this call reads there depends on where it stands "
                        r"among them", why), why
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
    t = tracker("t", (15, 15))
    assert served(working(t, frame=15, phase=phase), t) == 14


def test_the_waits_entry_reads_the_frames_value_after_a_change_at_once(frames):
    t = tracker("t", (10, 10))
    w = working(t, frame=10, phase=WAIT_ENTRY)
    assert served(w, t) == 10
    assert [(v.side, v.at) for v in w.log.values()] == [("right", 10)]


def test_the_waits_entry_after_two_writes_is_served_only_where_the_value_holds(frames):
    """The entry call stands after the body, so after both writes; at an instant of two, it is served only where the
    value holds one value across them (C3's invariance)."""
    t = tracker("t", (0, 10), (10, 10))
    w = working(t, frame=10, phase=WAIT_ENTRY)
    assert w.serve(t, "value") is None and w.why[(id(t), "value")].cause == "instant-late"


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
        pid = node._prop(prop).pid
        return bake._fact_of(node._props.get(pid, UNSET[pid]), clips)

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
    assert why.cause == "instant", why
    assert re.fullmatch(r"at frame 10 Manim makes 2 writes in turn to what it follows \(the change at once of value of "
                        r"Tracker\['t'\] at .* \(a clean-up\); the (change at once|start of the animation) of value of "
                        r"Tracker\['t'\] at .*\): it holds \(109\.0, 0\.0\) at frame 9 and \(110\.0, 0\.0\) at frame "
                        r"10, so the value this call reads there depends on where it stands among them", why), why
    assert w.log == {}


def test_a_finishs_resume_at_a_clean_up_is_not_served(frames):
    """Manim finishes each animation of a play and cleans it up in turn, so a finish's resume may stand before a
    clean-up at its frame or after it: not served where the value differs across it. No scene this build builds
    reaches it yet: a play that suspends an object's updaters calls them on its copies first, which is refused with
    the same remedy (`test_the_remedy_for_a_call_on_a_plays_copy_builds`)."""
    t, facts = _at_end_of_a_play()
    w = _judged(t, facts, FINISH_RESUME)
    assert w.serve(t, "value") is None
    assert w.why[(id(t), "value")].cause == "instant-finish"


@pytest.mark.parametrize("phase", [CALL_UPDATER, BODY_RESUME, bake.DO])
def test_a_body_call_reads_the_value_before_the_next_plays_begin(frames, phase):
    """A change made as the next play begins (an introducer's presence step) comes after the body: a body call
    reads the value before it."""
    t = tracker("t", (0, 10), (15, 15))
    w = working(t, frame=15, phase=phase)
    w.compiled = _Facts({id(t.clips("value")[1]): bake.BEGIN})
    assert served(w, t) == 14


# Presence writes the compile merges at one instant (`bake._Merged`): Manim CE 0.20.1 makes a play's clean-ups first
# (`Scene.play_internal`: each animation's `finish()` and `clean_up_from_scene` in turn, scene/scene.py:1376-1378), then
# its after-loop `update_mobjects(0)` (1379-1380), then the body in the script's order, then the next play's begin
# (`compile_animation_data`: 1308, 1327-1331). A call among them is served only where the value holds one value at
# every prefix of them, frames 9 and 10 included (C3's invariance), wherever the call stands.

C, B, G = bake.CLEANUP, bake.BODY, bake.BEGIN


def _merged_instant(events, before, after):
    """t: the instant at frame 10 where the compile merged `events` (`(origin, presence)`, in Manim's order), the
    package holding `before` at frame 9 and `after` at frame 10."""
    t = tracker("t", (10, 10))
    clip = t.clips("value")[0]
    events = [(o, None if v is None else (v, 0.0), f"#{i}") for i, (o, v) in enumerate(events)]
    facts = _Facts({}, {id(clip): bake._Merged(clip, events)})
    return t, facts, _Package(1, {(0, "value"): {9: (before, 0.0), 10: (after, 0.0)}})


def _judged_merged(events, before, after, phase):
    t, facts, package = _merged_instant(events, before, after)
    w = working(t, frame=10, phase=phase)
    w.compiled, w.evaluation = facts, package
    return t, w


@pytest.mark.parametrize("events,before,after,phase,want", [
    # off/on/off (FadeOut's clean-up, an Add, a ReplacementTransform's begin hiding its source), from on, the package
    # keeping off: the frames differ, whatever the call's place
    ([(C, 0.0), (B, 1.0), (G, 0.0)], 1.0, 0.0, AFTER_LOOP, "instant"),
    ([(C, 0.0), (B, 1.0), (G, 0.0)], 1.0, 0.0, WAIT_ENTRY, "instant"),
    ([(C, 0.0), (B, 1.0), (G, 0.0)], 1.0, 0.0, CALL_UPDATER, "instant"),
    ([(C, 0.0), (B, 1.0), (G, 0.0)], 1.0, 0.0, FINISH_RESUME, "instant-finish"),
    # on/off/on: the frames agree, and a write between them differs
    ([(C, 1.0), (B, 0.0), (G, 1.0)], 1.0, 1.0, AFTER_LOOP, "instant"),
    ([(C, 1.0), (B, 0.0), (G, 1.0)], 1.0, 1.0, bake.DO, "instant"),
    # four writes, the last two at once in the body
    ([(C, 1.0), (B, 1.0), (B, 0.0), (G, 1.0)], 1.0, 1.0, BODY_RESUME, "instant"),
    # every write leaves it as it was: one value wherever the call stands
    ([(C, 1.0), (B, 1.0)], 1.0, 1.0, AFTER_LOOP, 10),
    ([(C, 1.0), (B, 1.0), (G, 1.0)], 1.0, 1.0, CALL_UPDATER, 10),
    ([(C, 1.0), (B, 1.0), (G, 1.0)], 1.0, 1.0, WAIT_ENTRY, 10),
    ([(C, 1.0), (B, 1.0)], 1.0, 1.0, FINISH_RESUME, 10),
    # a write the bake cannot place: its value is not known
    ([(C, 1.0), (None, None)], 1.0, 1.0, AFTER_LOOP, "instant-finish"),
])
def test_a_call_at_merged_presence_writes_is_served_only_where_the_value_holds_across_them(frames, events, before,
                                                                                          after, phase, want):
    t, w = _judged_merged(events, before, after, phase)
    got = w.serve(t, "value")
    if isinstance(want, int):
        assert got == (before, 0.0), w.why
        assert [(v.at, v.value) for v in w.log.values()] == [(10, (before, 0.0))]
        return
    assert got is None
    why = w.why[(id(t), "value")]
    assert why.cause == want, why
    assert why.startswith(f"at frame 10 Manim makes {len(events)} writes in turn to what it follows (#0 "), why


def test_a_merged_write_that_differs_between_frames_that_agree_names_that_write(frames):
    """on/off/on: frames 9 and 10 hold on, and the body's off between them is named, with the value it leaves."""
    t, w = _judged_merged([(C, 1.0), (B, 0.0), (G, 1.0)], 1.0, 1.0, AFTER_LOOP)
    assert w.serve(t, "value") is None
    why = w.why[(id(t), "value")]
    assert re.fullmatch(r"at frame 10 Manim makes 3 writes in turn to what it follows \(#0 \(value of "
                        r"Tracker\['t'\]\); "
                        r"#1 \(value of Tracker\['t'\]\); #2 \(value of Tracker\['t'\]\)\): it holds \(1\.0, 0\.0\) at "
                        r"frame 9 and \(0\.0, 0\.0\) after #1 \(value of Tracker\['t'\]\), so the value this call "
                        r"reads "
                        r"there depends on where it stands among them", why), why


def test_a_call_whose_own_place_reads_a_frames_value_is_refused_where_a_write_between_differs(frames):
    """The rule is the value at every prefix, not at the call's own place: the after-loop call stands after the
    clean-up's off, which frame 10 holds, and is refused for the body's on between it and the begin's off."""
    t, w = _judged_merged([(C, 0.0), (B, 1.0), (G, 0.0)], 0.0, 0.0, AFTER_LOOP)
    assert w.serve(t, "value") is None
    assert "and (1.0, 0.0) after #1 (value of Tracker['t'])" in w.why[(id(t), "value")]


def test_a_read_that_follows_a_merged_write_through_another_value_is_judged_by_it(frames):
    """The reach is transitive: t2 = 2 * t, and t holds merged writes at frame 10. The read of t2 is refused where t
    differs across them, naming t, and served where t holds one value (its own frames then hold one value too)."""
    t, facts, package = _merged_instant([(C, 0.0), (B, 1.0)], 1.0, 1.0)
    t2 = tracker("t2", base=t.read("value") * 2.0)
    w = working(t, t2, frame=10, phase=AFTER_LOOP)
    package.n = 2
    w.compiled, w.evaluation = facts, package
    assert w.serve(t2, "value") is None
    why = w.why[(id(t2), "value")]
    assert "value of Tracker['t'], which it follows, holds (1.0, 0.0) at frame 9 and (0.0, 0.0) after #0" in why, why
    t, facts, package = _merged_instant([(C, 1.0), (B, 1.0)], 1.0, 1.0)
    t2 = tracker("t2", base=t.read("value") * 2.0)
    w = working(t, t2, frame=10, phase=AFTER_LOOP)
    package.n = 2
    w.compiled, w.evaluation = facts, package
    assert w.serve(t2, "value") == (110.0, 0.0)  # the stand-in's value of t2 at frame 10


def test_off_then_on_at_one_instant_between_frames_that_hold_on_is_refused(frames):
    """Two writes, and the prefix between them holds off: refused though frames 9 and 10 both hold on."""
    t, w = _judged_merged([(C, 0.0), (B, 1.0)], 1.0, 1.0, AFTER_LOOP)
    assert w.serve(t, "value") is None
    assert "it holds (1.0, 0.0) at frame 9 and (0.0, 0.0) after #0" in w.why[(id(t), "value")]


def test_a_write_that_leaves_its_key_as_both_frames_hold_it_is_not_counted(frames):
    """The end of a clip that alone changes s from frame 9 to frame 10, which both hold at one value (a hold over
    the play), and a clean-up of t there: one write changes anything, and the after-loop call reads frame 10."""
    t = tracker("t", (10, 10))
    s_ = tracker("s", (0, 10))
    u = tracker("u", base=t.read("value") + s_.read("value"))
    w = working(t, s_, u, frame=10, phase=AFTER_LOOP)
    w.compiled = _Facts({id(t.clips("value")[0]): bake.CLEANUP})
    w.evaluation = _Package(3, {(1, "value"): {9: (5.0, 0.0), 10: (5.0, 0.0)}})
    assert w.serve(u, "value") == (110.0, 0.0)


def test_a_write_of_unknown_value_beside_another_writer_of_its_key_is_refused(frames):
    """Frames 9 and 10 hold one value of t, and t has two writes at frame 10 (the end of an animation and a change at
    once after it): neither is the only change of t, the end's value is not read off its clip, and the read is
    refused."""
    t = tracker("t", (0, 10), (10, 10))
    w = working(t, frame=10, phase=AFTER_LOOP)
    w.evaluation = _Package(1, {(0, "value"): {9: (5.0, 0.0), 10: (5.0, 0.0)}})
    assert w.serve(t, "value") is None
    assert "the bake does not know what the end of the animation of value of Tracker['t'] at " in \
        w.why[(id(t), "value")]


def test_more_writes_at_an_instant_than_the_bound_are_refused_by_name(frames):
    from palladion.animation import invariance

    n = invariance.MAX_WRITES + 1
    t, w = _judged_merged([(B, 1.0)] * n, 1.0, 1.0, AFTER_LOOP)
    assert w.serve(t, "value") is None
    assert w.why[(id(t), "value")].endswith(f"more than the {invariance.MAX_WRITES} the bake follows")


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
                                              r"Manim "
                                              r"makes 2 writes in turn to what it follows \(the end of the animation "
                                              r"of value of Tracker\['t'\] at .*; the start of the animation of value "
                                              r"of Tracker\['t'\] at .*\): it holds \(109\.0, 0\.0\) at frame 9 and "
                                              r"\(110\.0, 0\.0\) at frame 10, so the value this call reads there "
                                              r"depends on where it stands among them; the bake records numbers each "
                                              r"frame\. Put a Wait of one frame between this call and the changes "
                                              r"after "
                                              r"it at that frame \(it delays them, and everything after them, by one "
                                              r"frame\)\. Fix: Apply the one remedy the message gives"):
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


def _ramps(gap: bool, clock: str = "manim", first: float = 1.0):
    t = ValueTracker(0.0, key="t")
    d = Dot()
    d.node.key = "d"
    d.add_updater(_follower(t))
    tl = [t.animate(run_time=1.0).set_value(first)] + ([Wait(1.0)] if gap else []) + \
        [t.animate(run_time=1.0).set_value(2.0), Wait(0.5)]
    return _scene(d, timeline=Sequential(*tl), clock=clock)


@pytest.mark.parametrize("clock", ["manim", "exact"])
def test_a_scene_reading_an_animated_tracker_builds_and_draws_the_served_value(pld_ir, tmp_path, clock):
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
                        r"of value of Tracker\['t'\] at test_bake_served\.py:\d+\): it holds \([0-9.]+, 0\.0\) at "
                        r"frame "
                        r"9 and \(1\.0, 0\.0\) at frame 10, so the value this call reads there depends on where it "
                        r"stands among them; the bake records numbers each frame\. " + _WAIT + _FIX, str(e.value))


def test_the_remedy_for_back_to_back_animations_builds(pld_ir, tmp_path):
    """The fix line's remedy: a wait between the two animations."""
    _built(pld_ir, _ramps(gap=True), tmp_path)


def _do_at_a_set(apart: bool):
    t = ValueTracker(0.0, key="t")
    d = Dot()
    d.node.key = "d"
    d.add_updater(_follower(t))
    seen = []
    tl = [Wait(1.0), t.animate(run_time=0).set_value(5.0)] + ([Wait(0.1)] if apart else []) + \
        [Do(lambda: seen.append(float(t.get_value()))), Wait(0.5)]
    return _scene(d, timeline=Sequential(*tl), clock="exact"), seen


def test_a_do_at_the_instant_a_read_tracker_is_set_is_refused(pld_ir):
    s, _ = _do_at_a_set(apart=False)
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: Do\(.*\) .*reads value of "
                                                              r"Tracker\['t'\], .*the change at once of value of "
                                                              r"Tracker\['t'\] at .* at frame 10, and the bake does "
                                                              r"not know whether this call comes before that change "
                                                              r"or after it"):
        bake.record(s)


def test_the_remedy_for_a_do_at_a_set_builds_and_reads_the_set_value(pld_ir, tmp_path):
    """The fix line's remedy: the change moved by a frame from the Do."""
    s, seen = _do_at_a_set(apart=True)
    got, _ = _built(pld_ir, s, tmp_path)
    assert seen == [5.0]
    assert any(v.phase == bake.DO and v.value[0] == 5.0 for v in got.served)


def test_a_box_of_an_animated_object_stays_refused_and_its_remedy_builds(pld_ir, tmp_path):
    """Its remedy: read a tracker that moves with it instead of the object's position."""
    t = ValueTracker(0.0, key="t")
    e, d = Dot(), Dot()
    e.node.key, d.node.key = "e", "d"

    def follow(m, dt):
        m.set_y(e.get_x())

    d.add_updater(follow)
    s = _scene(d, e, timeline=Sequential(e.animate(run_time=1.0).set_x(1.0), Wait(0.5)), clock="exact")
    with bake.forced(s), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*reads the anchor box of Dot"):
        bake.record(s)
    d2 = Dot()
    d2.node.key = "d"
    d2.add_updater(lambda m, dt: m.set_y(t.get_value()))
    _built(pld_ir, _scene(d2, timeline=Sequential(t.animate(run_time=1.0).set_value(1.0), Wait(0.5)),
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

    with bake.forced(s := make(True)), pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: .*value of "
                                                                            r"Tracker\['w'\], which an updater's step "
                                                                            r"writes"):
        bake.record(s)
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
                                                              r"step is not given as a number; the bake records "
                                                              r"numbers each frame\. Read the time from a "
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
# the fade of a dot whose visibility also reads time + k > 0.5, a frozen one-frame wait (no call), k set to 0 at
# once, then Wait(1): on the scene's list and that predicate
RELEASE_REMOVAL_TIMED_FROZEN = [True] * 10 + [False] + [False] * 12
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


def _removal_scene(then: str | None = None, timed: bool = False):
    """The dot of `_presence_scene`, on the scene's list from the start, faded out (linear, one second) and so
    removed at the fade's end, then a one-second wait. With `then` "set", the tracker its `visible` reads is set
    at once to 0 right after the fade; "apart", a frame later; "frozen", after a frozen one-frame wait. With
    `timed`, its visibility reads time() + k > 0.5."""
    from palladion.expr import time

    from palladion import FadeOut
    from palladion.rate import linear

    k = ValueTracker(1.0, key="k")
    dot, m = Dot(), Dot()
    dot.node.key, m.node.key = "dot", "m"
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
    it starts. The visibility predicate's hold over the fade also ends there, and leaves its value as it was: the
    clean-up is the one write that changes what the call reads, so it is served."""
    s, seen = _removal_scene()
    got, _ = _built(pld_ir, s, tmp_path)
    assert seen == RELEASE_REMOVAL
    after = next(v for v in got.served if v.phase == AFTER_LOOP and v.frame == 10)
    assert (after.side, after.at, after.value[0]) == ("left", 10, 0.0)


def test_a_read_between_a_clean_up_and_a_set_at_its_frame_is_refused_and_its_remedy_builds(pld_ir, tmp_path):
    """The after-loop call stands after the fade's clean-up and before the set the body makes at that frame, and
    the value differs across the frame's writes (the presence step's off, the end of the visibility predicate's
    hold over the fade, the set). The facts, then the one remedy, which builds: a frame between the end of the fade
    and the set (it delays the set, and what follows, by one frame)."""
    s, _ = _removal_scene(then="set")
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:"
                        r"\d+ .*, which reads visible of Dot\['dot'\], at frame 10 Manim makes 3 writes in turn to "
                        r"what it follows \(the change at once of value of Tracker at test_bake_served\.py:\d+ \(a "
                        r"clean-up\); the end of the animation of value of Tracker at test_bake_served\.py:\d+; the "
                        r"change at once of value of Tracker\['k'\] at test_bake_served\.py:\d+\): "
                        r"value of Tracker, which it follows, holds \(1\.0, 0\.0\) at frame 9 and \(0\.0, 0\.0\) at "
                        r"frame 10, so the value this call reads there depends on where it stands among them; the bake "
                        r"records numbers each frame\. " + _WAIT + _FIX, str(e.value)), str(e.value)
    s, seen = _removal_scene(then="apart")
    _built(pld_ir, s, tmp_path)
    assert seen[:11] == RELEASE_REMOVAL[:11]  # the fade's calls, its after-loop call's after the clean-up


_WAIT = (r"Put a Wait of one frame between this call and the changes after it at that frame \(it delays them, and "
         r"everything after them, by one frame\)\.")
_FROZEN = (r"Put a frozen wait of one frame, Wait\(1 / fps, frozen_frame=True\), between {where} \(it delays {what}, "
           r"and everything after {after}, by one frame, and no updater runs in that frame: the scene's time moves "
           r"on a "
           r"frame that no dt reaches an updater for, so one that adds up its dt falls a frame behind it for good; a "
           r"plain one-frame Wait would call it three times there\)\.")


def test_a_clean_up_and_a_set_where_the_value_reads_the_time_has_the_frozen_wait_remedy(pld_ir, tmp_path):
    """Where the value read also follows the time, a plain wait's remedy leaves the set right after that wait's
    after-loop call, which reads the value between two frames again: the one remedy is a frozen wait, where Manim
    calls no updater. It builds with the same updater, and reads what CE 0.20.1 reads with that remedy."""
    s, _ = _removal_scene(then="set", timed=True)
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater look at .*, which reads visible of Dot\['dot'\], at frame "
                        r"10 Manim makes 2 writes in turn to what it follows \(the change at once of value of Tracker "
                        r"at .* \(a clean-up\); the change at once of value of Tracker\['k'\] at .*\): .* so the value "
                        r"this call reads there depends on where it stands among them; the bake records numbers each "
                        r"frame\. "
                        + _FROZEN.format(where="this call and the changes after it at that frame", what="them",
                                         after="them") + _FIX, str(e.value)), str(e.value)
    s, seen = _removal_scene(then="frozen", timed=True)
    _built(pld_ir, s, tmp_path)
    assert seen == RELEASE_REMOVAL_TIMED_FROZEN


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
                        r"test_bake_served\.py:\d+ \(visible of Dot\['dot'\]\)\): it holds 1\.0 at frame 9 and 0\.0 "
                        r"after the clean-up's off at test_bake_served\.py:\d+ \(visible of Dot\['dot'\]\), so the "
                        r"value this call reads there depends on where it stands among them; the bake records numbers "
                        r"each frame\. " + _WAIT + _FIX, str(e.value)), str(e.value)
    s, seen = _readded(apart=False, reads=False)
    _built(pld_ir, s, tmp_path, "unread")
    assert seen
    s, seen = _readded(apart=True)
    _built(pld_ir, s, tmp_path, "apart")
    assert seen == RELEASE_READDED_APART


def _replaced():
    """A dot faded out (linear, one second), added back at once, then replaced by another (a ReplacementTransform,
    linear, one second) and a one-second wait; another object's updater reads whether the dot shows. At the fade's
    end Manim writes the dot's presence three times: the clean-up's off, the Add's on, and the transform's."""
    from palladion import Add, FadeOut
    from palladion.animation import ReplacementTransform
    from palladion.rate import linear

    dot, target, m = Dot(), Dot(), Dot()
    dot.node.key, target.node.key, m.node.key = "dot", "target", "m"
    target.set_x(2.0)
    seen = []

    def look(mob, dt):
        on = bool(dot.visible)
        seen.append(on)
        mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    tl = [FadeOut(dot, run_time=1.0, rate_func=linear), Add(dot),
          ReplacementTransform(dot, target, run_time=1.0, rate_func=linear), Wait(1.0)]
    return _scene(dot, m, timeline=Sequential(*tl)), seen


# the dot on the scene's list (Manim CE 0.20.1, tests/parity/generators/m1b_served_release.py's replaced): the fade
# (its first frame, nine frames: on; its after-loop call: off), the transform, which keeps its source on the list
# until its clean-up (ten calls: on; its after-loop call: off), then Wait(1) (off)
RELEASE_REPLACED = [True] * 10 + [False] + [True] * 10 + [False] * 13


def test_a_call_among_a_clean_up_an_add_and_a_replacement_is_refused(pld_ir, tmp_path):
    """Three writes of the dot's presence at the fade's end (frame 10), in Manim CE 0.20.1's order: the fade's
    clean-up's off (scene/scene.py:1376-1378), the Add's on (the script's body), and the transform's begin
    (1308, 1327-1331), whose source the package hides (off); the package keeps off. The release's fade after-loop
    call (1379-1380) reads off, after the clean-up and before the Add (RELEASE_REPLACED: on at frame 9, off there),
    and the value is not one value across the three writes: refused (C3's invariance), whatever the call's own place
    reads."""
    s, _ = _replaced()
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:\d+ .*, which reads visible "
                        r"of Dot\['dot'\], at frame 10 Manim makes 3 writes in turn to what it follows \(the "
                        r"clean-up's "
                        r"off at test_bake_served\.py:\d+ \(visible of Dot\['dot'\]\); the body's on at "
                        r"test_bake_served\.py:\d+ \(visible of Dot\['dot'\]\); the begin's off at "
                        r"test_bake_served\.py:\d+ \(visible of Dot\['dot'\]\)\): it holds 1\.0 at frame 9 and 0\.0 at "
                        r"frame 10, so the value this call reads there depends on where it stands among them; the bake "
                        r"records numbers each frame\. Put a Wait of one frame between this call and the changes after "
                        r"it at that frame \(it delays them, and everything after them, by one frame\)\." + _FIX,
                        str(e.value)), str(e.value)
    assert RELEASE_REPLACED[9:11] == [True, False]


def _replacing(remedy: bool = False):
    """A dot replaced by another (a ReplacementTransform, linear, one second) between two one-second waits; another
    object's updater reads whether the dot shows (`remedy`: the updater off for the transform's play)."""
    from palladion import AddUpdater, RemoveUpdater
    from palladion.animation import ReplacementTransform
    from palladion.rate import linear

    dot, target, m = Dot(), Dot(), Dot()
    dot.node.key, target.node.key, m.node.key = "dot", "target", "m"
    target.set_x(2.0)
    seen = []

    def look(mob, dt):
        on = bool(dot.visible)
        seen.append(on)
        mob.set_x(1.0 if on else 0.0)

    m.add_updater(look)
    rt = ReplacementTransform(dot, target, run_time=1.0, rate_func=linear)
    tl = [Wait(1.0), RemoveUpdater(m, look), rt, AddUpdater(m, look), Wait(1.0)] if remedy else \
        [Wait(1.0), rt, Wait(1.0)]
    return _scene(dot, m, timeline=Sequential(*tl)), seen


def test_a_read_of_a_replaced_source_during_its_play_is_refused_by_name(pld_ir, tmp_path):
    """The package takes the transform's source off the screen at its start and draws the morph in its place; Manim
    keeps the source on the scene's list until the transform's clean-up (RELEASE_REPLACED: on through the transform's
    calls). A read of its visibility during that play is refused by name; the remedy, the updater off for the play,
    builds."""
    s, _ = _replacing()
    with bake.forced(s), pytest.raises(DiagnosticError) as e:
        bake.record(s)
    assert re.fullmatch(r".*BAKE_ANIMATED_READ: the updater look at test_bake_served\.py:\d+ .*, which reads visible "
                        r"of Dot\['dot'\], it is what ReplacementTransform at test_bake_served\.py:\d+ replaces from "
                        r"frame 10 to frame 20: the build takes it off the screen there and draws the morph in its "
                        r"place, where Manim keeps it on the scene through that play, so what this call reads of it is "
                        r"not what Manim's reads; the bake records numbers each frame\. Read whether the object shows "
                        r"before that play or after it, not during it\." + _FIX, str(e.value)), str(e.value)
    s, seen = _replacing(remedy=True)
    _built(pld_ir, s, tmp_path, "replacing")
    assert seen[:12] == [True] * 12 and seen[12:] and not any(seen[12:]), seen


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
    (`test_a_finishs_resume_where_a_clip_ends_is_not_served_unless_the_value_holds`)."""
    s, seen = _finish_order(reverse)
    with bake.forced(s), pytest.raises((UpdaterRefused, DiagnosticError)):
        bake.record(s)
    assert 2.7 not in seen and 3.0 not in seen


def test_an_updater_following_a_tracker_during_its_animation_is_served_on_ordinary_frames(pld_ir, tmp_path):
    """The invariance check runs only at an instant of several writes: on a play's own frames the call stands after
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
                        r"of the animation of value of Tracker\['t'\] at .*\): value of Tracker\['t'\], which it "
                        r"follows, holds \(0\.9, 0\.0\) at frame 9 and \(1\.0, 0\.0\) at frame 10, so the value this "
                        r"call reads there depends on where it stands among them; the bake records numbers each "
                        r"frame\. "
                        + _FROZEN.format(where="this call and the changes after it at that frame", what="them",
                                         after="them") + _FIX, str(e.value)), str(e.value)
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
                                                              r"is the value at neither frame; the bake records "
                                                              r"numbers each frame\. " + remedy):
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
                                                              r".*; the bake records numbers each frame\. "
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


def _fade(group: bool):
    """A square whose fill is set to 0.5 and which then fades out (alone, or as the member of an object that holds
    it and that the fade takes), while another object's updater reads its fill and stroke opacity."""
    from palladion import FadeOut, Square, VMobject
    from palladion.rate import linear

    a = Square().set_fill(opacity=1.0)
    a.node.key = "a"
    subject = a
    if group:
        subject = VMobject()
        subject.add(a)
        subject.node.key = "holder"
    m = Dot()
    m.node.key = "m"
    seen = []

    def look(mob, dt):
        seen.append((float(a.get_fill_opacity()), float(a.get_stroke_opacity())))
        mob.set_x(0.0)

    m.add_updater(look)
    tl = [a.animate(run_time=1.0, rate_func=linear).set_fill(opacity=0.5),
          FadeOut(subject, run_time=1.0, rate_func=linear), Wait(0.5)]
    return _scene(subject, m, timeline=Sequential(*tl)), seen


@pytest.mark.parametrize("group", [False, True], ids=["the square faded", "the object holding it faded"])
def test_a_paint_read_under_a_fade_composes_the_opacity_and_matches_the_release(pld_ir, tmp_path, group):
    """A fade writes the node's opacity (or its holder's), which multiplies what the square paints; Manim's fade
    writes the paint itself. A paint read composes the two, so halfway through the fade the fill reads 0.25 and
    the stroke 0.5, as the release reads them, call by call."""
    s, seen = _fade(group)
    got, _ = _built(pld_ir, s, tmp_path)
    assert len(seen) == len(RELEASE_FADE)
    for k, (ours, theirs) in enumerate(zip(seen, RELEASE_FADE, strict=True)):
        assert ours == pytest.approx(theirs, abs=1e-12), (k, ours, theirs)
    assert seen[16] == (0.25, 0.5)  # halfway: the fade's fifth frame
    assert {"opacity", "fill_opacity"} <= {v.prop for v in got.served}  # each factor served, and verified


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
                 "against a change of the value).")
_CAUSE_TEXT = {
    "runtime": (r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: .*reads value of Tracker\['u'\], its value follows "
                r"a runtime input, which a step is not given as a number; the bake records numbers each frame\. Give "
                r"a number in place of the runtime input \(the scene then no longer takes that input\)\." + _FIX),
    "time-in-a-do": (r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: Do\(.*\) .*uses .* as a number \(float\(\)\) "
                     r"while it steps, which reads the scene's time, a value a step is not given as a number; the bake "
                     r"records numbers each frame\. Read the time from a ValueTracker of its own, "
                     r"ValueTracker\(time\(\)\) added to the scene, with get_value\(\)\." + _FIX),
    "frame0": (r".*test_bake_served\.py:\d+: BAKE_ANIMATED_READ: Do\(.*\) .*reads value of Tracker\['t'\], the "
               r"animation of value of Tracker\['t'\] at test_bake_served\.py:\d+ changes it at frame 0, and the "
               r"scene has no frame before that; the bake records numbers each frame\. Start that change a frame "
               r"later, with a Wait of one frame before it \(it delays that change, and everything after it, by one "
               r"frame\)\." + _FIX),
}


# -- verify: the finished package against what was served ---------------------------------------------------------

def test_a_package_that_evaluates_a_served_value_otherwise_fails_by_name(pld_ir, tmp_path):
    got, ev = _built(pld_ir, _ramps(gap=True), tmp_path, "true")
    bake.verify(got, ev.package)  # the package built from it holds every served value
    v = got.served[len(got.served) // 2]
    tampered = dataclasses.replace(got, served=(dataclasses.replace(v, value=(v.value[0] + 1.0, *v.value[1:])),))
    with pytest.raises(DiagnosticError, match=rf"BAKE_SERVED_READ_DIFFERS: the bake gave a step value of "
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
    with pytest.raises(DiagnosticError, match=rf"BAKE_SERVED_READ_DIFFERS: the bake gave a step value of "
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
    with pytest.raises(DiagnosticError, match=rf"BAKE_SERVED_READ_DIFFERS: the bake gave a step value of "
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
    its member there, and a refusal later in the loop's compile leaves the member as it was before the record
    (out of the row, its layout settings its own), as any failed compile does."""
    from palladion.expr import time
    from palladion.layout import Flex
    from palladion.layout.tests.test_vocabulary import rect

    a, x = rect(key="a"), rect(key="x")
    x.node.set_layout_item(grow=1.0)
    row = Flex(a, key="row")
    d = Dot()
    d.add_updater(lambda m, dt: m.set_x(1.0 if float(time()) > 0.5 else 0.0))  # refused in the loop
    s = _scene(row, d, timeline=Sequential(row.animate.add(x), Wait(1.0)), clock=clock)
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        bake.record(s)
    assert row.submobjects == [a] and x.node.parent is None and x.node.layout_item == {"grow": 1.0}
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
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
