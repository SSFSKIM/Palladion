"""`Compiler.release_spans` against the pinned release (C3 V3, the release-spans head;
`docs/doperpowers/plans/2026-12-13-p1-c3-v3-release-spans.md`).

Each shape is written twice, once for the pinned Manim CE 0.20.1 (`release_spans_runs.py` in
`docs/doperpowers/ledgers/2026-12-13-p1-c3-v3-release-spans-runs/`, whose output is
`release_spans_runs.json` beside this file) and once here in the SDK, and the read must give
the release's spans of each tracked object: the frames on which its flag holds the object at
the update pass, `[start, end)`, with the animation whose suspend opened each and the one whose
resume closed it, by the tag the release side gives it. The read is asked where `V5`'s emitter
asks it, from `Mobject._emit_updaters`."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

import palladion as P
from palladion import timeline as TL
from palladion.mobject.handle import Mobject
from palladion.timeline import run as RUN
from palladion.timeline import solve
from palladion.timeline.animation import played

RECORD = json.loads((Path(__file__).resolve().parent / "release_spans_runs.json").read_text())


def H(m, t, **kw):
    return P.AnimationGroup(P.Wait(t), group=m, **kw)


class Shape:
    """A shape in the SDK: its tracked handles by the release side's names, its tagged items, its scene."""

    def __init__(self, tracked: dict, add=None):
        self.tracked, self.tags = tracked, {}
        self.scene = TL.Scene(fps=10)
        self.scene.add(*(tracked.values() if add is None else add))

    def tag(self, item, name: str):
        self.tags[name] = item
        return item

    def H(self, m, t, name="h", **kw):
        return self.tag(H(m, t, **kw), name)


def asked(monkeypatch, scene, ask):
    """`ask(compiler)` from `Mobject._emit_updaters`, as the emitter asks; the compile runs to its end (the end
    check included). Returns what `ask` returned."""
    got = {}
    real = Mobject._emit_updaters

    def emit(compiler, reached):
        got["v"] = ask(compiler)
        return real(compiler, reached)

    with monkeypatch.context() as m:  # restored however the compile ends (read a17c742f, finding 9)
        m.setattr(Mobject, "_emit_updaters", staticmethod(emit))
        scene.to_wire()
    return got["v"]


def spans_of(monkeypatch, sh: Shape) -> dict:
    by_id = {id(played(v)): k for k, v in sh.tags.items()}

    def name(item):
        return by_id.get(id(item), type(item).__name__)

    def ask(c):
        out = {}
        for k, h in sh.tracked.items():
            v = c.release_spans(h.node)
            out[k] = v if isinstance(v, RUN.Unknown) else [[s, e, name(o), name(cl)] for s, e, o, cl in v]
        return out

    return asked(monkeypatch, sh.scene, ask)


# -- the shapes, the SDK side (the release side: release_spans_runs.py, same names) -------------------------------
def x1():
    return {"x": P.Dot()}


def xy():
    return {"x": P.Dot(), "y": P.Dot([-2, -1, 0])}


def fam():
    c1, c2 = P.Square(), P.Circle()
    return {"c1": c1, "c2": c2}, [P.VGroup(c1, c2)]


def pc1():
    c1 = P.Square()
    return c1, P.VGroup(c1)


def _r1(which):
    tracked, (p,) = fam()
    sh = Shape(tracked, [p])
    sh.scene.timeline = TL.Sequential(sh.H(p if which == "P" else tracked["c1"], 1), P.Wait(.3))
    return sh


def _fam5(outer, inner, succession):
    c1, p = pc1()
    sh = Shape({"c1": c1}, [p])
    obj = {"P": p, "c1": c1}
    b = sh.H(obj[inner], 1, "b")
    sh.scene.timeline = TL.Sequential(TL.Parallel(sh.H(obj[outer], 2, "a"), P.Succession(b) if succession else b),
                                      P.Wait(.3))
    return sh


def _sh(tracked, body):
    sh = Shape(tracked)
    sh.scene.timeline = body(sh, *tracked.values())
    return sh


