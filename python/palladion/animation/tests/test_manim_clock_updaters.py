"""Updaters under `Scene(frame_clock="manim")`: what the clock gives a root child of no length, and
the refusal of every traced run on that clock (C3's ruling, 2026-12-17), fed by the producer
(`animation.calls`), whose calls are held to the pinned release's on the reads golden's cases."""

from __future__ import annotations

import base64
import json
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import rate as R
from palladion.animation import bake, calls, manimsteps
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline import compile as CM

from . import golden
from .test_bake_parity import _built
from .test_schedule_golden import BUILDS

FPS = 30


@pytest.fixture
def seen(monkeypatch):
    """Per compile: the root children of positive length as `(frames, first frame, static)`
    once the declarations close, and every call the producer records, as `(frame, updater,
    dt, phase)`."""
    got = {"counts": [], "calls": []}
    real_declare, real_trace = CM.Compiler._declare, calls._Trace.__init__

    def declare(self):
        real_declare(self)
        if self.frame_clock != "manim":  # a remedy built on the default clock: nothing of Manim's to read
            return
        got["counts"].append([(self.frames(k), self.first_frame(k), self.static(k) if self._is_wait(k) else None)
                              for k in self._root_children()[0] if self._positive(k)])

    def trace(self, schedule):
        real_trace(self, schedule)
        got["calls"].append([(r.frame, getattr(r.fn, "__name__", "?"), r.dt, r.phase) for r in self.records])

    monkeypatch.setattr(CM.Compiler, "_declare", declare)
    monkeypatch.setattr(calls._Trace, "__init__", trace)
    return got


def tick(m, dt):
    m.increment_value(dt)


def tick_u(m, dt):
    m.increment_value(dt)


def _zero(kind: str, t, u):
    """A root child of no length of `kind`, on trackers `t` (with no updater) and `u`."""
    return {
        "AddUpdater": lambda: P.AddUpdater(u, tick_u),
        "RemoveUpdater": lambda: P.RemoveUpdater(u, tick_u),
        "ClearUpdaters": lambda: P.ClearUpdaters(u),
        "SuspendUpdating": lambda: P.SuspendUpdating(u),
        "ResumeUpdating": lambda: P.ResumeUpdating(u),
        "Add": lambda: P.Add(P.Dot(P.DOWN)),
        "set_value": lambda: t.animate(run_time=0).set_value(2.0),
    }[kind]()


ZERO = ("AddUpdater", "RemoveUpdater", "ClearUpdaters", "SuspendUpdating", "ResumeUpdating", "Add", "set_value")


def _scene(zero=()):
    """A tracker `x` stepped by `dt` from the scene's start, under plays and waits of lengths
    that are not whole frames; `zero` puts root children of no length at each position."""
    x, t, u, d = P.ValueTracker(0.0), P.ValueTracker(0.0), P.ValueTracker(0.0), P.Dot()
    x.add_updater(tick)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x, t, u, d)
    plays = [d.animate(run_time=0.52).shift(P.RIGHT), Wait(0.37), d.animate(run_time=0.25).shift(P.UP), Wait(0.5)]
    out = []
    for k, play in enumerate(plays):
        out += [_zero(z, t, u) for z in zero]  # at the start, and between plays
        out.append(play)
    out += [_zero(z, t, u) for z in zero]  # and at the end
    s.timeline = Sequential(*out)
    return s


def _run(s):
    with bake.forced(s):  # the producer's calls, executed, whatever the plan does with them
        try:
            bake.record(s)
        except Exception:  # noqa: BLE001, S110  read at the declarations' close and the producer's run
            pass


@pytest.mark.parametrize("zero", [(z,) for z in ZERO] + [ZERO])
def test_a_root_child_of_no_length_takes_no_frame_and_is_no_boundary(seen, zero):
    """Manim's `self.add`, `set_value` and the updater methods between plays take no frame and
    make no play boundary: inserting their items (alone, in a row, first and last) changes no
    count, no first frame, no static wait and none of the calls Manim makes of the updater
    stepping `x`."""
    _run(_scene())
    want_counts, want_calls = seen["counts"][-1], [c for c in seen["calls"][-1] if c[1] == "tick"]
    assert len(want_counts) == 4 and want_calls
    _run(_scene(zero))
    assert seen["counts"][-1] == want_counts
    assert [c for c in seen["calls"][-1] if c[1] == "tick"] == want_calls


