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
            if h.node is None:  # a group has no node to ask
                continue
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
    # read afeee00fb1e391826's scenes (C3's consequence rule, 2026-12-13), each outside the forms
    "read-c5-rotate-vgroup": lambda: _vgroup(lambda g: P.Rotate(g)),
    "read-c5-indicate-vgroup": lambda: _vgroup(lambda g: P.Indicate(g)),
    "read-c6-nested-parallel": lambda: _sh(xy(), lambda s, x, y: S(s.tag(P.FadeOut(x), "out"), Pa(Pa(
        s.tag(P.Indicate(x), "ind"), W(1)), W(1)), W(1))),
    "read-c7-pinned-root": lambda: _pinned_root(),
    "read-c8-pinned-first": lambda: _sh(xy(), lambda s, x, y: S(s.tag(P.Indicate(y), "ind").at(1), W(1))),
    "read-c8-pinned-after-wait": lambda: _sh(xy(), lambda s, x, y: S(W(1), s.tag(P.Indicate(y), "ind").at(2), W(1))),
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


def _vgroup(anim):
    a, b = P.Dot(), P.Dot(P.LEFT)
    g = P.VGroup(a, b)
    sh = Shape({"g": g, "a": a, "b": b}, add=[g])
    sh.scene.timeline = TL.Sequential(sh.tag(anim(g), "rot" if "Rotate" in repr(anim) else "ind"), W())
    return sh


def _pinned_root():
    x, y = P.Dot(), P.Dot([-2, -1, 0])
    sh = Shape({"x": x, "y": y}, add=[y])
    sh.scene.timeline = sh.tag(P.FadeIn(x), "fade").at(1)
    return sh


def _mv(s, y):
    return s.tag(y.animate(run_time=2).shift(P.RIGHT), "move")


def _fadein():
    x = P.Dot()
    sh = Shape({"x": x}, add=[])
    sh.scene.timeline = TL.Sequential(sh.tag(P.AnimationGroup(sh.tag(P.FadeIn(x), "fade"), W(2)), "g"), W())
    return sh


# The forms (the page's item 5; C3's consequence rule on read a17c742f): the tracked objects each shape's read answers
# concretely, every other answer `Unknown`. A shape whose every play is a form `FORMS` holds is answered for the
# objects standing where an equal grid case had x; the rest are outside the forms, for every object (`WHY` names the
# reason where the shape exists to show it; elsewhere it is a form no golden exercises with equal rows).
ANSWERED = {
    "r1a": {"c1"}, "r1b": {"c1", "c2"}, "live-second": {"x"}, "fadein-group": {"x"}, "succession-wait-.9": {"x"},
    "succession-rt-1.9": {"x"}, "v5-brief": {"x"}, "v5-live": {"x"}, "v5-beside-succession": {"x"},
    "read-c5-indicate-vgroup": {"a"},
}
OUTSIDE, PLACE, FRAMES = "the scene is outside the forms", "where no golden case equal to the release", \
    "the release draws"
