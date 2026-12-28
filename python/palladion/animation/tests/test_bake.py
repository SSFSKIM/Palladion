"""The Python stepped bake's first stage (M1's page, section 1a's stage 1; acceptance by
stage, section 2): an updater the tracer cannot follow, run in Python by the loop (`record`)
and played back from its samples by a second compile (`provide`).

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

from palladion import Add, AddUpdater, AnimationGroup, Dot, FadeIn, Indicate, Square, ValueTracker, VGroup
from palladion.animation import bake, running, updaters
from palladion.animation.do import Do
from palladion.animation.updaters import UpdaterRefused
from palladion.core import UNPLACED
from palladion.expr import time
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear, smooth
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

    source = _Fixed({**{(n, k): v for n in ("d", "e") for k, v in UNPLACED.items()},
                     ("d", "translation"): (5.0, 0.0, 0.0), ("e", "translation"): (-3.0, 0.0, 0.0)})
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
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as e:
        bake.Builder(source).call(d, [(step, 0.1)], 0)
    msg = str(e.value)
    # the updater and its line, the value as it is read, and what it reads
    assert "the updater step at test_bake.py:" in msg and "as a number (bool()) while it steps, which reads " in msg
    assert "of Dot['d'], a value another clip animates before or within the bake's window" in msg


def test_a_concrete_read_inside_an_sdk_method_the_step_calls_is_the_bakes_refusal():
    """Root I1's refusal raised inside SDK code the step calls (a colour's opacity takes
    float() of what it is given) escapes the step: at the step's boundary it is the bake's refusal,
    chained from root I1's."""
    from palladion.theme.colors import ManimColor

    d = dot("d")
    red = ManimColor("#ff0000")

    def tint(m):
        m.set_fill(red.opacity(m.get_x()))

    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as e:
        bake.Builder(_Fixed({})).call(d, [(tint, None)], 0)
    msg = str(e.value)
    assert "the updater tint at test_bake.py:" in msg and ", in code it calls, while it steps, which reads " in msg
    assert "of Dot['d'], a value another clip animates before or within the bake's window" in msg
    assert isinstance(e.value.__cause__, DiagnosticError) and e.value.__cause__.code == "TIME_VARYING_READ"


# SDK code that catches one of root I1's refusals and lets another escape, compiled under a
# file name inside the package so the bake reads it as the SDK's (`updaters._internal`)
_CATCH_THEN_ESCAPE = """
def catch_then_escape(a, b):
    from palladion.ir.diagnostics import DiagnosticError

    try:
        float(a)
    except DiagnosticError:
        pass
    return float(b)
"""


def _sdk_stand_in():
    import os

    import palladion.animation as A

    ns: dict = {}
    exec(compile(_CATCH_THEN_ESCAPE, os.path.join(os.path.dirname(A.__file__), "_sdk_stand_in.py"), "exec"), ns)
    return ns["catch_then_escape"]


def test_the_escaping_refusal_names_the_value_that_escaped_not_one_the_sdk_kept_symbolic():
    from palladion.plot._values import constant

    d = dot("d")

    def step(m):
        constant(m.get_x())  # the SDK's catch of x's refusal: not a constant, kept an expression
        m.set_x(float(m.get_y()))  # y's escapes

    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as e:
        bake.Builder(_Fixed({})).call(d, [(step, None)], 0)
    msg = str(e.value)
    assert "the updater step at test_bake.py:" in msg
    assert "anchor_box[1]" in msg and "anchor_box[0]" not in msg


def test_a_catch_in_code_placed_beside_the_sdk_is_not_the_sdks_and_latches():
    """Which catches are the SDK's is decided by code identity, not by the file a code says it
    comes from: a function compiled under an SDK path that swallows x's refusal still fails the
    call, naming x."""
    d = dot("d")
    sdk = _sdk_stand_in()

    def step(m):
        m.set_x(sdk(m.get_x(), 1.0))  # x's read is swallowed inside; nothing escapes

    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as e:
        bake.Builder(_Fixed({})).call(d, [(step, None)], 0)
    assert "anchor_box[0]" in str(e.value)