S, Pa, W = TL.Sequential, TL.Parallel, P.Wait
SHAPES = {
    # the suspension runs (R1-R6)
    "r1a": lambda: _r1("P"),
    "r1b": lambda: _r1("c1"),
    "r2s": lambda: _sh(x1(), lambda s, x: S(P.Succession(s.H(x, .5, "a"), W(.3), s.H(x, .5, "b")), W(.3))),
    "r2l": lambda: _sh(x1(), lambda s, x: S(s.tag(P.AnimationGroup(s.H(x, .5, "a"), W(.3), s.H(x, .5, "b"),
                                                                     lag_ratio=1), "g"), W(.3))),
    "r3": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, 2, "long"), S(W(.5), s.H(x, 1))), W(.3))),
    "r3b": lambda: _sh(x1(), lambda s, x: S(Pa(S(W(.5), s.H(x, 1)), W(2)), W(.3))),
    "r4": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, 2, "long"), s.tag(P.LaggedStart(W(.5), s.H(x, 1), lag_ratio=1),
                                                                          "g")), W(.3))),
    "r4b": lambda: _sh(x1(), lambda s, x: S(Pa(s.tag(P.LaggedStart(W(.5), s.H(x, 1), lag_ratio=1), "g"), W(2)),
                                            W(.3))),
    "r5": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, 2, "a"), s.H(x, 1, "b")), W(.3))),
    "r5b": lambda: _fam5("P", "c1", False),
    "r6a": lambda: _fam5("P", "c1", True),
    "r6b": lambda: _fam5("c1", "P", True),
    "r7": lambda: _sh(x1(), lambda s, x: S(Pa(S(Pa(s.H(x, .5), W(1)), W(.5))), W(.3))),
    "r8a": lambda: _sh(x1(), lambda s, x: S(Pa(S(s.H(x, 1, "a"), W(1)), S(W(1), s.H(x, 1, "b"))), W(.3))),
    "r8b": lambda: _sh(x1(), lambda s, x: S(Pa(S(W(1), s.H(x, 1, "b")), S(s.H(x, 1, "a"), W(1))), W(.3))),
    "r9a": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, 1, "a").at(1), s.H(x, 1, "b").at(3)), W(.5))),
    "r9b": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, 2, "a").at(1), s.H(x, 1, "b").at(2)), W(.5))),
    # the architectural read's runs
    "live-first": lambda: _sh(x1(), lambda s, x: S(Pa(s.tag(P.Indicate(x, run_time=1), "ind"), s.H(x, 2)), W())),
    "live-second": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, 2), s.tag(P.Indicate(x, run_time=1), "ind")), W())),
    "fadein-group": lambda: _fadein(),
    "lagged-animate": lambda: _sh(xy(), lambda s, x, y: S(s.tag(P.LaggedStart(
        s.tag(x.animate.shift(P.RIGHT), "ax"), s.tag(y.animate.shift(P.UP), "ay"), lag_ratio=.5), "g"), W())),
    "nested-implicit": lambda: _sh(xy(), lambda s, x, y: S(s.tag(P.AnimationGroup(
        s.tag(P.AnimationGroup(s.tag(P.Indicate(x), "ix"), W(.5)), "inner"), s.tag(P.Indicate(y, run_time=2), "iy")),
        "outer"), W())),
    "nested-explicit": lambda: _sh(xy(), lambda s, x, y: S(s.tag(P.AnimationGroup(
        s.H(x, 1, "inner"), s.tag(P.Indicate(y, run_time=2), "iy")), "outer"), W())),
    "nested-outer-group": lambda: _sh(xy(), lambda s, x, y: S(s.tag(P.AnimationGroup(
        s.tag(P.AnimationGroup(s.tag(P.Indicate(x), "ix")), "inner"), W(2), group=y), "outer"), W())),
    "succession-lagged": lambda: _sh(x1(), lambda s, x: S(P.Succession(s.H(x, 1, "a"), s.H(x, 1, "b"), lag_ratio=.5),
                                                          W())),
    "succession-early-begin": lambda: _sh(x1(), lambda s, x: S(s.tag(P.LaggedStart(
        W(1), P.Succession(s.H(x, 1, "a"), W(.5)), lag_ratio=1), "g"), W())),
    "succession-wait-.9": lambda: _sh(x1(), lambda s, x: S(P.Succession(s.H(x, 1), W(.9)), W())),
    "succession-rt-1.9": lambda: _sh(x1(), lambda s, x: S(P.Succession(s.H(x, 1), W(1), run_time=1.9), W())),
    "squish-early-finish": lambda: _sh(x1(), lambda s, x: S(P.Succession(
        s.H(x, 1, "a"), s.H(x, 1, "b"), rate_func=P.squish_rate_func(P.linear, 0, .5)), W())),
    "zero-member-beside": lambda: _sh(xy(), lambda s, x, y: S(Pa(s.H(y, 0, "z"), s.H(x, 1)), W())),
    "zero-member-succession": lambda: _sh(xy(), lambda s, x, y: S(Pa(P.Succession(s.H(y, 0, "z"), W(1)), s.H(x, 1)),
                                                                  W())),
    "subframe-alone": lambda: _sh(x1(), lambda s, x: S(s.H(x, .05), W())),
    "subframe-beside-wait": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, .05), W(1)), W())),
    "nested-succession-group": lambda: _sh({"d": P.Square()}, lambda s, d: S(W(.5), s.tag(P.AnimationGroup(
        s.tag(P.Succession(W(1), group=d), "succ")), "outer"), W(.5))),
    # V5's head-1 shapes (holder_ends.py in its runs ledger)
    "v5-brief": lambda: _sh(xy(), lambda s, x, y: S(Pa(s.H(x, .01), _mv(s, y)), W())),
    "v5-brief-ii": lambda: _sh(xy(), lambda s, x, y: S(s.H(x, .01), _mv(s, y), W())),
    "v5-brief-1f": lambda: _sh(xy(), lambda s, x, y: S(s.H(x, .01, run_time=.1), _mv(s, y), W())),
    "v5-handoff": lambda: _sh(xy(), lambda s, x, y: S(Pa(P.Succession(
        s.tag(P.AnimationGroup(s.tag(P.Indicate(x, run_time=1), "ind")), "g"), W(1)), _mv(s, y)), W())),
    "v5-live": lambda: _sh(xy(), lambda s, x, y: S(Pa(s.tag(P.Indicate(x, run_time=1), "ind"), _mv(s, y)), W())),
    "v5-overlap-brief": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, .01, "brief"), s.H(x, 2, "long")), W())),
    "v5-beside-succession": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, 2, "long"), P.Succession(
        s.tag(P.Indicate(x, run_time=1), "ind"), W(1))), W())),
    "v5-pinned-dropped": lambda: _sh(x1(), lambda s, x: S(Pa(s.H(x, 2, "long"),
                                                             s.tag(P.Indicate(x, run_time=1), "ind").at(.5)), W())),
    # read a17c742f's scenes (2026-12-13), each as the reader built it
    "read-2a-fadeout-unsuspended": lambda: _sh(x1(), lambda s, x: S(Pa(s.tag(P.FadeOut(
        x, suspend_mobject_updating=False), "out"), W(2)), W())),
    "read-2b-fadeout-in-branch": lambda: _sh(x1(), lambda s, x: S(Pa(S(s.tag(P.FadeOut(x), "out"), W(1)), W(3)), W())),
    "read-3-rotate-beside": lambda: _sh(xy(), lambda s, x, y: S(W(1), s.tag(P.Rotate(y, 1), "rot"), W(1))),
    "read-4-replacement": lambda: _morph(P.ReplacementTransform),
    "read-4-matching-shapes": lambda: _morph(P.TransformMatchingShapes),
    "read-4-fade-transform": lambda: _morph(P.FadeTransform),
    "read-5-changespeed-fadein": lambda: _changespeed(True),
    "read-5-changespeed-fadein-unsuspended": lambda: _changespeed(False),
    "read-6-zero-duration-group": lambda: _zero_group(),
    # the .animate fence: the SDK's nearest form of C3's counter-scene (an .animate after a holder, in a Succession)
    "animate-after-holder": lambda: _sh(x1(), lambda s, x: S(P.Succession(s.H(x, 1), s.tag(x.animate.shift(P.RIGHT),
                                                                                         "ax")), W())),
    # the one-frame hole on trunk (V3's probe at 61cf8346a)
    "trunk-hole": lambda: _sh(x1(), lambda s, x: S(s.H(x, .01), W(1).until(1.1))),
}