WHY = {
    "r1a": {"c2": PLACE + " has its tracked object"},
    "r9a": "is pinned (.at or .until)", "r9b": "is pinned (.at or .until)", "v5-pinned-dropped": "is pinned",
    "trunk-hole": "is pinned", "subframe-alone": FRAMES + " 1 frames for a play of 0.05 s",
    "v5-brief-ii": FRAMES + " 1 frames for a play of 0.01 s", "squish-early-finish": "rate squish_rate_func",
    "zero-member-beside": "runs for no time", "zero-member-succession": "runs for no time",
    "read-2a-fadeout-unsuspended": "FadeOut(a+ | r)", "read-3-rotate-beside": "Rotate at",
    "read-4-replacement": "ReplacementTransform at", "read-4-matching-shapes": "TransformMatchingShapes at",
    "read-4-fade-transform": "FadeTransform at", "read-5-changespeed-fadein": "ChangeSpeed at",
    "read-5-changespeed-fadein-unsuspended": "is a wrapper", "read-6-zero-duration-group": "runs for no time",
    "v5-brief": {"y": PLACE}, "v5-live": {"y": PLACE}, "read-c5-indicate-vgroup": {"b": PLACE},
    "read-c5-rotate-vgroup": "Rotate at", "read-c6-nested-parallel": "play 2 (Parallel at",
    "read-c7-pinned-root": "FadeIn at", "read-c8-pinned-first": "is pinned", "read-c8-pinned-after-wait": "is pinned",
    "animate-after-holder": "is Succession(group -, run_time own, lag_ratio 1.0, linear)[AnimationGroup(group a+",
}
# Where a part of `release_calls` is Unknown though the flag is answered: the scene-list model stops, or places an
# edge inside the release's play (the page's item 5's presence stop; read a17c742f, finding 2).
STOPS = "the scene-list model stops"
CALLS_UNKNOWN: dict = {"v5-brief": {("x", "original"): STOPS}}
# A play the solve gives fewer frames than the release draws moves every later frame: the read answers in solved
# frames, so the release's later spans are its frames less the plays' differences.
SHIFT: dict = {}


def why(name: str, k: str) -> str:
    w = WHY.get(name, OUTSIDE)
    if isinstance(w, dict):
        return w.get(k, OUTSIDE)
    return w


def expected(name: str) -> dict:
    return {k: v for k, v in RECORD[name]["spans"].items() if k not in ("P", "g")}  # a VGroup has no node to ask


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
    "an .animate's copies only in a form the grid holds equal": ["animate-after-holder"],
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
    "read afeee00fb1e391826's scenes": ["read-c5-rotate-vgroup", "read-c5-indicate-vgroup", "read-c6-nested-parallel",
                                        "read-c7-pinned-root", "read-c8-pinned-first", "read-c8-pinned-after-wait"],
}
CASES = [pytest.param(name, id=f"{fact}: {name}") for fact, names in FACTS.items() for name in names]


def test_every_shape_pins_a_fact() -> None:
    named = [n for names in FACTS.values() for n in names]
    assert sorted(named) == sorted(SHAPES), set(SHAPES) ^ set(named)


def test_every_shape_answered_is_a_shape_with_a_record() -> None:
    assert set(ANSWERED) | set(WHY) <= set(SHAPES), (set(ANSWERED) | set(WHY)) - set(SHAPES)


@pytest.mark.parametrize("name", CASES)
def test_release_spans_are_the_release_runs(monkeypatch, needs_solver, name) -> None:
    """Each tracked object the forms admit has the release's spans; every other is `Unknown`, with its reason."""
    got = spans_of(monkeypatch, SHAPES[name]())
    want = expected(name)
    d = SHIFT.get(name, 0)
    assert set(got) == set(want)
    for k, v in got.items():
        if k in ANSWERED.get(name, ()):
            assert v == [[s + d, e + d, o, c] for s, e, o, c in want[k]], (k, v)
        else:
            assert isinstance(v, RUN.Unknown) and why(name, k) in v.reason, (k, v)


def test_every_shape_has_its_release_run() -> None:
    assert set(SHAPES) <= set(RECORD), set(SHAPES) - set(RECORD)