def test_a_refusal_the_step_catches_fails_the_call_before_what_escapes_after():
    """The step catches root I1's refusal of x's read inside a colour's opacity, then reads
    a property with clips as a number, which escapes: the caught refusal is the first forbidden
    operation and fails the call (the latch), chained from the one that escaped."""
    from palladion.core.nodes import Tracked
    from palladion.theme.colors import ManimColor

    d, e = dot("d"), dot("e")
    red = ManimColor("#ff0000")
    animated = Tracked(e.node, type(e.node).fill_opacity)  # e's opacity, which a clip writes

    def step(m):
        try:
            red.opacity(m.get_x())
        except DiagnosticError:
            float(animated)

    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as err:
        bake.Builder(_Fixed({})).call(d, [(step, None)], 0)
    msg = str(err.value)
    assert "the updater step at test_bake.py:" in msg and "anchor_box[0]" in msg
    chain, x = [], err.value
    while x is not None:
        chain.append(str(x))
        x = x.__cause__
    assert any("float() of Path.fill_opacity" in c for c in chain[1:])


def test_an_escaping_refusal_inside_the_standard_library_names_the_authors_line():
    import statistics

    d = dot("d")

    def step(m):
        m.set_x(statistics.fmean([m.get_x(), 0.0]))  # math.fsum converts it inside statistics.py

    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as err:
        bake.Builder(_Fixed({})).call(d, [(step, None)], 0)
    msg = str(err.value)
    line = step.__code__.co_firstlineno + 1
    assert f"the updater step at test_bake.py:{line} " in msg and "statistics.py" not in msg


def test_a_property_written_from_a_value_the_source_cannot_give_is_refused_by_name():
    d, e = dot("d"), dot("e", 0.0, 1.0)

    def follow(m):
        m.set_y(e.get_y())  # e's y, which varies: the write carries it

    source = _Fixed({(k, p): v for k in ("d", "e") for p, v in (("rotation", (0.0, 0.0, 0.0, 1.0)),
                                                              ("angle", (0.0,)), ("scale", (1.0, 1.0, 1.0)))})
    source.values[("d", "translation")] = (0.0, 0.0, 0.0)
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as err:
        bake.Builder(source).call(d, [(follow, None)], 0)
    msg = str(err.value)
    assert "the updater follow at test_bake.py:" in msg
    assert "writes translation of Dot['d'] from " in msg and "which reads the anchor box of Dot['e']" in msg


def test_a_lambdas_written_value_refusal_names_its_line_once():
    """A lambda's name already carries its line ("the updater at f.py:15"): the refusal of the
    value it writes does not name the line again."""
    d, e = dot("d"), dot("e", 0.0, 1.0)
    follow = lambda m: m.set_y(e.get_y())  # noqa: E731  # an author's lambda updater
    source = _Fixed({(k, p): v for k in ("d", "e") for p, v in (("rotation", (0.0, 0.0, 0.0, 1.0)),
                                                              ("angle", (0.0,)), ("scale", (1.0, 1.0, 1.0)))})
    source.values[("d", "translation")] = (0.0, 0.0, 0.0)
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as err:
        bake.Builder(source).call(d, [(follow, None)], 0)
    msg = str(err.value).split("BAKE_ANIMATED_READ: ", 1)[1]
    assert msg.startswith("the updater at test_bake.py:") and msg.count(" at test_bake.py:") == 1


def test_a_concrete_read_in_an_updater_that_traces_keeps_root_i1s_refusal(pld_ir):
    """Outside a bake (the admission's own run of the updater) a concrete use of a value
    that varies with time is root I1's `TIME_VARYING_READ`, as it was."""
    d = dot("d")

    def step(m, dt):
        if m.get_x() > 0:
            m.shift(C.RIGHT * dt)

    d.add_updater(step)
    s = scene(d, timeline=Sequential(Wait(0.3)))
    with bake._withheld(), pytest.raises(Exception, match="TIME_VARYING_READ: bool\\(\\) of a value that varies "
                                                          "with time"):
        s.to_wire()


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


def test_a_turn_given_as_a_matrix_bakes_as_the_turn_and_a_lean_leans_on(pld_ir, tmp_path):
    turns = []  # Python state, so the updater bakes

    def film(edit):
        d = Square(0.5)
        d.node.key = "d"
        d.shift(C.RIGHT).add_updater(edit)
        s = scene(d, timeline=Sequential(Wait(0.5)))
        baked(s)
        return s

    def matrix(m, dt):
        turns.append(dt)
        m.apply_matrix([[math.cos(.1), -math.sin(.1)], [math.sin(.1), math.cos(.1)]], about_point=C.UP)

    def said(m, dt):
        turns.append(dt)
        m.rotate(.1, about_point=C.UP)

    def leans(m, dt):
        turns.append(dt)
        m.apply_matrix([[1, .1], [0, 1]])

    a, b = (golden.Evaluated(pld_ir, film(f), tmp_path, f.__name__) for f in (matrix, said))
    for k in range(6):
        np.testing.assert_allclose(a.points("d", k), b.points("d", k), atol=1e-9)
    ev = golden.Evaluated(pld_ir, film(leans), tmp_path, "leans")
    for k in range(5):
        np.testing.assert_allclose(ev.points("d", k + 1)[:, :2], ev.points("d", k)[:, :2] @ [[1, 0], [.1, 1]], atol=1e-9)