def _morph(cls):
    x, y = P.Dot(), P.Dot([-2, -1, 0])
    sh = Shape({"x": x, "y": y}, add=[x])
    sh.scene.timeline = TL.Sequential(cls(x, y), W())
    return sh


def _changespeed(suspends: bool):
    x = P.Dot()
    sh = Shape({"x": x}, add=[])
    fade = P.FadeIn(x) if suspends else P.FadeIn(x, suspend_mobject_updating=False)
    sh.scene.timeline = TL.Sequential(sh.tag(P.AnimationGroup(P.ChangeSpeed(fade, {0: 1, 1: 1}), W(2)), "g"), W())
    return sh


def _zero_group():
    x = P.Dot()
    sh = Shape({"x": x}, add=[])
    sh.scene.timeline = TL.Sequential(TL.Parallel(P.AnimationGroup(P.FadeIn(x), W(1), run_time=0,
                                                                   rate_func=lambda t: t), W(1)), W())
    return sh


def _mv(s, y):
    return s.tag(y.animate(run_time=2).shift(P.RIGHT), "move")


def _fadein():
    x = P.Dot()
    sh = Shape({"x": x}, add=[])
    sh.scene.timeline = TL.Sequential(sh.tag(P.AnimationGroup(sh.tag(P.FadeIn(x), "fade"), W(2)), "g"), W())
    return sh