@pytest.mark.parametrize("name", CASES)
def test_on_the_windows_route_each_answer_is_the_release_run_or_unknown_why(monkeypatch, windows_route, name) -> None:
    """With no solver the times are the frames the tree proves (`Compiler.solved_frame`'s windows route): an answer
    is the release's, for an object the forms admit, or `Unknown` naming why."""
    got = spans_of(monkeypatch, SHAPES[name]())
    want = expected(name)
    d = SHIFT.get(name, 0)
    for k, v in got.items():
        if isinstance(v, RUN.Unknown):
            assert "on the windows route the tree proves no single frame" in v.reason or why(name, k) in v.reason, v
        else:
            assert k in ANSWERED.get(name, ()), (k, v)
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
    check asks for the solve of the table again (B3), which stands as it was solved: one read, however often the read
    is asked (test_kept_answers.py has a table that changed)."""
    calls = _counting(monkeypatch)
    s, x = _plain()
    got = asked(monkeypatch, s, lambda c: [c.release_spans(x.node), c.release_spans(x.node), c.release_calls(x)])
    assert [(a, b) for a, b, *_ in got[0]] == [(0, 10)] and got[0] == got[1]
    assert len(calls) == 1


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
    ("v5-beside-succession", "differs", 10, "ind"),  # V5's breaking shape: the Succession's member resumes x at 10
    ("succession-wait-.9", "differs", 11, "h"),  # the hand-off on the frame clock, not at the member's end
])
def test_release_parity_names_the_releases_closer_and_end(monkeypatch, needs_solver, name, verdict, end,
                                                          closer) -> None:
    sh = SHAPES[name]()
    x = sh.tracked["x"]
    (got,) = asked(monkeypatch, sh.scene, lambda c: c.release_parity(x.node))
    assert (got.verdict, got.release_end, got.closer) == (verdict, end, played(sh.tags[closer]))


def test_release_parity_proves_a_holder_alone(monkeypatch, needs_solver) -> None:
    s, x = _plain()
    holder = s.timeline.items[0]
    (got,) = asked(monkeypatch, s, lambda c: c.release_parity(x.node))
    assert (got.verdict, got.release_end, got.closer) == ("proved", 10, holder)


def test_release_parity_is_unknown_with_the_runs_reason(monkeypatch, needs_solver) -> None:
    sh = _sh(x1(), lambda s, x: S(s.H(x, .14), W()))
    x = sh.tracked["x"]
    (got,) = asked(monkeypatch, sh.scene, lambda c: c.release_parity(x.node))
    assert got.verdict == "unknown" and "the release draws 2 frames" in got.why


@pytest.mark.parametrize("name", CASES)
def test_release_calls_are_the_release_runs(monkeypatch, needs_solver, name) -> None:
    """The release's calls of each tracked object's updater, recorded per frame (the scene's update pass on the
    object, with dt or at dt 0, and calls on copies): for an object the forms admit, `release_calls` gives exactly
    those frames, the dt-0 ones as its `firsts`, or a part's `Unknown` where `CALLS_UNKNOWN` names it; every other
    object's calls are `Unknown` with the shape's reason, and a group's (no node of its own) are `Unknown`."""
    sh = SHAPES[name]()
    got = asked(monkeypatch, sh.scene, lambda c: {k: c.release_calls(h) for k, h in sh.tracked.items()})
    rec, d = RECORD[name]["calls"], SHIFT.get(name, 0)

    def frames(v) -> set:
        return {f for a, b in v for f in range(a, b)}

    def moved(fs) -> set:
        return {f + d for f in fs if f + d >= 0}

    for k, calls in got.items():
        if sh.tracked[k].node is None:
            for v in (calls.original, calls.copies):
                assert isinstance(v, RUN.Unknown) and "has no node of its own" in v.reason, (k, v)
            continue
        if k not in ANSWERED.get(name, ()):
            for v in (calls.original, calls.copies):
                assert isinstance(v, RUN.Unknown) and why(name, k) in v.reason, (k, v)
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


# -- outside the forms: Unknown for every object (C3's consequence rule on read afeee00fb1e391826) --------------------
def _answers(monkeypatch, s, handles) -> list:
    return asked(monkeypatch, s, lambda c: [(c.release_spans(h.node), c.release_calls(h)) for h in handles])


def _all_unknown(got, reason: str) -> None:
    for spans, calls in got:
        for v in (spans, calls.original, calls.copies):
            assert isinstance(v, RUN.Unknown) and OUTSIDE in v.reason and reason in v.reason, v


def _concrete(got) -> None:
    for spans, calls in got:
        for v in (spans, calls.original, calls.copies):
            assert not isinstance(v, RUN.Unknown), v


def _xy_scene(*plays):
    x, y = P.Dot(), P.Dot([-2, -1, 0])
    s = TL.Scene(fps=10)
    s.add(x, y)
    s.timeline = TL.Sequential(*(p(x, y) for p in plays), W(1))
    return s, x, y


