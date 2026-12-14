"""The emitter's tracer (C3 AD13, V5): an updater run once, at the compile, on views of
what it reaches, each write classed by its path from the first parameter, per written
property of each node (binding: never per function, never by object identity)."""

from __future__ import annotations

import queue

import numpy as np
import pytest

from palladion import Dot, Square, ValueTracker, VGroup
from palladion.animation import updaters
from palladion.animation.updaters import trace
from palladion.theme import constants as C
from palladion.timeline import Scene

DT = 0.1


def _drained(box: queue.SimpleQueue) -> list:
    out = []
    while not box.empty():
        out.append(box.get_nowait())
    return out


def _scene(*handles):
    s = Scene(fps=10)
    s.add(*handles)
    return s


def _key(handle, prop):
    return (id(handle.node), prop)


def test_a_write_through_the_first_parameter_is_the_arguments():
    d = Dot()
    _scene(d)
    t = trace(lambda m, dt: m.shift(C.RIGHT * 4 * dt), d, dt=DT, split=True)
    w = t.writes[_key(d, "translation")]
    assert w.path == "argument" and w.incremental and w.handle is d


def test_the_same_object_through_a_closure_is_a_captured_name():
    d = Dot()
    _scene(d)
    t = trace(lambda m, dt: d.shift(C.RIGHT * 4 * dt), d, dt=DT, split=True)
    assert t.writes[_key(d, "translation")].path == "captured"


def test_outside_a_play_the_first_parameter_and_the_captured_name_are_one_object():
    """Unsplit, a write through the captured name and one through the argument land on one
    view (`m is d`), so their composition is Manim's and no path is told; split, the write is
    told as made both ways (`path` "both", which the admission refuses, clause 1)."""
    d = Dot()
    _scene(d)
    box = queue.SimpleQueue()
    note = box.put  # a probe outside the trace's rebinding (a C object's bound method, not a container's)

    def upd(m, dt):
        note(m is d)
        d.shift(C.RIGHT * dt)
        m.shift(C.UP * dt)

    t = trace(upd, d, dt=DT)
    assert t.writes[_key(d, "translation")].path is None and _drained(box) == [True]
    t = trace(upd, d, dt=DT, split=True)
    assert _drained(box) == [False] and t.writes[_key(d, "translation")].path == "both"


def test_members_and_a_verbs_returned_self_are_the_argument():
    a, b = Dot(), Square()
    g = VGroup(a, b)
    _scene(g)
    t = trace(lambda m: m[1].set_x(2.0).set_y(1.0), g, dt=DT, split=True)
    w = t.writes[_key(b, "translation")]
    assert w.path == "argument" and not w.incremental


def test_a_property_written_both_ways_in_one_call_is_found():
    d = Dot()
    _scene(d)
    t = trace(lambda m, dt: (m.shift(C.RIGHT * dt), d.shift(C.UP * dt)), d, dt=DT, split=True)
    assert t.writes[_key(d, "translation")].path == "both"


def test_another_objects_captured_write_and_its_kind():
    d, lab, inc = Dot(), Dot(), Dot()
    t_ = ValueTracker(0.0)
    _scene(d, lab, inc, t_)

    def upd(m, dt):
        lab.set_x(t_.get_value())
        inc.shift(C.RIGHT * 4 * dt)

    t = trace(upd, d, dt=DT, split=True)
    assert t.writes[_key(lab, "translation")].path == "captured"
    assert not t.writes[_key(lab, "translation")].incremental
    assert t.writes[_key(inc, "translation")].incremental


def test_a_tracker_advanced_and_set():
    t_ = ValueTracker(0.0)
    _scene(t_)
    assert trace(lambda m, dt: m.increment_value(dt), t_, dt=DT).writes[_key(t_, "value")].incremental
    assert not trace(lambda m: m.set_value(3.0), t_, dt=DT).writes[_key(t_, "value")].incremental


def test_the_step_goes_to_a_parameter_named_dt_alone():
    """Manim's `Mobject.update`: `updater(self, dt)` only when a parameter is named `dt`;
    a second parameter of another name keeps its default."""
    d = Dot()
    _scene(d)
    box = queue.SimpleQueue()
    put = box.put  # a probe outside the trace's rebinding
    trace(lambda m, k=7: put(k), d, dt=DT)
    trace(lambda m, dt: put(dt), d, dt=DT)
    assert _drained(box) == [7, DT]


def test_a_bound_method_and_a_staticmethod_bind_their_first_parameter():
    class Ball(Dot):
        speed = 2.0

        def tick(self, m, dt):
            m.shift(C.RIGHT * self.speed * dt)

        @staticmethod
        def drift(self, dt):
            self.shift(C.UP * dt)

    b = Ball()
    _scene(b)
    w = trace(b.tick, b, dt=DT, split=True).writes[_key(b, "translation")]
    assert w.path == "argument"
    w = trace(Ball.drift, b, dt=DT, split=True).writes[_key(b, "translation")]
    assert w.path == "argument"