# Where the read answers Unknown on the solved route, and why (the page's item 5); every other shape equals its run.
FRAME_COUNT = "the release draws 1 frames for a play of {} s and the solve gives it 0"
ZERO = "runs for no time, whose clock no recorded run admits"
UNKNOWN = {
    "subframe-alone": {"x": FRAME_COUNT.format(0.05)},
    "v5-brief-ii": {"x": FRAME_COUNT.format(0.01)},
    # outside the admission (C3's ruling on read a17c742f): the release's runs stay in the record beside them
    "squish-early-finish": {"x": "a rate function other than linear, which no recorded run admits"},
    "zero-member-beside": {"x": ZERO, "y": ZERO},
    "zero-member-succession": {"x": "a member that " + ZERO, "y": "a member that " + ZERO},
    "read-2a-fadeout-unsuspended": {"x": "FadeOut with introducer, remover, suspend_mobject_updating = (False, True, "
                                         "False), which no recorded run admits"},
    "read-3-rotate-beside": {"y": "Rotate's phases are not admitted"},
    "read-4-replacement": {"x": "ReplacementTransform's phases are not admitted",
                           "y": "ReplacementTransform's phases are not admitted"},
    "read-4-matching-shapes": {"x": "TransformMatchingShapes's phases are not admitted",
                               "y": "TransformMatchingShapes's phases are not admitted"},
    "read-4-fade-transform": {"x": "FadeTransform's phases are not admitted",
                              "y": "FadeTransform's phases are not admitted"},
    "read-5-changespeed-fadein": {"x": "ChangeSpeed is played through a stand-in (a wrapper)"},
    "read-5-changespeed-fadein-unsuspended": {"x": "ChangeSpeed is played through a stand-in (a wrapper)"},
    "read-6-zero-duration-group": {"x": "a rate function other than linear"},
}
# Where a part of `release_calls` is Unknown though the flag is answered, and why: the scene-list model stops, or
# places an edge inside the release's play (the page's item 5's presence stop; read a17c742f, finding 2), or an
# `.animate` begins on a suspended object, whose construction-time target the run does not model (finding 1).
STOPS, INSIDE = "the scene-list model stops", "inside its release play"
NOT_TOP = "is not a play's own member, the only place recorded runs pin an .animate's copies"
CALLS_UNKNOWN: dict = {
    "r8b": {("x", "original"): STOPS},
    "v5-brief": {("x", "original"): STOPS, ("y", "original"): STOPS},
    "v5-overlap-brief": {("x", "original"): STOPS},
    "read-2b-fadeout-in-branch": {("x", "original"): INSIDE},
    "lagged-animate": {("x", "copies"): NOT_TOP, ("y", "copies"): NOT_TOP},
    "animate-after-holder": {("x", "copies"): NOT_TOP},
}
# A play the solve gives fewer frames than the release draws moves every later frame: the read answers in solved
# frames, so the release's later spans are its frames less the plays' differences.
SHIFT = {"v5-brief-ii": -1}


def expected(name: str) -> dict:
    return {k: v for k, v in RECORD[name]["spans"].items() if k not in ("P",)}  # a VGroup has no node to ask


# What each shape pins: R1-R6 are the suspension runs ledger's facts (`2026-12-12-p1-c3-v3-suspension-runs/`), the
# rest the release-spans page's acceptance (the release's facts, the architectural read's runs, V5's head-1 shapes).
FACTS = {
    "R1 families": ["r1a", "r1b", "r6a", "r6b"],
    "R2 a span is [begin frame, resume frame)": ["r2s", "subframe-alone", "trunk-hole"],
    "R3 every member of a play finishes at the play's end": ["r5", "r5b", "subframe-beside-wait"],
    "R4 a group begins every member at its begin and finishes them at its finish": ["r2l", "r4", "r4b", "r7"],
    "R5 a Succession begins each member at the hand-off and finishes it at its end": ["r3", "r3b"],
    "R6 one frame, two branches, in the listed order": ["r8a", "r8b"],
    "pins are Wait-led branches (the page's item 4)": ["r9a", "r9b", "v5-pinned-dropped"],
    "group construction: group=, else the non-introducing members' mobjects": [
        "nested-implicit", "nested-explicit", "nested-outer-group", "fadein-group", "nested-succession-group"],
    "eager begins": ["succession-early-begin", "lagged-animate"],
    "an .animate's copies only as a play's own member": ["animate-after-holder"],
    "a Succession's hand-off at frame times": ["succession-wait-.9", "succession-rt-1.9", "succession-lagged",
                                                "squish-early-finish"],
    "a begin before its own finish, where its window holds no frame": ["zero-member-beside",
                                                                       "zero-member-succession"],
    "live copies beside a holder, both orders": ["live-first", "live-second", "v5-live"],
    "V5's head-1 shapes": ["v5-brief", "v5-brief-ii", "v5-brief-1f", "v5-handoff", "v5-overlap-brief",
                           "v5-beside-succession"],
    "read a17c742f's scenes": ["read-2a-fadeout-unsuspended", "read-2b-fadeout-in-branch", "read-3-rotate-beside",
                               "read-4-replacement", "read-4-matching-shapes", "read-4-fade-transform",
                               "read-5-changespeed-fadein", "read-5-changespeed-fadein-unsuspended",
                               "read-6-zero-duration-group"],
}
CASES = [pytest.param(name, id=f"{fact}: {name}") for fact, names in FACTS.items() for name in names]