# -- acceptance 5: a time-varying read raises -----------------------------------------------------

def test_a_step_reading_an_animated_property_raises_at_its_line(pld_ir):
    d, e = dot("d"), dot("e", 0.0, 1.0)

    def follow(m, dt):
        if e.get_x() > 0.5:  # e's position, which a play writes
            m.shift(C.RIGHT * dt)

    d.add_updater(follow)
    s = scene(d, e, timeline=Sequential(e.animate.shift(C.RIGHT), Wait(0.3)))
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ") as err:
        bake.record(s)
    msg = str(err.value)
    assert "the updater follow at test_bake.py:" in msg and "as a number (bool()) while it steps" in msg
    assert "which reads " in msg and "of Dot['e']" in msg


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


def test_a_step_that_reorders_members_is_refused_and_a_hidden_copy_in_front_builds(pld_ir, tmp_path):
    """A reorder changes the members (`BAKE_MAKES_MOBJECT`). The remedy its fix names: a copy of
    the member to come in front, made after the others (so drawn over them) and hidden, which
    the step shows as it hides the member."""
    a, b = dot("a"), dot("b", 0.1)
    g = VGroup(a, b)
    st = SimpleNamespace(n=0)

    def reorder(m, dt):
        st.n += 1
        if st.n == 3:
            g.submobjects = list(reversed(g.submobjects))

    a.add_updater(reorder)
    s = scene(g, timeline=Sequential(Wait(0.5)))
    with pytest.raises(DiagnosticError, match="BAKE_MAKES_MOBJECT") as e:
        bake.record(s)
    assert "changes the members of" in str(e.value)
    # the fix as the registry renders it names the remedy built below
    assert ("Fix: Make the objects before the timeline, as many as the step ever shows at once, and show or hide "
            "them in the step. To bring a member in front of others, make a copy of it after them before the "
            "timeline (drawn over them), hidden, and in the step show the copy and hide the member.") in str(e.value)
    a, b, front = dot("a"), dot("b", 0.1), dot("front")
    front.set_fill(opacity=0.0)
    g = VGroup(a, b, front)
    st = SimpleNamespace(n=0)

    def to_front(m, dt):
        st.n += 1
        if st.n == 3:
            m.set_fill(opacity=0.0)
            front.set_fill(opacity=1.0)

    a.add_updater(to_front)
    s = scene(g, timeline=Sequential(Wait(0.5)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [ev.prop("a", "fill_opacity", k)[0] for k in range(6)] == [1.0, 1.0, 0.0, 0.0, 0.0, 0.0]
    assert [ev.prop("front", "fill_opacity", k)[0] for k in range(6)] == [0.0, 0.0, 1.0, 1.0, 1.0, 1.0]


def test_an_unseeded_generator_in_a_step_builds_and_draws_the_same_each_build(pld_ir, tmp_path):
    """A generator made in a step with no seed draws the bake's entropy stream (`entropy`): the
    scene builds, its samples are the same in every build of it, and they move frame to frame."""

    def jitter(m, dt):
        m.shift(C.RIGHT * random.Random().random() * dt + C.UP * np.random.default_rng().random() * dt)

    def make():
        d = dot("d")
        d.add_updater(jitter)
        return scene(d, timeline=Sequential(Wait(0.3)))

    first = bake.record(make())
    assert bake.record(make()) == first
    steps = [round(b[0] - a[0], 9) for t in first.tracks for a, b in zip(t.values, t.values[1:])]
    assert len(set(steps)) > 2  # the draws differ frame to frame
    s = make()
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


def test_a_captured_write_of_the_object_under_an_indicate_is_the_holds_refusal(pld_ir):
    """The object's own updater writes the object through a captured name: the argument is
    the object itself (`m is x`, as Manim's call outside a play gives it), so the write is
    the call's own, and under a live `Indicate` the hold's refusal stands, from the play's
    first frame."""
    x = dot("x")
    x.add_updater(lambda m: x.set_x(1.0))
    s = scene(x, timeline=Sequential(Wait(0.2), Indicate(x), Wait(0.2)))
    with pytest.raises(UpdaterRefused, match=r"steps <Dot key='x'> in Python, and Indicate at test_bake\.py:\d+ "
                                             r"suspends it within its window: a bake does not step around a hold "
                                             r"yet\."):
        bake.record(s)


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
    with bake.forced(s), pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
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
    with pytest.raises(UpdaterRefused, match=r"^the updater move at test_bake\.py:\d+ writes translation of "
                                             r"Dot\['d'\] while it steps, which reaches the node behind the object: "
                                             r"the value the compile holds, not the frame's\. Move the object with "
                                             r"move_to\(\) instead\.$"):
        bake.record(s)


def test_a_baked_numeric_track_mixes_its_two_samples_across_a_frames_shutter_steps(pld_ir, tmp_path):
    """The step clip's contract (package.fbs, above `table StepClip`): a property the registry
    does not mark discrete mixes v[i] and v[i+1] at u within frame i, as a tween does; the
    baked track is not held at its frame's sample. Four steps stand in the middles of the
    frame's four quarters. (No method an updater calls writes a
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
    assert xs == [np.float32(a + (b - a) * u) for u in (0.125, 0.375, 0.625, 0.875)]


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


# -- Do (acceptance 9) -----------------------------------------------------------------------------

def _runner(st):
    """A step the tracer refuses (state kept in Python): x moves at st.v per second."""

    def run(m, dt):
        m.shift(C.RIGHT * st.v * dt)

    return run


def test_a_do_changes_the_state_a_bake_reads_at_its_instant(pld_ir, tmp_path):
    """A Do between two waits reverses st.v at frame 3: the frame's own step (the calls before
    the body) runs with the old speed, the steps after it with the new."""
    st = SimpleNamespace(v=1.0)
    d = dot("d")
    d.add_updater(_runner(st))
    s = scene(d, timeline=Sequential(Wait(0.3), Do(setattr, st, "v", -1.0), Wait(0.3)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    want, xv = [], 0.0
    for k in range(7):
        xv += (0.0 if k == 0 else (1.0 if k <= 3 else -1.0)) * DT
        want.append(xv)
    assert [x(ev, "d", k) for k in range(7)] == want


def test_a_do_beside_an_updater_that_traces_bakes_every_updater(pld_ir, tmp_path):
    """Cause (b): a Do and any updater make a bake scene, so an updater that would trace runs
    in the bake (and a Do that writes what it captured is never a silent no-op); its picture
    is Manim's."""
    st = SimpleNamespace(seen=0)
    d = dot("d")
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))  # traces alone
    s = scene(d, timeline=Sequential(Wait(0.2), Do(setattr, st, "seen", 1), Wait(0.2)))
    got = baked(s)
    (t,) = got.tracks
    assert t.prop == "translation" and t.frames == (0, 4)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [x(ev, "d", k) for k in range(5)] == [0.0, DT, 2 * DT, 3 * DT, 4 * DT]
    assert st.seen == 1


