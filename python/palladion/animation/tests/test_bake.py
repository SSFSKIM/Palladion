"""The Python stepped bake's first stage (M1's page, section 1a's stage 1; acceptance by
stage, section 2): an updater the tracer cannot follow, run in Python by the loop (`record`)
and played back from its samples by a second compile (`provide`), on the default frame clock.

The built package is evaluated frame by frame (`golden.Evaluated`, which needs `pld-ir`), and
the loop reads the build's solve (also `pld-ir`), so most of these tests need it."""

from __future__ import annotations

import math
import random
import subprocess
import sys
import textwrap
from types import SimpleNamespace

import numpy as np
import pytest

from palladion import AddUpdater, Dot, FadeIn, Indicate, ValueTracker
from palladion.animation import bake, running, updaters
from palladion.animation.do import Do
from palladion.animation.updaters import UpdaterRefused
from palladion.expr import time
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C
from palladion.timeline import Scene, Sequential, Wait

from . import golden

FPS = 10
DT = 1 / FPS


def dot(key, x=0.0, y=0.0):
    d = Dot((x, y, 0.0))
    d.node.key = key
    return d


def scene(*handles, timeline):
    s = Scene(fps=FPS)
    s.add(*handles)
    s.timeline = timeline
    return s


def bounce_updater(state):
    """A step the tracer refuses (a branch on a position, and state kept in Python): the dot
    runs right at `state.v` until its x passes 0.25, then back."""

    def bounce(m, dt):
        if m.get_x() > 0.25:
            state.v = -abs(state.v)
        m.shift(C.RIGHT * state.v * dt)

    return bounce


def bounce_expected(frames, v=1.0):
    """The release's loop on the same function: the call at the first frame (dt 0), then one
    a frame at the period."""
    x, out = 0.0, []
    for k in range(frames + 1):
        dt = 0.0 if k == 0 else DT
        if x > 0.25:
            v = -abs(v)
        x = x + v * dt
        out.append(x)
    return out


def baked(s):
    """The two compiles of a bake scene in one process (the tests' form)."""
    got = bake.record(s)
    bake.provide(s, got)
    return got


def x(ev, key, frame):
    return ev.prop(key, "translation", frame)[0]


# -- the two compiles -------------------------------------------------------------------------

def test_a_bake_scene_compiled_once_refuses_by_name(pld_ir):
    d = dot("d")
    d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    s = scene(d, timeline=Sequential(Wait(0.5)))
    with pytest.raises(DiagnosticError, match="BAKE_NEEDS_RUNNER") as e:
        s.to_wire()
    msg = str(e.value)
    # why it bakes, as the tracer's facts without the tracer's remedy
    assert "has a Python stepped bake (an updater does not trace: test_bake.py:" in msg
    assert "TIME_VARYING_READ: bool() of a value that varies with time" in msg
    assert msg.count(" Fix: ") == 1
    assert "which needs two builder runs, and this compile was given no samples" in msg


def test_the_loop_and_its_playback_equal_the_releases_loop(pld_ir, tmp_path):
    d = dot("d")
    d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    s = scene(d, timeline=Sequential(Wait(0.5), Wait(0.3)))
    got = baked(s)
    (t,) = got.tracks
    assert t.prop == "translation" and t.frames == (0, 8)
    want = bounce_expected(8)
    assert [v[0] for v in t.values] == want
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [x(ev, "d", k) for k in range(9)] == want  # bit for bit at every whole frame


def test_samples_are_read_once_and_by_their_own_scene_only(pld_ir):
    """No Python state of a bake is read by a later compile: the compile that plays the
    samples takes them; a second compile of the scene, and any other scene, finds none."""
    d = dot("d")
    d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    s = scene(d, timeline=Sequential(Wait(0.3)))
    got = baked(s)
    s.to_wire()
    with pytest.raises(DiagnosticError, match="BAKE_NEEDS_RUNNER"):
        s.to_wire()
    e = dot("d")
    e.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    other = scene(e, timeline=Sequential(Wait(0.3)))
    bake.provide(s, got)
    with pytest.raises(DiagnosticError, match="BAKE_NEEDS_RUNNER"):
        other.to_wire()