def test_every_shape_pins_a_fact() -> None:
    named = [n for names in FACTS.values() for n in names]
    assert sorted(named) == sorted(SHAPES), set(SHAPES) ^ set(named)


@pytest.mark.parametrize("name", CASES)
def test_release_spans_are_the_release_runs(monkeypatch, needs_solver, name) -> None:
    got = spans_of(monkeypatch, SHAPES[name]())
    want = expected(name)
    for k, why in UNKNOWN.get(name, {}).items():
        assert isinstance(got[k], RUN.Unknown) and why in got[k].reason, got[k]
        del got[k], want[k]
    d = SHIFT.get(name, 0)
    assert got == {k: [[s + d, e + d, o, c] for s, e, o, c in v] for k, v in want.items()}


def test_every_shape_has_its_release_run() -> None:
    assert set(SHAPES) <= set(RECORD), set(SHAPES) - set(RECORD)


@pytest.mark.parametrize("name", CASES)
def test_on_the_windows_route_each_answer_is_the_release_run_or_unknown_why(monkeypatch, windows_route, name) -> None:
    """With no solver the times are the frames the tree proves (`Compiler.solved_frame`'s windows route): an answer
    is the release's, or `Unknown` naming the point the tree does not prove."""
    got = spans_of(monkeypatch, SHAPES[name]())
    want = expected(name)
    d = SHIFT.get(name, 0)
    for k, v in got.items():
        if isinstance(v, RUN.Unknown):
            assert "on the windows route the tree proves no single frame" in v.reason or \
                UNKNOWN.get(name, {}).get(k, "-") in v.reason, v
        else:
            assert v == [[s + d, e + d, o, c] for s, e, o, c in want[k]]


# -- the effective calls (the page's item 3) ----------------------------------------------------------------------
def test_an_introducer_in_a_group_has_its_copies_called_to_its_own_end_and_its_object_held_to_the_groups(
        monkeypatch, needs_solver) -> None:
    """V5's silent wrong frame from the grid ("4 an introducer member with no group= d=2 | step"):
    `AnimationGroup(FadeIn(x), Wait(2))` suspends x from its begin to the group's finish at frame 20, while the
    group calls FadeIn's copies only on frames 1 to 11 (its masks: none begun before the first interpolate, FadeIn
    finished from 1.1 s), so a step write moves x through 1.1 and holds it there to frame 20. The release's row:
    copies called on 1-11, x on 20-29, dt 0 on 20 (the play's first frame)."""
    x = P.Dot()
    s = TL.Scene(fps=10)
    fade = P.FadeIn(x)
    s.timeline = TL.Sequential(P.AnimationGroup(fade, P.Wait(2)), P.Wait(1))
    spans, calls = asked(monkeypatch, s, lambda c: (c.release_spans(x.node), c.release_calls(x)))
    assert spans == [(0, 20, fade, fade)]
    assert calls.copies == [(1, 12)]
    assert calls.original == [(20, 30)]
    assert {0, 20} <= calls.firsts


def test_a_remover_takes_its_object_off_the_list_at_its_plays_end(monkeypatch, needs_solver) -> None:
    """`FadeOut(x)` (the grid's exemption golden): its copies are called on every frame of its play, the first
    included; x is held to its end, and after the clean-up it is off the scene's list, so never called again."""
    x = P.Dot()
    s = TL.Scene(fps=10)
    s.add(x)
    s.timeline = TL.Sequential(P.FadeOut(x, run_time=1.5), P.Wait(1))
    spans, calls = asked(monkeypatch, s, lambda c: (c.release_spans(x.node), c.release_calls(x)))
    assert [(a, b) for a, b, *_ in spans] == [(0, 15)]
    assert calls.copies == [(0, 15)]
    assert calls.original == []


# -- the solve read (the page's item 6) ----------------------------------------------------------------------------
def _counting(monkeypatch) -> list:
    calls: list = []
    real = solve.solved_frames
    monkeypatch.setattr(solve, "solved_frames", lambda w: calls.append(w) or real(w))
    return calls


def _plain():
    x = P.Dot()
    s = TL.Scene(fps=10)
    s.add(x)
    s.timeline = TL.Sequential(H(x, 1), P.Wait(1))
    return s, x


def test_a_compile_that_asks_nothing_reads_no_solve(monkeypatch, needs_solver) -> None:
    calls = _counting(monkeypatch)
    s, _ = _plain()
    s.to_wire()
    assert calls == []


def test_the_first_ask_reads_the_solve_through_step_3s_entry_and_the_end_check_holds_it(monkeypatch,
                                                                                       needs_solver) -> None:
    """Where step 3 read no solve (nothing to order), the run reads it once through the same entry (B9), and the end
    check solves the table again and compares (B3): two reads, however often the read is asked."""
    calls = _counting(monkeypatch)
    s, x = _plain()
    got = asked(monkeypatch, s, lambda c: [c.release_spans(x.node), c.release_spans(x.node), c.release_calls(x)])
    assert [(a, b) for a, b, *_ in got[0]] == [(0, 10)] and got[0] == got[1]
    assert len(calls) == 2