def test_a_do_in_a_scene_without_updaters_is_refused_and_its_remedy_builds(pld_ir):
    d = dot("d")
    st = SimpleNamespace(v=0)
    s = scene(d, timeline=Sequential(Wait(0.2), Do(setattr, st, "v", 1), Wait(0.2)))
    with pytest.raises(UpdaterRefused, match=r"^Do\(setattr\) at test_bake\.py:\d+ changes nothing any updater of "
                                             r"this scene reads at build, since the scene has none\. Write the change "
                                             r"as the scene's state before the timeline\.$"):
        s.to_wire()
    st.v = 1  # the remedy: the scene's state before the timeline
    scene(dot("d"), timeline=Sequential(Wait(0.2), Wait(0.2))).to_wire()


@pytest.mark.filterwarnings("ignore:BASE_EDIT_AFTER_ITEM")  # intentional probe after constructing Add
def test_caught_do_insertion_cannot_publish_samples_or_change_the_next_build(pld_ir, tmp_path):
    """A prebuilt Add needs no constructor. Silently appending it after indexing used to
    return samples for a different timeline. Even a bound method saved before recording
    must refuse before taking the Add's handle or changing the children."""
    d, extra = dot("d"), dot("extra")
    d.add_updater(_runner(SimpleNamespace(v=1.0)))
    delayed = Add(extra)
    caught = []
    attempt = True

    def insert():
        if attempt:
            try:
                append(delayed)
            except DiagnosticError as e:
                caught.append(e)

    before, action, after = Wait(0.2), Do(insert), Wait(0.2)
    root = Sequential(before, action, after)
    append = root.add
    s = scene(d, timeline=root)
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE") as err:
        bake.record(s)
    assert caught == [err.value] and "Do(insert)" in str(err.value)
    assert root.items == [before, action, after]
    with pytest.raises(DiagnosticError, match="BAKE_NEEDS_RUNNER"):
        s.to_wire()

    # The refused insertion never took the handle. Author it now and rebuild this very scene.
    attempt = False
    extra.shift(C.RIGHT)
    append(delayed, Wait(0.1))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [ev.visible("extra", k) for k in range(6)] == [False] * 4 + [True, True]
    assert [x(ev, "d", k) for k in range(6)] == pytest.approx([0, .1, .2, .3, .4, .5])