# -- every traced run refused, its remedy built ------------------------------------------------------

EXACT = r"Build the scene on the exact clock: Scene\(frame_clock=\"exact\"\)"


def test_a_call_made_where_no_span_of_its_updater_runs_is_refused_and_the_remedy_builds():
    """`AddUpdater(..., call_updater=True)` and `ClearUpdaters` at one instant: Manim's call
    there moves the dot for the rest of the scene, and no run of the updater holds it (no run at
    all: the producer finds the call). Refused by name at its frame; the remedy names the
    call_updater the default clock refuses too, and builds."""
    def shift_right(m):
        m.shift(P.RIGHT)

    def make(call, **clock):
        d = P.Dot()
        s = Scene(fps=FPS, **clock)
        s.add(d)
        s.timeline = Sequential(Wait(0.2), P.AddUpdater(d, shift_right, call_updater=call), P.ClearUpdaters(d),
                                Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^this build cannot reproduce Manim's updater calls at frame 6 "
                                             r"\(0\.2 s\): Manim calls the updater shift_right on <Dot> there \(the "
                                             r"call add_updater\(\.\.\., call_updater=True\) makes .*" + EXACT +
                                             r", and drop call_updater=True from the AddUpdater of the updater "
                                             r"shift_right at test_manim_clock_updaters\.py:\d+, as that clock makes "
                                             r"no call") as err:
        make(True, frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(False, frame_clock="exact").to_wire()


def test_a_resume_of_an_object_with_no_run_then_cleared_is_refused_and_the_default_clock_builds_it():
    """An updater attached and suspended at the line, then `ResumeUpdating` and `ClearUpdaters`
    at one instant: Manim's resume calls it there once, which moves the dot for the rest of the
    scene, and the object has no run. The producer still visits it (every reached handle with
    updater events), so the call is refused by name at its frame, not dropped."""
    def push(m):
        m.shift(0.5 * P.RIGHT)

    def make(**clock):
        d = P.Dot()
        d.add_updater(push)
        d.suspend_updating()
        s = Scene(fps=FPS, **clock)
        s.add(d)
        s.timeline = Sequential(Wait(0.2), P.ResumeUpdating(d), P.ClearUpdaters(d), Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"^this build cannot reproduce Manim's updater calls at frame 6 "
                                             r"\(0\.2 s\): Manim calls the updater push on <Dot> there \(the call "
                                             r"resume_updating makes\)") as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_run_manim_never_calls_is_refused_all_the_same():
    """An updater with no `dt` over waits only: Manim's waits are frozen (no time-based updater,
    `Scene.should_update_mobjects`), so it makes no call. The run is refused all the same, saying
    so: no traced updater builds on Manim's clock yet."""
    def make(**clock):
        d = P.Dot()
        d.add_updater(lambda m: m.set_opacity(0.5))
        s = Scene(fps=FPS, **clock)
        s.add(d)
        s.timeline = Sequential(Wait(0.2), Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=r"runs on Manim's frame clock \(frame_clock='manim'\), where Manim makes "
                                             r"no call of it in this scene, .* " + EXACT) as err:
        make(frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(frame_clock="exact").to_wire()


def test_a_remedy_names_the_morph_the_default_clock_refuses_and_builds_as_worded():
    """An updater across a `ReplacementTransform` of its object: the run is refused on Manim's
    clock, and the default clock refuses an updater on a morph's source, so the remedy moves the
    updater to the morph's result after it; the scene so remedied builds."""
    def place(m):
        m.set_x(1.0)

    def make(moved, **clock):
        d, sq = P.Dot(), P.Square(0.5)
        if not moved:
            d.add_updater(place)
        s = Scene(fps=FPS, **clock)
        s.add(d)
        s.timeline = Sequential(P.ReplacementTransform(d, sq), *([P.AddUpdater(sq, place)] if moved else []),
                                Wait(0.2))
        return s

    with pytest.raises(UpdaterRefused, match=EXACT + r", and put AddUpdater\(<Square>, place\) after the "
                                                     r"ReplacementTransform at test_manim_clock_updaters\.py:\d+ in "
                                                     r"place of <Dot>'s updaters") as err:
        make(False, frame_clock="manim").to_wire()
    assert err.value.clock_only is True
    make(True, frame_clock="exact").to_wire()


def _member_only(**clock):
    """A square holding a dot, whose updater fades that dot (`submobjects[0]`), replaced by a
    plain square: the destination has no member for the updater to reach."""
    sq, plain = P.Square(1.0), P.Square(0.5)
    sq.add(P.Dot())

    def fade_member(m):
        m.submobjects[0].set_opacity(0.5)

    sq.add_updater(fade_member)
    s = Scene(fps=FPS, **clock)
    s.add(sq)
    s.timeline = Sequential(P.ReplacementTransform(sq, plain), Wait(0.2))
    return s


@pytest.mark.parametrize("clock", ["manim", "exact"])
def test_a_morph_remedy_not_proved_on_the_destination_says_no_form_builds_yet(clock):
    """Review I5: an updater that reaches a member of its object does not run on a destination
    without that member, so moving it there is no remedy: on either clock the text says no form
    builds yet, with why, instead of offering the move."""
    with pytest.raises(UpdaterRefused) as err:
        _member_only(frame_clock=clock).to_wire()
    text = str(err.value)
    assert "AddUpdater(<Square>, fade_member)" not in text, text
    if clock == "manim":
        assert "No form of this scene builds yet: the updater fade_member steps <Square>, which the " \
               "ReplacementTransform at test_manim_clock_updaters.py:" in text, text
        assert "does not run on <Square> (" in text, text
    else:
        assert "No form of it on <Square> builds yet: the updater fade_member does not run on <Square> (" in text, text


def test_the_trace_does_not_hold_its_schedule():
    """`calls._TRACES` keeps a trace while its schedule lives, and no longer."""
    import gc

    x = P.ValueTracker(0.0)
    x.add_updater(tick)
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(x)
    s.timeline = Sequential(Wait(0.2))
    with pytest.raises(UpdaterRefused):
        s.to_wire()
    gc.collect()
    assert len(calls._TRACES) == 0


# -- the reads golden's cases: refused, the producer's calls the release's ---------------------------

def _cases() -> list:
    return json.loads((Path(__file__).resolve().parents[4] / "tests" / "parity" / "goldens"
                       / "manim_clock_reads.json").read_text())["cases"]


def _decode(v):
    return np.frombuffer(base64.b64decode(v["f64le"]), "<f8").reshape(v["shape"])


def _halve_x(**clock):
    def halve_x(m, dt):
        m.set_x(m.get_x() * 0.5 + 1.0 + dt)

    t, d = P.ValueTracker(0.0), P.Dot()
    d.add_updater(halve_x)
    s = Scene(fps=FPS, **clock)
    s.add(t, d)
    s.timeline = Sequential(Wait(0.2), t.animate(run_time=0.2).set_value(1.0), Wait(0.2))
    return s


def _by(read, x):
    x.add_updater(lambda m, dt: m.increment_value(read()))
    return x


def _rate_inc(**clock):
    x, rate = P.ValueTracker(0.0), P.ValueTracker(1.0)
    _by(rate.get_value, x)
    s = Scene(fps=FPS, **clock)
    s.add(x, rate)
    s.timeline = Sequential(rate.animate(run_time=0.2, rate_func=R.linear).set_value(2.0), Wait(0.2))
    return s


def _count(**clock):
    def count(m, dt):
        m.increment_value(1.0)

    x = P.ValueTracker(0.0)
    x.add_updater(count, call_updater=True)
    s = Scene(fps=FPS, **clock)
    s.add(x)
    s.timeline = Sequential(Wait(0.2), Wait(0.2))
    return s


def _shift_right(**clock):
    def shift_right(m):
        m.shift(P.RIGHT)

    d = P.Dot()
    s = Scene(fps=FPS, **clock)
    s.add(d)
    s.timeline = Sequential(Wait(0.2), P.AddUpdater(d, shift_right, call_updater=True), P.ClearUpdaters(d),
                            Wait(0.2))
    return s


def _shift_then_fade(**clock):
    def shift(m):
        m.shift(0.1 * P.RIGHT)

    def fade(m):
        m.set_opacity(m.get_x() / 10)

    d, o = P.Dot(), P.Square(0.5)
    d.add_updater(shift)
    s = Scene(fps=FPS, **clock)
    s.add(d, o)
    s.timeline = Sequential(o.animate(run_time=0.2).shift(P.UP), P.ClearUpdaters(d), P.AddUpdater(d, fade),
                            o.animate(run_time=0.2).shift(P.DOWN))
    return s


def _step64(**clock):
    def step64(m, dt):
        m.increment_value(dt + 1 / 64)

    x, d = P.ValueTracker(0.0), P.Dot()
    s = Scene(fps=FPS, **clock)
    s.add(x, d)
    s.timeline = Sequential(x.animate(run_time=0.3).set_value(1.0), P.AddUpdater(x, step64),
                            d.animate(run_time=0.3).shift(P.RIGHT))
    return s


def _holder(**clock):
    def halve_a(m, dt):
        m.submobjects[0].set_x(m.submobjects[0].get_x() * 0.5 + 1.0 + dt)

    def fade_a(m, dt):
        m.set_opacity(m.get_x() / 4)

    a, b, p = P.Dot(), P.Dot(), P.Square(2.0)
    p.add(a, b)
    p.add_updater(halve_a)
    a.add_updater(fade_a)
    s = Scene(fps=FPS, **clock)
    s.add(p)
    s.timeline = Sequential(Wait(0.2))
    return s


def _mutual(**clock):
    def place_a(m, dt):
        m.submobjects[0].set_x(m.submobjects[0].get_fill_opacity() + dt)

    def fade_a(m, dt):
        m.set_opacity(m.get_x() / 4)

    a, b, p = P.Dot(), P.Dot(), P.Square(2.0)
    p.add(a, b)
    p.add_updater(place_a)
    a.add_updater(fade_a)
    o = P.Square(0.5)
    s = Scene(fps=FPS, **clock)
    s.add(p, o)
    s.timeline = Sequential(Wait(0.2), o.animate(run_time=0.2).shift(P.UP))
    return s


def _zero_edit(**clock):
    x, t = P.ValueTracker(0.0), P.ValueTracker(1.0)
    _by(t.get_value, x)
    s = Scene(fps=FPS, **clock)
    s.add(x, t)
    s.timeline = Sequential(Wait(0.2), t.animate(run_time=0).set_value(2.0), Wait(0.2))
    return s


def _group_rate(**clock):
    x, t = P.ValueTracker(0.0), P.ValueTracker(1.0)
    _by(t.get_value, x)
    s = Scene(fps=FPS, **clock)
    s.add(x, t)
    s.timeline = Sequential(Wait(0.2), P.AnimationGroup(t.animate(run_time=0.2).set_value(2.0),
                                                        rate_func=lambda p: 1 - p))
    return s


def _negative_zero(**clock):
    import math

    x, t = P.ValueTracker(0.0), P.ValueTracker(-0.0)
    _by(lambda: math.copysign(1.0, t.get_value()), x)
    s = Scene(fps=FPS, **clock)
    s.add(x, t)
    s.timeline = Sequential(Wait(0.2), t.animate(run_time=0.2).set_value(1.0))
    return s


def _proxy(**clock):
    x, t = P.ValueTracker(0.0), P.ValueTracker(1.0)
    proxy = P.ValueTracker(t.get_value())
    _by(proxy.get_value, x)
    s = Scene(fps=FPS, **clock)
    s.add(x, t, proxy)
    s.timeline = Sequential(Wait(0.2), t.animate(run_time=0.2, rate_func=lambda p: 1 - p).set_value(2.0), Wait(0.2))
    return s


ROWS = {"halve_x": _halve_x, "rate_inc": _rate_inc, "count": _count, "shift_right": _shift_right,
        "shift then fade": _shift_then_fade, "step64": _step64, "holder": _holder, "mutual": _mutual,
        "zero edit": _zero_edit, "group rate": _group_rate, "negative zero": _negative_zero, "proxy": _proxy}


NOOP = ("no-op removal", "no-op baseline")


def test_every_reads_golden_case_has_a_scene_here():
    assert sorted([*ROWS, *NOOP]) == sorted(c["name"].split(":")[0] for c in _cases())


@pytest.mark.parametrize("name", list(ROWS))
def test_a_reads_golden_case_is_refused_on_manims_clock_and_the_producer_makes_the_releases_calls(seen, name):
    """Each case of `tests/parity/goldens/manim_clock_reads.json` (the pinned release's loop on the
    high reads and the wave-2 review's boundary cases: an edit of no length, a group's own rate
    function, a zero of either sign, a tracker made from another's value) is refused on Manim's
    clock, by name and `clock_only` (or by the admission, on both clocks), and its remedy, the
    default clock, builds (in one process, or from two runs where that clock bakes it). The producer, run on the same scene, makes the release's calls: every
    call's frame and `dt`, in order. Those calls are what the next design executes."""
    case = next(c for c in _cases() if c["name"].split(":")[0] == name)
    with bake._withheld(), pytest.raises((UpdaterRefused, DiagnosticError)) as err:
        ROWS[name](frame_clock="manim").to_wire()
    if isinstance(err.value, UpdaterRefused) and "is not admitted" not in str(err.value):
        assert getattr(err.value, "clock_only", False) is True, str(err.value)
    if name != "shift_right":  # its call_updater, which the default clock refuses: that remedy is built above
        try:
            ROWS[name](frame_clock="exact").to_wire()
        except DiagnosticError as e:  # a stepped bake there: it builds from two runs of the script
            assert "BAKE_NEEDS_RUNNER" in str(e), str(e)
    _run(ROWS[name](frame_clock="manim"))
    got = [(f, dt) for f, _, dt, _ in seen["calls"][-1]]
    want = [(f, None if np.isnan(dt) else dt) for f, dt in zip(  # no dt: the updater takes none
        _decode(case["calls"]["frame"]).astype(int).tolist(), _decode(case["calls"]["dt"]).tolist(), strict=True)]
    assert got == want


# -- every call the producer finds is accounted for -------------------------------------------------

SCENES = [(f"golden: {n}", (lambda b=b: _built(b)[0])) for n, b, _ in BUILDS] + [
    (f"reads: {k}", (lambda f=f: f(frame_clock="manim"))) for k, f in ROWS.items()]


@pytest.mark.parametrize("name,make", SCENES, ids=[n[:70] for n, _ in SCENES])
def test_every_call_the_producer_finds_lands_in_a_refused_run_or_is_refused_by_itself(monkeypatch, name, make):
    """The ledger's surviving invariant (C3's ruling: with no clips there is nothing to reconcile):
    over every updater-calls golden case and every reads-golden scene, traced on Manim's clock,
    each call the producer records is held by a run, and the scene is then refused with the runs,
    or held by none (`calls._Trace.uncovered`), and refused by itself unless the script's line
    made it. None is left unaccounted. A scene refused before the producer runs (the admission, an
    updater that does not trace, or the compile's own refusal of a play it does not draw on that
    clock) is refused whole."""
    seen = []
    real = manimsteps.refuse

    def refuse(compiler, schedule):
        t = calls._trace(schedule)
        held = [c for at in t.frames.values() for c in at]
        seen.append((len(t.records), len(held), list(t.uncovered), len(schedule.runs())))
        return real(compiler, schedule)

    monkeypatch.setattr(manimsteps, "refuse", refuse)
    with bake._withheld(), pytest.raises((UpdaterRefused, NotImplementedError, DiagnosticError)) as err:
        make().to_wire()
    if not seen:
        assert isinstance(err.value, (NotImplementedError, DiagnosticError)) or "is not admitted" in str(err.value), \
            str(err.value)
        return
    records, held, uncovered, runs = seen[-1]
    assert records == held + len(uncovered)
    assert err.value.clock_only is True
    refused_alone = [r for r in uncovered if not (r.phase in ("call_updater", "body_resume") and r.maker is None
                                                  and r.side == "before")]
    if refused_alone:
        assert str(err.value).startswith("this build cannot reproduce Manim's updater calls"), str(err.value)
    else:
        assert runs and " runs on Manim's frame clock (frame_clock='manim'), where " in str(err.value), str(err.value)


# -- a removal with nothing attached ----------------------------------------------------------------

def _noop(removing, **clock):
    def noop(m):
        pass

    d = P.Dot()
    s = Scene(fps=FPS, **clock)
    s.add(d)
    d.node.key = "d"
    items = [P.RemoveUpdater(d, noop), P.ClearUpdaters(d)] if removing else []
    s.timeline = Sequential(d.animate(run_time=0.2).shift(P.RIGHT), *items, d.animate(run_time=0.2).shift(P.UP))
    return s


def test_a_removal_with_nothing_attached_is_a_no_op_on_manims_clock(pld_ir, tmp_path):
    """`RemoveUpdater` and `ClearUpdaters` with nothing attached: Manim's `remove_updater` loops
    over an empty list and `clear_updaters` assigns one (mobject.py:1107-1108, 1131-1134 in CE
    0.20.1), so the release's state is the same at every frame with them and without them (the
    reads golden's "no-op removal" and "no-op baseline"). No run, no call: the scene builds on
    Manim's clock, where main refused it, and draws the same frames as without the items."""
    by = {c["name"].split(":")[0]: c for c in _cases()}
    assert by["no-op removal"]["state"] == by["no-op baseline"]["state"]
    ev = golden.Evaluated(pld_ir, _noop(True, frame_clock="manim"), tmp_path, "removing")
    base = golden.Evaluated(pld_ir, _noop(False, frame_clock="manim"), tmp_path, "baseline")
    assert len(ev.frames) == len(base.frames) > 1
    for f in range(len(base.frames)):
        assert ev.prop("d", "translation", f) == base.prop("d", "translation", f), f


def _drift(m, dt):  # traces: one dt step a frame
    m.shift(P.RIGHT * dt)


def _bouncing(state):  # does not trace (a branch on a position, state kept in Python)
    def bounce(m, dt):
        if m.get_x() > 0.25:
            state["v"] = -abs(state["v"])
        m.shift(P.RIGHT * state["v"] * dt)

    return bounce


def _mixed(with_bounce: bool):
    d, e = P.Dot(), P.Dot(P.UP)
    d.node.key, e.node.key = "d", "e"
    e.add_updater(_drift)
    if with_bounce:
        d.add_updater(_bouncing({"v": 1.0}))
    s = Scene(fps=FPS, frame_clock="manim")
    s.add(d, e)
    s.timeline = Sequential(Wait(0.3))
    return s


def test_a_scene_the_tracer_does_not_admit_bakes_whole_and_one_it_admits_is_refused(pld_ir, tmp_path):
    """The two routes on Manim's clock, with the bake on as an author has it. One updater that
    does not trace (the bounce) sends the whole scene to the stepped bake, which runs every
    updater in CE's loop, the traceable drift with it: both dots have baked samples over the same
    frames. Without the bounce the drift traces, and its run is refused by name (`clock_only`,
    with the exact clock as the remedy): no traced run is served on that clock."""
    s = _mixed(with_bounce=True)
    got = bake.record(s)
    moves = [t for t in got.tracks if t.prop == "translation"]
    assert len({t.node for t in moves}) == 2 and len({t.frames for t in moves}) == 1
    bake.provide(s, got)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert ev.prop("e", "translation", 3)[0] > 0.0  # the drift, run by the bake
    with pytest.raises(UpdaterRefused, match=r"_drift.*attached to <Dot key='e'>.*" + EXACT) as err:
        _mixed(with_bounce=False).to_wire()
    assert err.value.clock_only is True