def test_where_step_3_read_the_solve_the_ask_reads_no_other(monkeypatch, needs_solver) -> None:
    def scene():
        x = P.Dot()
        s = TL.Scene(fps=10)
        s.add(x)
        s.timeline = TL.Sequential(TL.Parallel(H(x, 1).at(1), H(x, 1).at(3)), P.Wait(.5))
        return s, x

    calls = _counting(monkeypatch)
    scene()[0].to_wire()
    plain = len(calls)
    del calls[:]
    s, x = scene()
    asked(monkeypatch, s, lambda c: c.release_spans(x.node))
    assert plain >= 1 and len(calls) == plain


def test_under_manims_frame_clock_the_read_is_unknown_and_reads_no_solve(monkeypatch, needs_solver) -> None:
    calls = _counting(monkeypatch)
    x = P.Dot()
    s = TL.Scene(fps=10, frame_clock="manim")
    s.add(x)
    s.timeline = TL.Sequential(H(x, 1), P.Wait(1))
    got = asked(monkeypatch, s, lambda c: (c.release_spans(x.node), c.release_calls(x)))
    assert isinstance(got[0], RUN.Unknown) and "frame clock" in got[0].reason
    assert isinstance(got[1].original, RUN.Unknown)
    assert calls == []


def test_the_run_is_made_once_per_compile(monkeypatch, needs_solver) -> None:
    made: list = []
    real = RUN.run
    monkeypatch.setattr(RUN, "run", lambda c: made.append(c) or real(c))
    s, x = _plain()
    asked(monkeypatch, s, lambda c: [c.release_spans(x.node) for _ in range(3)] + [c.release_calls(x)])
    assert len(made) == 1


# -- release_parity: the compile's spans against the release's, from the same run ----------------------------------
@pytest.mark.parametrize("name, verdict, end, closer", [
    ("r5", "proved", 20, "a"),  # both holders end with the play
    ("r3b", "proved", 15, "h"),  # a Succession's last member finishes at its end
    ("r3", "differs", 15, "h"),  # held to 20 by the compile's rule, resumed at 15 by the hand-off's finish
    ("v5-beside-succession", "differs", 10, "ind"),  # V5's breaking shape: the Succession's member resumes x at 10
    ("succession-wait-.9", "differs", 11, "h"),  # the hand-off on the frame clock, not at the member's end
])
def test_release_parity_names_the_releases_closer_and_end(monkeypatch, needs_solver, name, verdict, end,
                                                          closer) -> None:
    sh = SHAPES[name]()
    x = sh.tracked["x"]
    (got,) = asked(monkeypatch, sh.scene, lambda c: c.release_parity(x.node))
    assert (got.verdict, got.release_end, got.closer) == (verdict, end, played(sh.tags[closer]))


def test_release_parity_is_unknown_with_the_runs_reason(monkeypatch, needs_solver) -> None:
    sh = SHAPES["subframe-alone"]()
    x = sh.tracked["x"]
    (got,) = asked(monkeypatch, sh.scene, lambda c: c.release_parity(x.node))
    assert got.verdict == "unknown" and "the release draws 1 frames" in got.why


@pytest.mark.parametrize("suspends", [True, False])
def test_a_class_no_run_admits_makes_its_objects_answer_unknown(monkeypatch, needs_solver, suspends) -> None:
    """AD18 B7: no recorded run pins `Rotate`'s phases, so the read does not guess them, whether or not its begin
    suspends its object (a starting copy is made either way). The play is not run, so every object it reaches is
    `Unknown` with that reason over the whole scene (a class the run does not know may edit what other members
    hold); an object the play does not reach keeps its answer."""
    x, y = P.Dot(), P.Dot([-2, -1, 0])
    s = TL.Scene(fps=10)
    s.add(x, y)
    s.timeline = TL.Sequential(TL.Parallel(P.Rotate(x, 1.0, suspend_mobject_updating=suspends), H(y, 1)), H(y, 1),
                               P.Wait(1))
    z = P.Dot()
    s.add(z)
    got = asked(monkeypatch, s, lambda c: [c.release_spans(n.node) for n in (x, y, z)])
    assert all(isinstance(v, RUN.Unknown) and "Rotate's phases are not admitted" in v.reason for v in got[:2])
    assert got[2] == []