@pytest.mark.parametrize("method", ["play", "wait"])
def test_step_cannot_extend_script_or_rewrite_play_arguments(pld_ir, method):
    s = Scene(fps=FPS)
    append = getattr(s, method)
    delayed = Add(dot("extra"))
    rate = delayed.rate_func

    def step(m, dt):
        m.shift(C.RIGHT * dt)
        if dt:
            if method == "play":
                append(delayed, run_time=2, rate_func=linear)
            else:
                append(1)

    d = dot("d")
    d.add_updater(step)
    s.add(d)
    s.wait(0.2)
    s.play(Do(lambda: None))
    s.wait(0.2)
    items = list(s.timeline.items)
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE") as err:
        bake.record(s)
    assert "step" in str(err.value) and f"Scene.{method}" in str(err.value)
    assert delayed.run_time == 0 and delayed.rate_func is rate
    assert s.timeline.items == items


@pytest.mark.parametrize("edit", [
    lambda s, a: setattr(s, "timeline", a),
    lambda s, a: s.timeline.items.insert(1, a),
    lambda s, a: s.timeline.items[0].until(3),
    lambda s, a: s.timeline.items[0].at(1),
    lambda s, a: a.set_rate_func(smooth),
    lambda s, a: setattr(a, "length", ("fixed", 4)),
    lambda s, a: a.animations.clear(),
    lambda s, a: s.clear(),
    lambda s, a: s.narrate("late", "Too late"),
], ids=["root", "insert", "until", "at", "rate", "length", "members", "scene-list", "narration"])
def test_do_cannot_edit_the_score_through_an_existing_object(pld_ir, edit):
    d = dot("d")
    d.add_updater(_runner(SimpleNamespace(v=1.0)))
    a = AnimationGroup(Wait(0.1))
    before, after = Wait(0.2), Wait(0.2)
    action = Do(lambda: edit(s, a))
    root = Sequential(before, action, after)
    s = scene(d, timeline=root)
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
        bake.record(s)
    assert s.timeline is root and root.items == [before, action, after]
    assert a.run_time == 0.1 and len(a.animations) == 1 and a.rate_func is linear
    assert s.requests == []


def test_a_scene_add_in_a_do_happens_there(pld_ir, tmp_path):
    d, extra = dot("d"), dot("extra")
    d.add_updater(_runner(SimpleNamespace(v=1.0)))
    s = Scene(fps=FPS)
    s.add(d)
    s.timeline = Sequential(Wait(0.2), Do(s.add, extra), Wait(0.2))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    at = round(.2 * FPS)
    assert [ev.drawn(f) for f in (at - 1, at)] == [["d"], ["d", "extra"]]


def test_a_do_cannot_change_defaults_for_the_next_build(pld_ir):
    d = dot("d")
    d.add_updater(_runner(SimpleNamespace(v=1.0)))
    change = Do(Wait.set_default, run_time=7)
    s = scene(d, timeline=Sequential(Wait(0.2), change, Wait(0.2)))
    try:
        with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
            bake.record(s)
        assert Wait().run_time == 1
    finally:
        Wait.set_default()