def test_a_scene_whose_updaters_trace_does_not_bake(pld_ir):
    d = dot("d")
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with pytest.raises(UpdaterRefused, match="no Python stepped bake"):
        bake.record(s)
    s.to_wire()  # the traced step clip, as before


# -- acceptance 4: every read through the read source ------------------------------------------

class _Fixed:
    """A read source whose values differ from the author's objects."""

    def __init__(self, values):
        self.values, self.asked = values, []

    def read(self, node, prop):
        self.asked.append((node.key, prop))
        return self.values.get((node.key, prop))


def test_every_read_of_a_property_goes_through_the_source_but_one_the_call_wrote():
    d, e = dot("d"), dot("e", 0.0, 1.0)
    seen = {}

    def step(m, dt):
        seen["e before"] = e.get_x()  # another object's, through a captured name
        seen["d before"] = m.get_x()
        m.shift(C.RIGHT * dt)
        seen["d after"] = m.get_x()  # the call's own write: taken, not the source's

    source = _Fixed({("d", "translation"): (5.0, 0.0, 0.0), ("e", "translation"): (-3.0, 0.0, 0.0)})
    for k in ("rotation", "angle", "scale"):
        for n in ("d", "e"):
            source.values[(n, k)] = {"rotation": (0.0, 0.0, 0.0, 1.0), "angle": (0.0,), "scale": (1.0, 1.0, 1.0)}[k]
    with bake._redirected([d, e]):
        writes = bake.Builder(source).call(d, [(step, 0.5)], 0)
    assert seen == {"e before": -3.0, "d before": 5.0, "d after": 5.5}
    ((node, value),) = writes.values()
    assert node is d.node and value == (5.5, 0.0, 0.0)
    assert ("e", "translation") in source.asked


def test_a_read_the_source_cannot_give_stays_traced_and_raises_where_used():
    d = dot("d")

    def step(m, dt):
        if m.get_x() > 0:
            m.shift(C.RIGHT * dt)

    source = _Fixed({})  # nothing is a number: every value varies
    with bake._redirected([d]), pytest.raises(DiagnosticError, match="TIME_VARYING_READ") as e:
        bake.Builder(source).call(d, [(step, 0.1)], 0)
    assert "test_bake.py" in str(e.value)  # the author's line


# -- acceptance 2: traced and baked agree --------------------------------------------------------

@pytest.mark.parametrize("tl", [lambda: Sequential(Wait(0.5), Wait(0.3)), lambda: Sequential(Wait(0.25), Wait(0.4))],
                         ids=["whole", "fractional"])
def test_a_traced_updater_forced_through_the_bake_gives_its_traced_values(pld_ir, tmp_path, tl):
    def runner(m, dt):
        m.shift(C.RIGHT * 2.0 * dt)

    def make():
        d = dot("d")
        d.add_updater(runner)
        return scene(d, timeline=tl())

    traced = golden.Evaluated(pld_ir, make(), tmp_path, "traced")
    s = make()
    with bake.forced(s):
        baked(s)
        ev = golden.Evaluated(pld_ir, s, tmp_path, "baked")
    n = len(traced.frames)
    assert n == len(ev.frames)
    for k in range(n):
        assert ev.prop("d", "translation", k) == traced.prop("d", "translation", k), k


# -- acceptance 5: a time-varying read raises -----------------------------------------------------

def test_a_step_reading_an_animated_property_raises_at_its_line(pld_ir):
    d, e = dot("d"), dot("e", 0.0, 1.0)

    def follow(m, dt):
        if e.get_x() > 0.5:  # e's position, which a play writes
            m.shift(C.RIGHT * dt)

    d.add_updater(follow)
    s = scene(d, e, timeline=Sequential(e.animate.shift(C.RIGHT), Wait(0.3)))
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ") as err:
        bake.record(s)
    assert "test_bake.py" in str(err.value)


# -- acceptance 17: the solve whatever the order route ---------------------------------------------

def test_a_sequential_scene_with_a_bake_asks_the_solve(pld_ir, monkeypatch):
    from palladion.timeline.compile import Compiler

    asked = []
    real = Compiler.require_solve

    def spy(self):
        asked.append(self)
        return real(self)

    monkeypatch.setattr(Compiler, "require_solve", spy)
    d = dot("d")
    d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    s = scene(d, timeline=Sequential(Wait(0.3)))
    baked(s)
    s.to_wire()
    assert len({id(c) for c in asked}) == 2  # each compile reads the solver's frames


