"""Updaters under `Scene(frame_clock="manim")`: what the clock gives a root child of no length,
the rule for an updater item beside the plays over its span, and the traced forms written from
the calls Manim makes (`animation.manimsteps`, on the producer `animation.calls`)."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.animation import bake, calls
from palladion.timeline import Scene, Sequential, Wait
from palladion.timeline import compile as CM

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