def test_a_do_that_makes_a_timeline_item_is_refused_and_the_item_on_the_timeline_builds(pld_ir):
    st = SimpleNamespace(v=1.0)
    d, e = dot("d"), dot("e")
    d.add_updater(_runner(st))
    s = scene(d, e, timeline=Sequential(Wait(0.2), Do(lambda: FadeIn(e)), Wait(0.2)))
    with pytest.raises(UpdaterRefused, match=r"^Do\(.*\) at test_bake\.py:\d+ makes a FadeIn while it runs; the "
                                             r"timeline is fixed when the scene is built, and a bake's call or a Do "
                                             r"changes only Python state\. Put the FadeIn on the timeline, between two "
                                             r"children of the scene's root Sequential\.$"):
        bake.record(s)
    d, e = dot("d"), dot("e")
    d.add_updater(_runner(SimpleNamespace(v=1.0)))
    baked(scene(d, e, timeline=Sequential(Wait(0.2), FadeIn(e), Wait(0.2))))


@pytest.mark.parametrize("edit", ["makes", "adds", "removes"])
def test_a_do_that_makes_or_removes_a_mobject_is_refused_and_the_pool_builds(pld_ir, tmp_path, edit):
    """Refusal 4 inside a Do: a package's nodes are fixed. The remedy: the objects made before
    the timeline, shown or hidden by the step from the state the Do sets."""
    st = SimpleNamespace(v=1.0, show=False)
    d, g, e = dot("d"), VGroup(dot("g0")), dot("e")
    d.add_updater(_runner(st))
    fn = {"makes": lambda: Dot(), "adds": lambda: g.add(e), "removes": lambda: g.remove(g[0])}[edit]
    s = scene(d, g, e, timeline=Sequential(Wait(0.2), Do(fn), Wait(0.2)))
    with pytest.raises(DiagnosticError, match=rf"BAKE_MAKES_MOBJECT: .*Do\(.*\) at test_bake\.py:\d+ {edit} "):
        bake.record(s)

    def shown(m, dt):
        m.shift(C.RIGHT * st.v * dt)
        e.set_opacity(1.0 if st.show else 0.0)

    d, e = dot("d"), dot("e")
    d.add_updater(shown)
    s = scene(d, e, timeline=Sequential(Wait(0.2), Do(setattr, st, "show", True), Wait(0.2)))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [ev.prop("e", "fill_opacity", k)[0] for k in range(5)] == [0.0, 0.0, 0.0, 1.0, 1.0]


# -- exports: the tracker form (acceptance 11) -----------------------------------------------------

def test_a_number_kept_in_python_reaches_a_traced_readout_through_a_baked_tracker(pld_ir, tmp_path):
    """The amendment's `gas.momentum` behind a readout: the step keeps the number in Python and
    sets it on a ValueTracker (the native form); the readout, an expression of the tracker
    built once before the timeline, follows the baked samples, equal to Manim's readout at
    every frame."""
    gas = SimpleNamespace(p=0.0, n=0)

    def collide(m, dt):
        gas.n += 1
        gas.p = gas.p + (1.0 if gas.n % 3 else -0.5) * dt
        m.set_value(gas.p)

    vt = ValueTracker(0.0)
    vt.add_updater(collide)
    e = dot("e")
    e.set_x(vt.get_value())  # the readout: traced, never a number in Python
    s = scene(e, vt, timeline=Sequential(Wait(0.5)))
    baked(s)
    want, p = [], 0.0
    for k in range(6):  # Manim's loop: the first call at dt 0, then one a frame
        n = k + 1
        p = p + (1.0 if n % 3 else -0.5) * (0.0 if k == 0 else DT)
        want.append(p)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert [x(ev, "e", k) for k in range(6)] == want


# -- determinism (acceptance 6) --------------------------------------------------------------------

DETERMINISM = textwrap.dedent('''
    import hashlib, random, sys
    import numpy as np
    from types import SimpleNamespace
    sys.path.insert(0, sys.argv[1])
    from palladion.animation import bake
    from palladion.animation.tests.test_bake import dot, scene
    from palladion.theme import constants as C
    from palladion.timeline import Sequential, Wait

    bake.seed_generators("scene:Determinism")  # as a builder run does before the script's first line
    own = random.Random(7)  # the author's own generator, seeded in the script
    d, e, f = dot("d"), dot("e"), dot("f")
    d.add_updater(lambda m, dt: m.shift(C.RIGHT * random.random() * dt))  # the module's generator
    e.add_updater(lambda m, dt: m.shift(C.UP * own.random() * dt))
    # generators made in the step with no seed: the bake's entropy stream serves their seeds
    f.add_updater(lambda m, dt: m.shift(C.RIGHT * np.random.default_rng().random() * dt
                                        + C.UP * random.Random().random() * dt))
    s = scene(d, e, f, timeline=Sequential(Wait(0.5)))
    got = bake.record(s)
    bake.provide(s, got)
    wire = s.to_wire()
    print(hashlib.sha256(wire if isinstance(wire, bytes) else wire.encode()).hexdigest())
    print("tracks")
    print(repr([[v for v in t.values] for t in got.tracks]))
''')