def _speed(a):
    return P.ChangeSpeed(a, {0: 1, 1: 1})


@pytest.mark.parametrize("where", ["a root child", "a member"])
def test_a_wrapper_alone_puts_a_play_the_forms_hold_outside_them(monkeypatch, needs_solver, where) -> None:
    """C3's I1: the same play with and without a wrapper, whose unwrapped form the grid holds equal (`H bare d=1`;
    `AnimationGroup(H)`): without it the scene is answered, with it every object is `Unknown`, the reason naming the
    wrapper; the wrapper is refused as authored, before any stand-in is played (finding C1)."""
    def play(wrap):
        if where == "a root child":
            return lambda x, y: wrap(H(x, 1))
        return lambda x, y: P.AnimationGroup(wrap(H(x, 1)))

    s, x, y = _xy_scene(play(lambda a: a))
    _concrete(_answers(monkeypatch, s, [x]))
    s, x, y = _xy_scene(play(_speed))
    _all_unknown(_answers(monkeypatch, s, [x, y]), "ChangeSpeed at")
    assert "is a wrapper" in asked(monkeypatch, s, lambda c: c.release_spans(x.node)).reason


def test_c1_a_wrapper_filling_a_play_is_refused_as_authored(monkeypatch, needs_solver) -> None:
    x = P.Dot()
    s = TL.Scene(fps=10)
    s.timeline = TL.Sequential(_speed(P.FadeIn(x)), W(1))
    _all_unknown(_answers(monkeypatch, s, [x]), "ChangeSpeed at")


class MyParallel(TL.Parallel):
    pass


class MySequential(TL.Sequential):
    pass


@pytest.mark.parametrize("case", ["a Parallel subclass as a play", "a Sequential subclass as the root",
                                  "a Sequential subclass inside the root", "a Sequential inside the root"])
def test_c2_structure_classes_go_through_the_forms(monkeypatch, needs_solver, case) -> None:
    """Finding C2: a structure class is matched by the class itself, as the leaves are; the root is not flattened,
    so a nested Sequential (a subclass or not) is a play no golden exercises. The plain Parallel play beside it is
    answered (`H bare d=1 + L bare d=1`)."""
    x, y = P.Dot(), P.Dot([-2, -1, 0])
    s = TL.Scene(fps=10)
    s.add(x, y)
    if case == "a Parallel subclass as a play":
        s.timeline = TL.Sequential(TL.Parallel(H(x, 1), P.Indicate(x, run_time=1)), W(1))
        _concrete(_answers(monkeypatch, s, [x]))
        s.timeline = TL.Sequential(MyParallel(H(x, 1), P.Indicate(x, run_time=1)), W(1))
        reason = "MyParallel at"
    elif case == "a Sequential subclass as the root":
        s.timeline = MySequential(H(x, 1), W(1))
        reason = "the timeline's root is MySequential"
    elif case == "a Sequential subclass inside the root":
        s.timeline = TL.Sequential(MySequential(H(x, 1)), W(1))
        reason = "MySequential at"
    else:
        s.timeline = TL.Sequential(TL.Sequential(H(x, 1)), W(1))
        reason = "is Sequential[AnimationGroup("
    _all_unknown(_answers(monkeypatch, s, [x, y]), reason)


def test_c3_a_class_is_matched_by_identity_not_by_name(monkeypatch, needs_solver) -> None:
    """Finding C3: a class built under Indicate's own module and name is not Indicate; the scene with the real
    Indicate (the exemption golden's `Indicate top-level 1.5 s`) is answered."""
    from palladion.timeline.run import _kinds

    alias = type("Indicate", (P.Indicate,), {"__module__": P.Indicate.__module__})
    assert P.Indicate in _kinds() and alias not in _kinds()
    s, x, y = _xy_scene(lambda x, y: P.Indicate(x, run_time=1.5))
    _concrete(_answers(monkeypatch, s, [x]))
    s, x, y = _xy_scene(lambda x, y: alias(x, run_time=1.5))
    _all_unknown(_answers(monkeypatch, s, [x, y]), "Indicate at")