# -- the refusals ----------------------------------------------------------------------------------

def test_a_step_that_removes_itself_is_refused_by_name(pld_ir):
    d = dot("d")
    st = SimpleNamespace(n=0)

    def once(m, dt):
        st.n += 1
        if st.n > 2:
            m.remove_updater(once)
        m.shift(C.RIGHT * dt)

    d.add_updater(once)
    s = scene(d, timeline=Sequential(Wait(0.5)))
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_UPDATERS") as e:
        bake.record(s)
    msg = str(e.value)
    assert "calls remove_updater on" in msg and "the updater once" in msg and "test_bake.py" in msg


def test_a_step_that_clears_anothers_updaters_is_refused_by_name(pld_ir):
    d, e = dot("d"), dot("e", 0.0, 1.0)
    st = SimpleNamespace(n=0)

    def clear(m, dt):
        st.n += 1
        if st.n > 2:
            e.clear_updaters()

    d.add_updater(clear)
    e.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    s = scene(d, e, timeline=Sequential(Wait(0.5)))
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_UPDATERS") as err:
        bake.record(s)
    assert "calls clear_updaters on" in str(err.value)


def test_a_step_that_makes_a_mobject_is_refused_and_its_remedy_builds(pld_ir, tmp_path):
    d = dot("d")
    st = SimpleNamespace(n=0)

    def spawn(m, dt):
        st.n += 1
        if st.n == 3:
            Dot((1.0, 0.0, 0.0))
        m.shift(C.RIGHT * dt)

    d.add_updater(spawn)
    s = scene(d, timeline=Sequential(Wait(0.5)))
    with pytest.raises(DiagnosticError, match="BAKE_MAKES_MOBJECT") as e:
        bake.record(s)
    assert "makes a Dot while it steps" in str(e.value)
    # the remedy as worded: the object made before the timeline, shown in the step
    d, extra = dot("d"), dot("x", 1.0)
    extra.set_fill(opacity=0.0)
    st = SimpleNamespace(n=0)

    def show(m, dt):
        st.n += 1
        if st.n == 3:
            extra.set_fill(opacity=1.0)
        m.shift(C.RIGHT * dt)

    d.add_updater(show)
    s = scene(d, extra, timeline=Sequential(Wait(0.5)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [ev.prop("x", "fill_opacity", k)[0] for k in range(6)] == [0.0, 0.0, 1.0, 1.0, 1.0, 1.0]


def test_an_unseeded_generator_is_refused_and_a_seeded_one_builds(pld_ir, tmp_path):
    d = dot("d")

    def jitter(m, dt):
        r = random.Random()
        m.shift(C.RIGHT * r.random() * dt)

    d.add_updater(jitter)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with pytest.raises(DiagnosticError, match="BAKE_UNSEEDED_GENERATOR") as e:
        bake.record(s)
    assert "makes a random.Random with no seed while it steps" in str(e.value)

    def seeded(m, dt):
        r = random.Random(7)
        m.shift(C.RIGHT * r.random() * dt)

    d = dot("d")
    d.add_updater(seeded)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    baked(s)
    golden.Evaluated(pld_ir, s, tmp_path)


def test_a_value_that_is_not_finite_is_refused_and_a_clamped_one_builds(pld_ir, tmp_path):
    d = dot("d")
    st = SimpleNamespace(v=1.0)

    def blow(m, dt):
        st.v *= 1e200
        if m.get_x() > -1:
            m.shift(C.RIGHT * st.v * dt)

    d.add_updater(blow)
    s = scene(d, timeline=Sequential(Wait(0.5)))
    with pytest.raises(DiagnosticError, match="STEP_NOT_FINITE"):
        bake.record(s)
    d = dot("d")
    st = SimpleNamespace(v=1.0)

    def clamped(m, dt):
        st.v = min(st.v * 1e200, 1.0)
        if m.get_x() > -1:
            m.shift(C.RIGHT * st.v * dt)

    d.add_updater(clamped)
    s = scene(d, timeline=Sequential(Wait(0.5)))
    baked(s)
    golden.Evaluated(pld_ir, s, tmp_path)


# -- the first sample (acceptance 18) ---------------------------------------------------------

def fader():
    """A step the tracer refuses (state kept in Python) that sets the fill opacity outright,
    reading nothing: 0.5, 0.6, ... one call at a time."""
    st = SimpleNamespace(k=0)

    def fade(m):
        m.set_fill(opacity=0.5 + 0.1 * st.k)
        st.k += 1

    return fade


def _dir(tmp_path, name):
    (tmp_path / name).mkdir()
    return tmp_path / name


def opacity(ev, frame):
    return ev.prop("d", "fill_opacity", frame)[0]


def test_the_first_frame_draws_the_first_sample_not_the_base(pld_ir, tmp_path):
    """The base (opacity 1) differs from the first call's write (0.5): the window's first
    frame draws 0.5, at the scene's start and where an `AddUpdater` opens the window later,
    and also after a play that ends at the frame the window opens."""
    d = dot("d")
    d.add_updater(fader())
    s = scene(d, timeline=Sequential(Wait(0.4)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, _dir(tmp_path, "start"))
    assert [opacity(ev, k) for k in range(5)] == [0.5, 0.6, 0.5 + 0.1 * 2, 0.5 + 0.1 * 3, 0.5 + 0.1 * 4]

    d = dot("d")
    s = scene(d, timeline=Sequential(Wait(0.3), AddUpdater(d, fader()), Wait(0.3)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, _dir(tmp_path, "later"))
    assert [opacity(ev, k) for k in range(7)] == [1.0, 1.0, 1.0, 0.5, 0.6, 0.5 + 0.1 * 2, 0.5 + 0.1 * 3]

    d = dot("d")
    s = scene(d, timeline=Sequential(d.animate(run_time=0.3).set_fill(opacity=0.2), AddUpdater(d, fader()),
                                     Wait(0.2)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, _dir(tmp_path, "after a play"))
    assert [opacity(ev, k) for k in range(3, 6)] == [0.5, 0.6, 0.5 + 0.1 * 2]


@pytest.mark.parametrize("body", [0.9, 0.5])
def test_a_body_write_at_the_first_instant_is_one_write_or_refused(pld_ir, tmp_path, body):
    """A zero-length play that sets the opacity where the window opens: the same bytes as the
    first sample are one write; other bytes are refused by name, before the build's
    `AMBIGUOUS_PREDECESSOR` (Manim draws the step's value, which this build cannot yet order
    after the body's)."""
    d = dot("d")
    s = scene(d, timeline=Sequential(Wait(0.3), d.animate(run_time=0).set_fill(opacity=body),
                                     AddUpdater(d, fader()), Wait(0.3)))
    baked(s)
    if body == 0.5:
        ev = golden.Evaluated(pld_ir, s, tmp_path)
        assert [opacity(ev, k) for k in range(2, 5)] == [1.0, 0.5, 0.6]
        return
    with pytest.raises(DiagnosticError, match="BAKE_FIRST_SAMPLE_CONFLICT") as err:
        s.to_wire()
    msg = str(err.value)
    assert "sets fill_opacity of Dot['d'] to 0.9 at frame 3, and the updater fade's first step leaves it at 0.5, " \
           "which Manim draws there." in msg
    assert msg.count(" Fix: ") == 1


# -- a write of an object a play animates (BAKE_LIVE_OBJECT_WRITE) ----------------------------

def _refused_live(s, path: str, play: str):
    """`s` is refused while it records, so no samples exist for a compile to play."""
    with pytest.raises(DiagnosticError, match="BAKE_LIVE_OBJECT_WRITE") as err:
        bake.record(s)
    msg = str(err.value)
    assert f"writes translation of Dot['x'] at frame 2 through {path}, while {play} at test_bake.py:" in msg
    assert "animates Dot['x'] over frames 2 to " in msg
    assert "so the release draws the play's value there, not this write." in msg
    assert msg.count(" Fix: ") == 1
    with pytest.raises(DiagnosticError, match="BAKE_NEEDS_RUNNER"):  # nothing was published
        s.to_wire()


def test_a_captured_write_of_the_object_under_an_indicate_is_refused(pld_ir):
    """The object's own updater, stateless, writes the object through a captured name: under
    a live `Indicate` Manim calls it on the play's copies and the play rewrites the object,
    so the release draws the play's value."""
    x = dot("x")
    x.add_updater(lambda m: x.set_x(1.0))
    s = scene(x, timeline=Sequential(Wait(0.2), Indicate(x), Wait(0.2)))
    _refused_live(s, "the real object, not its argument", "Indicate")


def test_another_objects_updater_writing_the_object_under_a_fade_in_is_refused(pld_ir):
    """`FadeIn` is a `Transform` in Manim, whose interpolate rewrites the object's points: a
    write of its translation by another object's updater is dropped there, though this
    build's `FadeIn` animates only the opacity and no clip overlaps the write."""
    x, y = dot("x"), dot("y")
    y.add_updater(lambda m: x.set_x(1.0))
    s = scene(x, y, timeline=Sequential(Wait(0.2), FadeIn(x), Wait(0.2)))
    _refused_live(s, "another object's updater (it is called on <Dot key='y'>)", "FadeIn")


def test_the_same_writes_outside_the_play_build(pld_ir, tmp_path):
    x, y = dot("x"), dot("y")
    y.add_updater(lambda m: x.set_x(1.0))
    s = scene(x, y, timeline=Sequential(Wait(0.3)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [x_ for x_ in (ev.prop("x", "translation", k)[0] for k in range(4))] == [1.0] * 4


def test_a_write_through_the_argument_under_the_play_is_the_holds_refusal(pld_ir):
    """The same write through the argument reaches the play's copies in Manim, which this
    bake does not draw yet: the hold's refusal, not the live object's, from the play's first
    frame (the calls before it run)."""
    st = SimpleNamespace(k=0)

    def step(m):
        m.set_x(0.1 * st.k)
        st.k += 1

    y = dot("y")
    y.add_updater(step)
    s = scene(y, timeline=Sequential(Wait(0.2), Indicate(y), Wait(0.2)))
    with pytest.raises(UpdaterRefused, match=r"the updater step steps <Dot key='y'> in Python, and Indicate at "
                                             r"test_bake\.py:\d+ suspends it within its window: a bake does not "
                                             r"step around a hold yet\."):
        bake.record(s)
    assert st.k == 3  # frames 0 and 1, then the call at frame 2 that met the hold


# -- calls at the line: made there, or left for the bake ---------------------------------------

def test_a_call_made_at_the_line_is_not_made_again_by_the_bake(pld_ir):
    """`call_updater=True` on an updater whose reads the line can serve: Manim's call is made
    there, and a bake scene's loop does not make it again at frame 0."""
    made = []

    def mark(m):
        made.append(len(made))
        m.set_fill(opacity=0.5)

    d = dot("d")
    d.add_updater(mark, call_updater=True)
    assert made == [0] and updaters.pending_calls(d) == []
    d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))  # the tracer refuses this one: a bake scene
    s = scene(d, timeline=Sequential(Wait(0.3)))
    baked(s)
    assert len(made) == 1 + 4  # the line, then frames 0 to 3 (the first frame's call at dt 0 included)


def _reads_varying(log, first=None):
    """A step that branches on its fill opacity, whose base follows the scene's time: a read
    neither the line nor a bake's loop can give as a number. `first` is set on x before
    that read; `log` records each call."""

    def step(m):
        log.append(len(log))
        if first is not None:
            m.set_x(first)
        if m.get_fill_opacity() > 0.4:
            m.set_x(1.0)

    return step


def _varying(d):
    d.node.fill_opacity = 0.5 + 0.0 * time()
    return d


def test_a_call_the_line_cannot_serve_is_left_pending_and_made_by_the_bake_at_frame_0(pld_ir):
    """The call at the line meets a read only the scene's run could give: it is left pending
    and the bake's loop makes it at frame 0, before the first frame's own call. The loop's
    reads give numbers only where a property's base is a number or the bake wrote it, so
    this read is refused there too, by name: no pending call builds yet."""
    log = []
    d = _varying(dot("d"))
    d.add_updater(_reads_varying(log), call_updater=True)
    assert log == [0] and [p.verb for p in updaters.pending_calls(d)] == ["add_updater(..., call_updater=True)"]
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with bake.forced(s), pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        bake.record(s)
    assert log == [0, 1]  # the line's attempt, then the loop's call at frame 0, before the first frame's


def test_a_call_left_pending_undoes_what_it_wrote_before_the_read(pld_ir):
    log = []
    d = _varying(dot("d"))
    before = d.node.base("translation")
    d.add_updater(_reads_varying(log, first=2.0), call_updater=True)
    assert d.node.base("translation") == before  # the x set before the refused read is undone
    assert len(updaters.pending_calls(d)) == 1


def test_a_call_left_pending_in_a_scene_that_traces_is_refused_by_name(pld_ir):
    """An updater the tracer follows (the frame's step at the scene's dt never reaches the
    branch) whose call at the line, at dt 0, reads a value only the run gives: only a bake
    makes a pending call later, so the traced scene refuses it."""

    def step(m, dt):
        if dt == 0:
            if m.get_fill_opacity() > 0.4:
                m.set_x(1.0)
        else:
            m.shift(C.RIGHT * dt)

    d = _varying(dot("d"))
    d.add_updater(step, call_updater=True)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with pytest.raises(UpdaterRefused, match=r"^add_updater\(\.\.\., call_updater=True\) at test_bake\.py:\d+ could "
                                             r"not run the updater step on <Dot key='d'> at its line, since it reads a "
                                             r"value only the scene's run gives \(.*TIME_VARYING_READ.*\); this scene's "
                                             r"updaters trace, and a traced scene's call at the line is made there\.$"):
        s.to_wire()


def test_a_step_that_reaches_the_node_behind_its_object_is_refused_by_name(pld_ir):
    """A bake records what the object's methods change: a write of the node itself would be
    lost and a read of it stale (the compile's values), so reaching it is refused."""
    st = SimpleNamespace(k=0)

    def move(m):
        m.node.translation = (0.1 * st.k, 0.0, 0.0)
        st.k += 1

    d = dot("d")
    d.add_updater(move)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with pytest.raises(UpdaterRefused, match=r"^the updater move reaches the node behind <Dot key='d'> at "
                                             r"test_bake\.py:\d+ while it steps; .* Change and read the object "
                                             r"through its methods \(set_x, get_x, set_fill, \.\.\.\)\.$"):
        bake.record(s)


def test_a_baked_numeric_track_mixes_its_two_samples_across_a_frames_shutter_steps(pld_ir, tmp_path):
    """The step clip's contract (package.fbs, above `table StepClip`): a property the registry
    does not mark discrete mixes v[i] and v[i+1] at u within frame i, as a tween does; the
    baked track is not held at its frame's sample. (No method an updater calls writes a
    discrete property, Visible or Choice, and a step reaching the node is refused, so a
    bake has no discrete track to hold.)"""
    import json
    import struct

    d = dot("d")
    d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    s = scene(d, timeline=Sequential(Wait(0.3)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    out = subprocess.run([pld_ir, "snapshot", str(ev.package), "--frame", "1", "--steps", "4"], capture_output=True,
                         text=True, check=True)
    steps = json.loads(out.stdout)["overlay"]["steps"]
    xs = [struct.unpack(">f", bytes.fromhex(st["draws"][0]["transform"]["m"][4][4:]))[0] for st in steps]
    a, b = x(ev, "d", 1), x(ev, "d", 2)  # 0.1 and 0.2: the samples of frames 1 and 2
    assert xs == [np.float32(a + (b - a) * u) for u in (0.0, 0.25, 0.5, 0.75)]


# -- a Do whose function edits a mobject ---------------------------------------------------------

def _do_scene(edit):
    """A bake scene (d's updater does not trace) whose timeline edits e between two waits:
    `edit(e)` gives the item."""
    d, e = dot("d"), dot("e")
    d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    return scene(d, e, timeline=Sequential(Wait(0.2), edit(e), Wait(0.2))), e


def test_a_do_that_edits_a_mobject_is_refused_by_name_and_the_timelines_instant_edit_builds(pld_ir, tmp_path):
    """A Do changes Python state; its function moving an object would change that object's base
    from the scene's first frame, so it is refused (BASE_EDIT_AFTER_TIMELINE, whose remedy is
    the edit on the timeline); the same edit as a zero-length play builds and draws from its
    instant."""
    s, _ = _do_scene(lambda e: Do(lambda: e.move_to(C.RIGHT)))
    with pytest.raises(DiagnosticError, match=r"BASE_EDIT_AFTER_TIMELINE: Do\(.*\) at test_bake\.py:\d+ changes the "
                                              r"translation of <Dot key='e'>, the base of a handle the timeline "
                                              r"took; a Do changes only the Python state a bake reads\. Fix: ") as err:
        bake.record(s)
    assert str(err.value).count(" Fix: ") == 1
    s, e = _do_scene(lambda e: e.animate(run_time=0).move_to(C.RIGHT))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [x(ev, "e", k) for k in (0, 1, 2, 3)] == [0.0, 0.0, 1.0, 1.0]


# -- a check that cannot read its frames refuses (the audit of the bake's lookups) --------------

def _unplaceable(monkeypatch, when):
    """`Compiler.solved_frame` raises for what `when` picks, as for an item or interval the
    compile cannot place."""
    from palladion.timeline.compile import Compiler

    real = Compiler.solved_frame

    def solved_frame(self, item, at):
        if when(item) and sys._getframe(1).f_code.co_name == "_frames":  # the bake's checks alone
            raise ValueError("this test's compile places nothing here")
        return real(self, item, at)

    monkeypatch.setattr(Compiler, "solved_frame", solved_frame)


def _interval(x) -> bool:
    from palladion.core import timing as T

    return isinstance(x, T.Interval)


def _site_scene(site):
    d = dot("d")
    if site == "the plays":
        e = dot("e")
        d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
        return scene(d, e, timeline=Sequential(Wait(0.1), FadeIn(e), Wait(0.1))), lambda x: isinstance(x, FadeIn)
    if site == "the hold":
        d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
        return scene(d, timeline=Sequential(Wait(0.1), Indicate(d), Wait(0.1))), _interval
    if site == "the first clip a read meets":
        return scene(d, timeline=Sequential(d.animate(run_time=0.2).shift(C.UP),
                                            AddUpdater(d, bounce_updater(SimpleNamespace(v=1.0))), Wait(0.2))), _interval
    if site == "the clips a first write meets":
        return scene(d, timeline=Sequential(d.animate(run_time=0.2).set_fill(opacity=0.2), AddUpdater(d, fader()),
                                            Wait(0.2))), _interval
    if site == "a Do's frame":
        d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
        return scene(d, timeline=Sequential(Wait(0.1), Do(lambda: None), Wait(0.1))), lambda x: isinstance(x, Do)
    raise AssertionError(site)


@pytest.mark.parametrize("site", ["the plays", "the hold", "the first clip a read meets", "the clips a first write meets",
                                  "a Do's frame"])
def test_a_check_whose_frames_cannot_be_read_refuses_the_scene(pld_ir, monkeypatch, site):
    s, when = _site_scene(site)
    _unplaceable(monkeypatch, when)
    with pytest.raises(UpdaterRefused, match=r"^the bake cannot place .* on the scene's frames \(this test's compile "
                                             r"places nothing here\), so it cannot check what the bake's samples meet "
                                             r"there\.$"):
        bake.record(s)


def test_the_first_sample_check_whose_frames_cannot_be_read_refuses_the_playing_compile(pld_ir, monkeypatch):
    s, when = _site_scene("the clips a first write meets")
    baked(s)
    _unplaceable(monkeypatch, when)
    with pytest.raises(UpdaterRefused, match=r"^the bake cannot place the clip of fill_opacity of Dot\['d'\] at "
                                             r"test_bake\.py:\d+ on the scene's frames"):
        s.to_wire()


def test_an_admission_failure_that_is_not_a_verdict_on_the_updater_is_not_taken_by_the_bake(monkeypatch):
    """Only the trace's and the admission's refusals make a scene bake; anything else raised
    there stands, unbaked."""
    def broken(compiler, handles):
        raise KeyError("this test's admission breaks")

    monkeypatch.setattr(updaters, "_admit", broken)
    d = dot("d")
    d.add_updater(bounce_updater(SimpleNamespace(v=1.0)))
    with pytest.raises(KeyError, match="this test's admission breaks"):
        scene(d, timeline=Sequential(Wait(0.2))).to_wire()