def test_a_succession_that_suspends_nothing_gives_its_group_to_the_group_holding_it(monkeypatch, needs_solver) -> None:
    """V3's unsequenced case: `AnimationGroup(Succession(Wait(1), group=d))` suspends d from frame 5 to 15, by the
    outer group, whose group holds the Succession's `group=` although the Succession suspends nothing itself. The
    release calls d's updater with dt on 1-4 and 16-19 (V3's run): the update pass on 0-4 and 15-19, each play's
    first frame (0, 5, 15) at dt 0."""
    sh = SHAPES["nested-succession-group"]()
    d = sh.tracked["d"]
    spans, calls = asked(monkeypatch, sh.scene, lambda c: (c.release_spans(d.node), c.release_calls(d)))
    assert spans == [(5, 15, played(sh.tags["outer"]), played(sh.tags["outer"]))]
    assert calls.original == [(0, 5), (15, 20)] and {0, 5, 15} <= calls.firsts
    stepped = {f for a, b in calls.original for f in range(a, b)} - calls.firsts
    assert sorted(stepped) == [1, 2, 3, 4, 16, 17, 18, 19]


def test_transform_matching_shapes_is_not_a_single_animation_to_the_run(monkeypatch, needs_solver) -> None:
    """The release plays `TransformMatchingShapes` as an `AnimationGroup` of its matched parts and the SDK as one
    animation: no record pins its phases (AD18 B7), so the run does not take it as a leaf; its objects are
    `Unknown`."""
    a, b = P.Square(), P.Circle()
    s = TL.Scene(fps=10)
    s.add(a)
    s.timeline = TL.Sequential(P.TransformMatchingShapes(a, b), P.Wait(1))
    got = asked(monkeypatch, s, lambda c: c.release_spans(a.node))
    assert isinstance(got, RUN.Unknown) and "TransformMatchingShapes's phases are not admitted" in got.reason


@pytest.mark.parametrize("name", CASES)
def test_release_calls_are_the_release_runs(monkeypatch, needs_solver, name) -> None:
    """The release's calls of each tracked object's updater, recorded per frame (the scene's update pass on the
    object, with dt or at dt 0, and calls on copies): `release_calls` gives exactly those frames, the dt-0 ones as its
    `firsts`; or the object's `Unknown` with the shape's reason. The read's frames are solved frames (`SHIFT`)."""
    sh = SHAPES[name]()
    got = asked(monkeypatch, sh.scene, lambda c: {k: c.release_calls(h) for k, h in sh.tracked.items()})
    rec, d = RECORD[name]["calls"], SHIFT.get(name, 0)

    def frames(v) -> set:
        return {f for a, b in v for f in range(a, b)}

    def moved(fs) -> set:
        return {f + d for f in fs if f + d >= 0}

    for k, calls in got.items():
        why = UNKNOWN.get(name, {}).get(k)
        if why is not None:
            assert isinstance(calls.original, RUN.Unknown) and why in calls.original.reason, calls.original
            assert isinstance(calls.copies, RUN.Unknown) and why in calls.copies.reason, calls.copies
            continue
        unknown = CALLS_UNKNOWN.get(name, {})
        for part in ("copies", "original"):
            v = getattr(calls, part)
            if (k, part) in unknown:
                assert isinstance(v, RUN.Unknown) and unknown[(k, part)] in v.reason, (k, part, v)
            else:
                assert not isinstance(v, RUN.Unknown), (k, part, v)
        if not isinstance(calls.copies, RUN.Unknown):
            assert frames(calls.copies) == moved(rec[k]["copies"]), (k, calls.copies)
        if not isinstance(calls.original, RUN.Unknown):
            original = moved(rec[k]["pass"]) | moved(rec[k]["zero"])
            assert frames(calls.original) == original, (k, calls.original)
            assert original & set(calls.firsts) == moved(rec[k]["zero"]), (k, sorted(calls.firsts))


# -- the admission: fail closed by construction (C3's ruling on read a17c742f) --------------------------------------
class Novel(TL.Animation):
    """An animation class the read has never heard of, acting on its subject and holding a second object it might
    touch (`other`), as a morph holds its target."""

    def __init__(self, mobject, other=None, run_time=1.0):
        super().__init__(mobject, run_time=run_time)
        self.other = other


def _novel_scenes():
    """(placement, scene, the objects its reach holds, an object outside it)."""
    out = []

    def scene(build, alone=False):
        x, y, z, far = P.Dot(), P.Dot([-2, -1, 0]), P.Dot([1, 1, 0]), P.Dot([0, -2, 0])
        s = TL.Scene(fps=10)
        s.add(x, y, far)
        s.timeline = TL.Sequential(build(x, y, z), W(1), H(far, 1), W(.5))
        return s, ((x, z) if alone else (x, y, z)), far

    out.append(("a root play", *scene(lambda x, y, z: Novel(x, z), alone=True)))
    out.append(("a group member", *scene(lambda x, y, z: P.AnimationGroup(Novel(x, z), P.Indicate(y)))))
    out.append(("a Succession member", *scene(lambda x, y, z: P.Succession(P.Indicate(y), Novel(x, z)))))
    out.append(("a play's member", *scene(lambda x, y, z: TL.Parallel(Novel(x, z), P.Indicate(y)))))
    out.append(("a branch of a play", *scene(lambda x, y, z: TL.Parallel(TL.Sequential(W(.5), Novel(x, z)),
                                                                         P.Indicate(y)))))
    out.append(("held by a wrapper", *scene(lambda x, y, z: TL.Parallel(P.ChangeSpeed(Novel(x, z), {0: 1, 1: 1}),
                                                                        P.Indicate(y)))))
    out.append(("a wrapper of an admitted class", *scene(lambda x, y, z: TL.Parallel(
        P.ChangeSpeed(P.Indicate(x), {0: 1, 1: 1}), P.Indicate(y), Novel(z, None)))))
    out.append(("a morph's target", *scene(lambda x, y, z: TL.Parallel(P.ReplacementTransform(x, z), P.Indicate(y)))))
    return out