def test_a_bake_scene_builds_to_the_same_bytes_in_two_fresh_processes(pld_ir, tmp_path):
    """Two builder runs, each a fresh interpreter with the same PYTHONHASHSEED: a step that
    draws from the module's generator (seeded from the scene's key) or from generators it makes
    with no seed (the bake's entropy stream) gives the same package bytes, and the author's own
    seeded generator keeps its draws."""
    import os
    from pathlib import Path

    script = tmp_path / "determinism.py"
    script.write_text(DETERMINISM)
    root = str(Path(__file__).resolve().parents[3])
    env = {**os.environ, "PYTHONHASHSEED": "0"}
    runs = [subprocess.run([sys.executable, str(script), root], capture_output=True, text=True, env=env, check=True,
                           cwd=tmp_path).stdout.splitlines() for _ in range(2)]
    assert runs[0][0] == runs[1][0]  # the package's bytes
    tracks = eval(runs[0][2])  # noqa: S307  our own repr of floats
    own = random.Random(7)
    ys, y = [], 0.0
    for k in range(6):  # e's track: the author's draws, one a call, the first at dt 0
        y += own.random() * (0.0 if k == 0 else DT)
        ys.append(y)
    assert any([v[1] for v in t] == ys for t in tracks)


@pytest.mark.parametrize("target", ["scene", "children", "setting", "camera"])
def test_admission_cannot_edit_the_score_even_if_caught(pld_ir, tmp_path, target):
    # No Do to bypass admission. A trace must not edit the script even once, and
    # a caught edit is fatal, not a reason to try the callback again in a bake.
    d = dot("d")
    before, delayed = Wait(.3), Wait(.1)
    root = Sequential(before)
    s = Scene(fps=FPS)
    frame = s.camera.frame
    height = frame.height
    fn, args = {"scene": (s.clear, ()), "children": (root.add, (delayed,)),
                "setting": (setattr, (s, "plane_lines", "manim")), "camera": (frame.scale, (2,))}[target]

    def step(m, dt):
        try:
            fn(*args)
        except DiagnosticError:
            pass
        m.shift(C.RIGHT * dt)

    d.add_updater(step)
    s.add(d)
    s.timeline = root
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
        s.to_wire()
    assert root.items == [before] and s.plane_lines == "lattice" and frame.height == height
    # Admission reads every attachment (even a later-removed one). Take the
    # offending operation out of this callback, then build the very same scene.
    fn, args = abs, (1,)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert x(ev, "d", 3) == pytest.approx(.3)


@pytest.mark.parametrize("edit", [False, True])
def test_a_trace_can_read_but_not_edit_captured_group_timings(pld_ir, tmp_path, edit):
    d = dot("d")
    group = AnimationGroup(Wait(.3))
    timings = group.timings

    def step(m, dt):
        if edit:
            timings.clear()
        m.shift(C.RIGHT * dt * len(timings))

    d.add_updater(step)
    s = Scene(fps=FPS)
    s.add(d)
    s.play(group)
    if edit:
        with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
            s.to_wire()
    else:
        # A captured list still needs a bake under clause 3. Admission's
        # copyability probe is a read and must let that bake proceed.
        baked(s)
        ev = golden.Evaluated(pld_ir, s, tmp_path)
        assert x(ev, "d", 3) == pytest.approx(.3)
    assert len(timings) == 1


@pytest.mark.parametrize("target", ["anchor", "timings", "setting", "animate", "layout"])
def test_a_saved_method_or_alias_cannot_edit_retained_score_values(pld_ir, tmp_path, target):
    from palladion import Flex

    d, a = dot("d"), dot("a")
    d.add_updater(_runner(SimpleNamespace(v=1.0)))
    s = Scene(fps=FPS)
    s.add(d, a)
    first = Wait(.2)
    cut = first.end
    anim = a.animate.set_opacity(.75)
    group = AnimationGroup(anim).at(cut)
    timings = list(group.timings)
    extra = Flex(dot("b")).animate
    action = {"anchor": Do(setattr, cut, "which", "start"), "timings": Do(group.timings.clear),
              "setting": Do(setattr, s, "plane_lines", "manim"), "animate": Do(anim.set_opacity, .25, family=False),
              "layout": Do(extra.add, dot("c"))}[target]
    s.timeline = Sequential(first, action, group)
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
        bake.record(s)
    assert cut.which == "end" and group.timings == timings and s.plane_lines == "lattice"
    s.timeline = Sequential(first, group)
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    assert ev.prop("a", "fill_opacity", 12)[0] == pytest.approx(.75)