class Slotted(TL.Animation):
    """Finding C4's class: an animation holding a second object in a slot, where no attribute walk sees it."""

    __slots__ = ("other",)

    def __init__(self, mobject, other, run_time=1.0):
        super().__init__(mobject, run_time=run_time)
        self.other = other


def test_c4_a_class_holding_an_object_in_a_slot_is_unknown_for_every_object(monkeypatch, needs_solver) -> None:
    """Finding C4: the release holds y over [0, 10) through such a class (the reader's run); the read names no reach,
    so y, x and an object no play names are all `Unknown`."""
    s, x, y = _xy_scene(lambda x, y: Slotted(x, y))
    far = P.Dot([0, -2, 0])
    s.add(far)
    _all_unknown(_answers(monkeypatch, s, [x, y, far]), "Slotted at")


def test_c5_a_group_handle_has_no_calls_of_its_own_to_answer(monkeypatch, needs_solver) -> None:
    """Finding C5 (`read-c5-indicate-vgroup` in the record): the release calls g's copies on [0, 10) and g on
    [10, 20); a VGroup has no node, so `release_calls(g)` is `Unknown`. Its member at x's place in the grid's
    `Indicate(VGroup(x, z))` is answered as the release does (held in `test_release_calls_are_the_release_runs`)."""
    rec = RECORD["read-c5-indicate-vgroup"]["calls"]["g"]
    assert rec["copies"] == list(range(10)) and rec["pass"] == list(range(11, 20)) and rec["zero"] == [10]
    sh = SHAPES["read-c5-indicate-vgroup"]()
    calls = asked(monkeypatch, sh.scene, lambda c: c.release_calls(sh.tracked["g"]))
    assert isinstance(calls.original, RUN.Unknown) and isinstance(calls.copies, RUN.Unknown)


def test_a_class_no_golden_exercises_makes_every_object_unknown(monkeypatch, needs_solver) -> None:
    """AD18 B7 under the forms: no golden exercises `Rotate`, so the scene is outside the forms, every object of it
    `Unknown` (an object no play names included)."""
    x, y, z = P.Dot(), P.Dot([-2, -1, 0]), P.Dot()
    s = TL.Scene(fps=10)
    s.add(x, y, z)
    s.timeline = TL.Sequential(TL.Parallel(P.Rotate(x, 1.0), H(y, 1)), H(y, 1), P.Wait(1))
    _all_unknown(_answers(monkeypatch, s, [x, y, z]), "Rotate at")


def test_transform_matching_shapes_is_not_a_single_animation_to_the_run(monkeypatch, needs_solver) -> None:
    """The release plays `TransformMatchingShapes` as an `AnimationGroup` of its matched parts and the SDK as one
    animation: no golden exercises it, so its scene is outside the forms."""
    a, b = P.Square(), P.Circle()
    s = TL.Scene(fps=10)
    s.add(a)
    s.timeline = TL.Sequential(P.TransformMatchingShapes(a, b), P.Wait(1))
    got = asked(monkeypatch, s, lambda c: c.release_spans(a.node))
    assert isinstance(got, RUN.Unknown) and "TransformMatchingShapes at" in got.reason


class Novel(TL.Animation):
    """An animation class the read has never heard of."""


@pytest.mark.parametrize("placement", ["a root play", "a group member", "a Succession member", "a play's member",
                                       "a branch of a play"])