@pytest.mark.parametrize("placement", [p[0] for p in _novel_scenes()])
def test_an_unknown_class_is_unknown_for_everything_in_its_reach(monkeypatch, needs_solver, placement) -> None:
    """In every position the admission distinguishes, a class it does not name (or a wrapper, or a named class's
    morph cousin) gives `Unknown` for every object its play reaches, its second operand included, and no concrete
    call anywhere in that reach; an object outside it, on later plays, keeps a concrete answer."""
    _, s, reach, far = next(p for p in _novel_scenes() if p[0] == placement)

    def ask(c):
        return [(c.release_spans(h.node), c.release_calls(h)) for h in (*reach, far)]

    got = asked(monkeypatch, s, ask)
    for spans, calls in got[:-1]:
        assert isinstance(spans, RUN.Unknown), spans
        assert isinstance(calls.original, RUN.Unknown) and isinstance(calls.copies, RUN.Unknown), calls
    spans, calls = got[-1]
    assert not isinstance(spans, RUN.Unknown) and len(spans) == 1, spans
    assert not isinstance(calls.copies, RUN.Unknown)


def test_a_time_varying_group_rate_is_unknown_not_a_compile_abort(monkeypatch, needs_solver) -> None:
    """Read a17c742f, finding 7: a group rate that reads time has no concrete value at a frame; the read answers
    `Unknown` for the group's objects and the compile goes on."""
    from palladion import expr as X

    x = P.Dot()
    s = TL.Scene(fps=10)
    s.add(x)
    s.timeline = TL.Sequential(P.AnimationGroup(W(1), group=x, rate_func=lambda p: X.time()), W(1))
    spans, calls = asked(monkeypatch, s, lambda c: (c.release_spans(x.node), c.release_calls(x)))
    assert isinstance(spans, RUN.Unknown) and "rate function other than linear" in spans.reason
    assert isinstance(calls.original, RUN.Unknown) and isinstance(calls.copies, RUN.Unknown)


def test_the_probe_is_restored_when_the_compile_refuses(monkeypatch) -> None:
    """Read a17c742f, finding 9: `asked` leaves `_emit_updaters` as it found it however the compile ends."""
    real = Mobject.__dict__["_emit_updaters"]
    s = TL.Scene(fps=10)
    x = P.Dot()
    s.add(x)
    s.timeline = TL.Sequential(P.Wait(1, frozen_frame=True), P.Wait(1))
    with pytest.raises(ValueError, match="frozen_frame"):
        asked(monkeypatch, s, lambda c: c.release_spans(x.node))
    assert Mobject.__dict__["_emit_updaters"] is real


def test_admission_entries_are_exact_classes_that_exist() -> None:
    """Every entry of the admission names a class the SDK has, by its exact module and name, so a subclass or a
    renamed class is not admitted by accident; every leaf entry other than Wait states its flags."""
    import importlib

    for path, (role, backing) in RUN.ADMISSION.items():
        mod, _, name = path.rpartition(".")
        assert getattr(importlib.import_module(mod), name).__qualname__ == name, path
        assert role in ("leaf", "group", "structure") and backing
        if role == "leaf" and name != "Wait":
            assert path in RUN.LEAF_FLAGS, path


def test_c3s_counter_scene_to_the_animate_fence_cannot_be_written_and_its_nearest_form_is_unknown() -> None:
    """C3's counter-scene (`animate-target-hand-suspended` in the record): x suspended by hand, then
    `Succession(Rotate(x), x.animate.shift(RIGHT))`, so the `.animate`'s target is copied frozen and the starting copy
    live. The SDK has no hand suspension, so the scene cannot be written here; the fence does not rest on that: an
    `.animate` that is not a play's own member has its copies Unknown (`animate-after-holder`, held to its run in
    `test_release_calls_are_the_release_runs`)."""
    rec = RECORD["animate-target-hand-suspended"]
    assert rec["flags"]["x"] == "s" * 20 + "." * 10 and rec["spans"]["x"][0][2] is None  # the hand opens it
    assert not hasattr(P.Dot(), "suspend_updating")