def test_a_bound_self_and_the_first_parameter_are_one_object_on_the_arguments_path():
    """Manim's copy rebinds a method bound to the object to the copy: under a play that
    copies it, `self` is the first parameter, and so is a parent's `self` reaching it. (The
    admission refuses a method bound to a handle, clause 1: the trace does not tell its two
    routes apart.)"""
    class Ball(Dot):
        def tick(self, m, dt):
            self.shift(C.RIGHT * dt)
            m.shift(C.UP * dt)

    class Pair(VGroup):
        def drive(self, m, dt):
            self[0].shift(C.RIGHT * dt)

    b = Ball()
    _scene(b)
    t = trace(b.tick, b, dt=DT, split=True)
    assert t.writes[_key(b, "translation")].path == "argument"
    d = Dot()
    g = Pair(d)
    _scene(g)
    t = trace(g.drive, d, dt=DT, split=True)
    assert t.writes[_key(d, "translation")].path == "argument"


def test_the_step_is_the_edit_from_the_previous_frame():
    from palladion.core.nodes import Components, StepState
    from palladion.expr import const, param

    d = Dot()
    _scene(d)
    w = trace(lambda m, dt: m.shift(C.RIGHT * 4 * dt), d, dt=DT).writes[_key(d, "translation")]
    s = StepState(Components((const(1.0), const(2.0), const(0.0))), param(5), param(4), param(0))
    out = w.step(s)
    assert [float(x) for x in out] == [1.0 + 4 * DT, 2.0, 0.0]


def test_python_state_between_frames_is_refused_by_the_admission():
    """Clause 3: a number kept in a dict, or in a closure's cell, changed from call to call."""
    from palladion.timeline import Sequential, Wait

    d = Dot()
    st = {"x": 0.0}

    def upd(m, dt):
        st["x"] += 4 * dt
        m.move_to(C.RIGHT * st["x"])

    d.add_updater(upd)
    s = _scene(d)
    s.timeline = Sequential(Wait(0.5))
    with pytest.raises(updaters.Inadmissible, match=r"clause 3 .* it changes st from call to call") as got:
        s.to_wire()
    assert got.value.clause == 3 and st == {"x": 0.0}

    count = 0

    def tick(m):
        nonlocal count
        count += 1

    e = Dot()
    e.add_updater(tick)
    s = _scene(e)
    s.timeline = Sequential(Wait(0.5))
    with pytest.raises(updaters.Inadmissible, match=r"clause 3 .* it changes count from call to call"):
        s.to_wire()


def test_a_captured_trackers_write_traces_and_the_admission_refuses_it():
    """The trace records a write to a tracker the updater captures; the admission refuses it
    (clause 1: a tracker that is not the carrier)."""
    from palladion.timeline import Sequential, Wait

    d = Dot()
    x = ValueTracker(0.0)
    s = _scene(d, x)

    def upd(m, dt):
        x.increment_value(4 * dt)
        m.move_to(C.RIGHT * x.get_value())

    t = trace(upd, d, dt=DT)
    assert set(t.writes) == {_key(x, "value"), _key(d, "translation")}
    d.add_updater(upd)
    s.timeline = Sequential(Wait(0.5))
    with pytest.raises(updaters.Inadmissible, match=r"clause 1 .* through a captured name"):
        s.to_wire()


def test_reads_of_python_state_are_constants():
    d = Dot()
    _scene(d)
    speed = np.array([1.0, 0.0, 0.0])
    t = trace(lambda m, dt: m.shift(speed * dt), d, dt=DT)
    assert _key(d, "translation") in t.writes


def test_a_handle_the_trace_does_not_rebind_is_refused():
    """A node changed through a library's object, which the trace passes through as it is:
    no view records it, and the admission, which compares every node the build knows before
    and after each updater's call, refuses it (clause 1)."""
    from palladion.timeline import Sequential, Wait

    d, e = Dot(), Dot()
    s = _scene(d, e)

    class Box:  # a library's object: its attribute is not rebound
        pass

    Box.__module__ = "numpy"
    box = Box()
    box.target = e

    def far(m):
        box.target.node.translation = (1.0, 0.0, 0.0)

    d.add_updater(far)
    s.timeline = Sequential(Wait(0.5))
    with pytest.raises(updaters.Inadmissible, match=r"clause 1 .* it changes Dot on the object itself") as got:
        s.to_wire()
    assert got.value.clause == 1


@pytest.mark.parametrize("fn, growing", [
    (lambda m, dt: m.set_x(m.get_x() + dt), (True, False, False)),
    (lambda m, dt: m.move_to(m.get_center() + C.RIGHT * dt), (True, False, False)),
    (lambda m, dt: (m.set_x(2.0), m.shift(C.UP * dt)), (False, True, False)),
    (lambda m, dt: m.shift(C.RIGHT * dt), (True, False, False)),
    (lambda m, dt: m.move_to(C.RIGHT * 2), (False, False, False)),
], ids=["set_x of get_x", "move_to of get_center", "set_x then shift", "shift", "move_to"])
def test_a_component_is_incremental_where_its_step_reads_its_own_old_value(fn, growing):
    """Decided from the traced step, not from the methods' names: a component that reads
    its own previous value other than by passing it through unchanged."""
    d = Dot()
    _scene(d)
    w = trace(fn, d, dt=DT).writes[_key(d, "translation")]
    assert w.growing == growing and w.incremental == any(growing)


def test_a_trackers_value_read_and_set_again_is_incremental():
    tr = ValueTracker(0.0)
    _scene(tr)
    w = trace(lambda m, dt: m.set_value(m.get_value() + dt), tr, dt=DT).writes[_key(tr, "value")]
    assert w.incremental and w.growing[0]