def test_a_class_no_golden_exercises_is_unknown_for_every_object_wherever_it_sits(monkeypatch, needs_solver,
                                                                                  placement) -> None:
    """In every position, a class no form names puts the whole scene outside the forms: no answer depends on what
    its play reaches."""
    builds = {
        "a root play": lambda x, y: Novel(x),
        "a group member": lambda x, y: P.AnimationGroup(Novel(x), P.Indicate(y)),
        "a Succession member": lambda x, y: P.Succession(P.Indicate(y), Novel(x)),
        "a play's member": lambda x, y: TL.Parallel(Novel(x), P.Indicate(y)),
        "a branch of a play": lambda x, y: TL.Parallel(TL.Sequential(W(.5), Novel(x)), P.Indicate(y)),
    }
    s, x, y = _xy_scene(builds[placement], lambda x, y: H(y, 1))
    far = P.Dot([0, -2, 0])
    s.add(far)
    _all_unknown(_answers(monkeypatch, s, [x, y, far]), "Novel at")


def test_a_time_varying_group_rate_is_unknown_not_a_compile_abort(monkeypatch, needs_solver) -> None:
    """Read a17c742f, finding 7: a group rate that reads time is not linear, so its form is none the grid holds; the
    read answers `Unknown` and the compile goes on."""
    from palladion import expr as X

    x = P.Dot()
    s = TL.Scene(fps=10)
    s.add(x)
    s.timeline = TL.Sequential(P.AnimationGroup(W(1), group=x, rate_func=lambda p: X.time()), W(1))
    _all_unknown(_answers(monkeypatch, s, [x]), "rate test_a_time_varying_group_rate")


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


def test_c3s_counter_scene_to_the_animate_fence_is_kept_out_by_the_forms(monkeypatch, needs_solver) -> None:
    """C3's counter-scene (`animate-target-hand-suspended` in the record): x suspended by hand, then
    `Succession(Rotate(x), x.animate.shift(RIGHT))`: the release calls the `.animate`'s copies on 11-19 though its
    target was copied frozen, which the run, modelling the starting copy alone, does not follow. The scene itself, now
    that the SDK suspends by hand, is answered for no object (`test_a_hand_suspension_puts_every_object_outside_the_run`).
    Its nearest form without the hand, an `.animate` after a holder in a Succession (`animate-after-holder`), is a form
    no golden exercises, so every object of it is `Unknown`: an `.animate`'s copies are answered only in a form the
    grid holds equal (the fence, under the forms)."""
    rec = RECORD["animate-target-hand-suspended"]
    assert rec["flags"]["x"] == "s" * 20 + "." * 10 and rec["spans"]["x"][0][2] is None  # the hand opens it
    assert rec["calls"]["x"]["copies"] == list(range(11, 20))
    s, x, y = _xy_scene(lambda x, y: P.Succession(P.Rotate(x), x.animate.shift(P.RIGHT)))
    x.suspend_updating()
    _hand_unknown(_answers(monkeypatch, s, [x, y]), "suspended by hand (suspend_updating at test_release_spans.py:")
    sh = SHAPES["animate-after-holder"]()
    _all_unknown(_answers(monkeypatch, sh.scene, [sh.tracked["x"]]), "Succession(group -")


def _hand_unknown(got, reason: str) -> None:
    for spans, calls in got:
        for v in (spans, calls.original, calls.copies):
            assert isinstance(v, RUN.Unknown) and reason in v.reason and "no frame of any object is known" in v.reason, v


@pytest.mark.parametrize("hand", ["suspend", "resume"])
def test_a_hand_suspension_puts_every_object_outside_the_run(monkeypatch, needs_solver, hand) -> None:
    """A play the grid holds equal (`H bare d=1`, as `test_a_wrapper_alone_puts_a_play_the_forms_hold_outside_them`)
    is answered; the same scene with x's updating suspended or resumed by hand at its start is answered for no object,
    the reason naming the call: the run starts every flag clear, where the release starts from the hand's state."""
    s, x, y = _xy_scene(lambda x, y: H(x, 1))
    _concrete(_answers(monkeypatch, s, [x, y]))
    s, x, y = _xy_scene(lambda x, y: H(x, 1))
    getattr(y, f"{hand}_updating")()
    done = "suspended" if hand == "suspend" else "resumed"
    _hand_unknown(_answers(monkeypatch, s, [x, y]), f"{done} by hand ({hand}_updating at test_release_spans.py:")
