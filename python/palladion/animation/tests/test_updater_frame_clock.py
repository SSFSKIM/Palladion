"""The updater emitter under `Scene(frame_clock="manim")` (C3 V5's emitter head 2): the
handles' declarations for the frame clock (cut C1) and what they give the compile's counts
(A1), against `tests/parity/goldens/v10_composed.json`'s registered counts and the
updater-calls golden's waits."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline import compile as CM

SOLID = {"fill_opacity": 1, "stroke_width": 0}


@pytest.fixture
def counts(monkeypatch):
    """Each compile's root children of positive length, as `(kind, frames, static)` once the
    declaration pass closes, read whatever the compile refuses after it."""
    got: list = []
    real = CM.Compiler._declare

    def declare(self):
        real(self)
        out = []
        for k in self._root_children()[0]:
            if self._positive(k):
                out.append((type(k).__name__, self.frames(k), self.static(k) if self._is_wait(k) else None))
        got.append(out)

    monkeypatch.setattr(CM.Compiler, "_declare", declare)
    return got


def _wire(s) -> None:
    try:
        s.to_wire()
    except Exception:  # noqa: BLE001, S110  the counts are read at the declarations' close
        pass


def test_fractional_play_and_waits_counts_from_the_real_declarations(counts):
    """v10_composed.json's FractionalPlayAndWaits: 16, 15, 16, 42, 7. The time-step updater on
    b, attached after the first wait and cleared after the second, declares the second wait."""
    s = Scene(fps=30, frame_clock="manim")
    a = P.Square(side_length=1.0, color=P.PURE_RED, **SOLID).move_to([-5.0, 2.0, 0])
    b = P.Square(side_length=1.0, color=P.PURE_GREEN, **SOLID).move_to([-5.0, 0.0, 0])
    c = P.Rectangle(width=2.0, height=0.5, color=P.PURE_BLUE, **SOLID).move_to([-4.5, -2.0, 0])
    s.add(a, b, c)

    def step(m, dt):
        m.shift(3 * dt * P.RIGHT)

    s.timeline = Sequential(a.animate(run_time=0.52).shift(4 * P.RIGHT), Wait(0.52), P.AddUpdater(b, step),
                            Wait(0.52), P.ClearUpdaters(b),
                            c.animate(run_time=1.37, rate_func=P.linear).shift(6 * P.RIGHT), Wait(0.25))
    _wire(s)
    assert [n for _, n, _ in counts[-1]] == [16, 15, 16, 42, 7]
    assert [st for _, _, st in counts[-1]] == [None, True, False, None, True]


def test_time_step_across_plays_counts_from_the_real_declarations(counts):
    """v10_composed.json's TimeStepAcrossPlays: 15, 30, 16, 12, 30. Two time-step updaters
    attached on their handles hold one span from the scene's start to its end."""
    s = Scene(fps=30, frame_clock="manim")
    clock = P.ValueTracker(0)
    clock.add_updater(lambda m, dt: m.increment_value(dt))
    tile = P.Square(side_length=0.8, color=P.PURE_GREEN, **SOLID).move_to([-5.0, 0, 0])
    tile.add_updater(lambda m, dt: m.shift(2 * dt * P.RIGHT))
    bar = P.Rectangle(width=2.0, height=0.3, color=P.PURE_BLUE, **SOLID).move_to([-4.0, -2.0, 0])
    s.add(clock, tile, bar)
    s.timeline = Sequential(Wait(0.5), bar.animate(run_time=1).shift(3 * P.RIGHT),
                            bar.animate(run_time=0.52).shift(0.8 * P.DOWN), Wait(0.37), Wait(1))
    _wire(s)
    assert [n for _, n, _ in counts[-1]] == [15, 30, 16, 12, 30]
    assert all(st is not True for _, _, st in counts[-1])


@pytest.mark.parametrize("variant,frames,static", [("dt-off-scene", 15, True), ("control", 16, False),
                                                    ("dt-faded-out", 15, True)])
def test_a_wait_whose_only_dt_updater_is_off_the_lists_is_static(counts, variant, frames, static):
    """`clock.py`'s dt-off-scene and dt-faded-out (the updater-calls golden's rows 1 and 2): at
    0.52 s a wait whose only `dt` updater sits on an object never listed, or faded out, is
    static, 15 frames; with the updater on a listed object it steps, 16."""
    d, s = P.Dot(), P.Square()
    d.add_updater(lambda m: m.shift(P.RIGHT / 64))
    if variant == "dt-off-scene":
        off = P.Dot(P.DOWN)
        off.add_updater(lambda m, dt: m.shift(P.RIGHT * dt))
    else:
        d.add_updater(lambda m, dt: m.shift(P.RIGHT * dt))
    sc = Scene(fps=30, frame_clock="manim")
    sc.add(d, s)
    first = Parallel(P.FadeOut(d, run_time=0.2), s.animate(run_time=0.2).shift(P.RIGHT)) \
        if variant == "dt-faded-out" else s.animate(run_time=0.2).shift(P.RIGHT)
    sc.timeline = Sequential(first, Wait(0.52), s.animate(run_time=0.2).shift(P.UP))
    _wire(sc)
    assert counts[-1][1] == ("Wait", frames, static)


def test_a_dt_updater_declares_by_its_signature_and_one_without_dt_declares_nothing(counts):
    """Manim's static test reads the signature: `dt` named and unused still steps the wait."""
    def unused(m, dt):
        m.shift(P.RIGHT / 64)

    for fn, frames in ((unused, 16), (lambda m: m.shift(P.RIGHT / 64), 15)):
        d = P.Dot()
        d.add_updater(fn)
        sc = Scene(fps=30, frame_clock="manim")
        sc.add(d)
        sc.timeline = Sequential(P.FadeIn(P.Square(), run_time=0.2), Wait(0.52))
        _wire(sc)
        assert counts[-1][1][1] == frames


def test_a_removal_ends_the_span_and_a_late_entry_starts_it(counts):
    """An `AddUpdater` before a wait declares from it; a `RemoveUpdater` after the first wait
    ends the span there; a handle that comes on by a `FadeIn` declares from that play."""
    d, e = P.Dot(), P.Dot(P.UP)

    def tick(m, dt):
        m.shift(P.RIGHT * dt)

    e.add_updater(tick)
    sc = Scene(fps=30, frame_clock="manim")
    sc.add(d)
    sc.timeline = Sequential(Wait(0.52), P.AddUpdater(d, tick), Wait(0.52), P.RemoveUpdater(d, tick), Wait(0.52),
                             P.FadeIn(e, run_time=0.2), Wait(0.52))
    _wire(sc)
    assert [st for _, _, st in counts[-1]] == [True, False, True, None, False]


def test_under_the_default_clock_nothing_is_declared(monkeypatch):
    seen = []
    real = CM.Compiler.declare_steps
    monkeypatch.setattr(CM.Compiler, "declare_steps", lambda self, node, span: seen.append(span) or real(self, node,
                                                                                                       span))
    d = P.Dot()
    d.add_updater(lambda m, dt: m.shift(P.RIGHT * dt))
    sc = Scene(fps=30)
    sc.add(d)
    sc.timeline = Sequential(Wait(0.5))
    _wire(sc)
    assert seen == []
