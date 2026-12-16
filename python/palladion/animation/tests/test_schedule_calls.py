"""The schedule's calls on the default frame clock (M1's page, section 3.1: `Schedule.calls`,
`Schedule.frame_calls`, `Schedule.frames`): one call per updater, the run's first frame f0 at
dt 0 and each frame of (f0, f1] at the period, the runs in place order within each phase.
The frames are the build's solve, so these tests need `pld-ir`."""

from __future__ import annotations

from fractions import Fraction

import pytest

from palladion import AddUpdater, Dot
from palladion.animation import schedule, updaters
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

FPS = 10


def dot(key, x=0.0):
    d = Dot((x, 0.0, 0.0))
    d.node.key = key
    return d


@pytest.fixture
def seen(monkeypatch):
    """The schedule of each compile, read inside the compile (where its solve answers): each
    run's frames and every frame's calls."""
    got = {}
    real = updaters.emit

    def emit(compiler, handles):
        sched = schedule.schedule(compiler)
        if sched is not None:
            got["sched"] = sched
            got["frames"] = [sched.frames(r) for r in sched.runs()]
            n = max(f1 for _, f1 in got["frames"])
            got["calls"] = {k: sched.frame_calls(k) for k in range(n + 2)}
            got["per_run"] = {k: [sched.calls(r, k) for r in sched.runs()] for k in range(n + 2)}
        return real(compiler, handles)

    monkeypatch.setattr(updaters, "emit", emit)
    return got


def _facts(c):
    return (c.dt, id(c.bound), c.phase, c.side, c.key, c.seq)


def _shift(m, dt):
    m.shift(C.RIGHT * dt)


def _set(m):
    m.set_y(1.0)


def test_one_run_calls_f0_at_dt_0_then_each_frame_at_the_period(pld_ir, seen):
    d = dot("d")
    d.add_updater(_shift)
    s = Scene(fps=FPS)
    s.add(d)
    s.timeline = Sequential(Wait(0.5), Wait(0.3))
    s.to_wire()
    sched = seen["sched"]
    assert sched.frame_clock == "exact" and sched.rate == Fraction(FPS)
    assert seen["frames"] == [(0, 8)]
    first = seen["calls"][0]
    assert [(c.dt, c.phase, c.seq, c.bound is d, c.side) for _, c in first] == [(0.0, schedule.FIRST_FRAME, 0, True, None)]
    for k in range(1, 9):
        (run, c), = seen["calls"][k]
        assert c.dt == pytest.approx(1 / FPS) and c.phase == schedule.FRAME and c.seq == 0
    assert seen["calls"][9] == []
    assert all([[_facts(c) for c in cs] for cs in seen["per_run"][k]] == [[_facts(c) for _, c in seen["calls"][k]]]
               for k in range(10))


def test_two_updaters_are_two_calls_and_one_without_dt_has_none(pld_ir, seen):
    d = dot("d")
    d.add_updater(_shift)
    d.add_updater(_set)
    s = Scene(fps=FPS)
    s.add(d)
    s.timeline = Sequential(Wait(0.3))
    s.to_wire()
    calls = seen["calls"][2]
    assert [(c.dt is None, c.seq) for _, c in calls] == [(False, 0), (True, 1)]
    keys = [c.key for _, c in calls]
    assert keys == [e[0] for e in seen["sched"].runs()[0].entries]


def test_a_frame_steps_the_ending_runs_before_the_starting_runs_first_calls(pld_ir, seen):
    """An `AddUpdater` mid-scene cuts `d`'s window into two runs: at the frame they share, the
    first run's step comes before the second's call at dt 0; `e`'s run, later in place order,
    is stepped between them by phase."""
    d, e = dot("d"), dot("e", 1.0)
    d.add_updater(_shift)
    e.add_updater(_shift)
    s = Scene(fps=FPS)
    s.add(d, e)
    s.timeline = Sequential(Wait(0.3), AddUpdater(d, _set), Wait(0.2))
    s.to_wire()
    runs = seen["sched"].runs()
    assert [r.handle for r in runs] == [d, d, e]
    assert seen["frames"] == [(0, 3), (3, 5), (0, 5)]
    at3 = [(r.handle, c.phase, c.seq) for r, c in seen["calls"][3]]
    assert at3 == [(d, schedule.FRAME, 0), (e, schedule.FRAME, 1),
                   (d, schedule.FIRST_FRAME, 2), (d, schedule.FIRST_FRAME, 3)]


def test_a_call_names_a_known_phase_and_side():
    with pytest.raises(ValueError, match="phase"):
        schedule.Call(0.0, None, "somewhere")
    with pytest.raises(ValueError, match="side"):
        schedule.Call(0.0, None, schedule.FRAME, "during")
    with pytest.raises(ValueError, match="kind"):
        schedule.CopyRef(None, None, "middle")