@pytest.mark.parametrize("target", ["shape", "theme", "measure"])
def test_a_do_cannot_change_authoring_defaults_for_later_scenes(pld_ir, target):
    from palladion import Theme, current_theme, set_theme
    from palladion.mobject import RecordedBoxes, current_measure_provider, set_measure_provider

    d = dot("d")
    d.add_updater(_runner(SimpleNamespace(v=1.0)))
    theme, provider, width = current_theme(), current_measure_provider(), Dot().width
    action = {"shape": Do(Dot.set_default, radius=2), "theme": Do(set_theme, Theme(frame_height=42)),
              "measure": Do(set_measure_provider, RecordedBoxes({}))}[target]
    try:
        with pytest.raises(DiagnosticError, match="BAKE_EDITS_TIMELINE"):
            bake.record(scene(d, timeline=Sequential(Wait(.2), action, Wait(.2))))
        assert current_theme() is theme and current_measure_provider() is provider and Dot().width == width
    finally:
        Dot.set_default()
        set_theme(theme)
        set_measure_provider(provider)


@pytest.mark.parametrize("read", ["get_fill_opacity", "get_start", "get_x", "node"])
def test_a_python_step_cannot_sample_a_changing_shape(pld_ir, read):
    import palladion as P

    s = P.Scene(fps=10)
    a, probe = P.Line(), P.Dot()

    def step(m, dt):
        if m.get_x() > -10:  # forces a Python bake instead of a trace
            value = a.node.current("fill_opacity") if read == "node" else getattr(a, read)()
            m.set_x(value[0] if read == "get_start" else value)

    probe.add_updater(step)
    s.add(a, probe)
    s.play(P.Transform(a, P.Square(fill_opacity=.7).shift(P.RIGHT)))
    s.wait(.2)
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ.*step.* of <?Line"):
        bake.record(s)


@pytest.mark.parametrize("kind, after", [("Transform", False), ("ReplacementTransform", True),
                                          ("TransformFromCopy", True)])
def test_a_do_reads_only_the_drawing_current_at_its_position(pld_ir, kind, after):
    import palladion as P

    a, target = P.Dot(fill_opacity=.1), P.Dot(fill_opacity=.7)
    probe = dot("probe")
    probe.add_updater(lambda m, dt: m.shift(dt * C.UP))
    sampled = []
    role = target if kind == "TransformFromCopy" else a
    snap = Do(lambda: sampled.append(role.get_fill_opacity()))
    move = getattr(P, kind)(a, target)
    s = scene(a, probe, timeline=Sequential(Wait(.1), *([move, snap] if after else [snap, move]), Wait(.1)))
    if after and kind == "ReplacementTransform":
        with pytest.raises(UpdaterRefused, match="Transform.*outside the step"):
            bake.record(s)
    else:
        bake.record(s)
        assert sampled == [pytest.approx(.7 if after else .1)]


@pytest.mark.parametrize("what", ["a part", "a layer in it", "the layer"])
def test_in_a_turned_layer_it_goes_the_scene_s_way(pld_ir, tmp_path, what):
    """An updater that is baked says where its object goes in the scene, wherever the layer that holds it lies."""
    import palladion as P

    square, ref = P.Square(.4, key="x"), P.Square(1.0, key="ref")
    moved = square if what == "a part" else P.Layer(square)
    layer = (moved if what == "the layer" else P.Layer(moved, ref)).rotate(.6).stretch(2, 0)
    gone = [0.0]

    def on_then_up(m, dt):  # it keeps count, so it is baked
        gone[0] += dt
        m.shift((P.RIGHT if gone[0] < .45 else P.UP) * dt)

    moved.add_updater(on_then_up)
    s = scene(layer, timeline=Wait(1))
    baked(s)
    ev = golden.Evaluated(pld_ir, s, tmp_path)
    at = [ev.points("x", f)[:, :2].mean(0) for f in range(len(ev.frames))]
    np.testing.assert_allclose(at[4] - at[0], (.4, 0), atol=2e-5)
    np.testing.assert_allclose(at[9] - at[4], (0, .5), atol=2e-5)
