"""The admission (C3's ruling (a)): an updater builds only where every clause of
`updaters.CLAUSES` holds, decided for every updater of the scene before any other refusal of
an updater, each refusal naming the first clause that fails, facts only.

Three kinds of test: each finding of the read that refuted the floor, refused by the clause
named; per clause, a case none of the deciders' predicates names (each refuses); and the
admitted forms, built and evaluated (`golden.Evaluated`, which needs `pld-ir`), each held to
a release run in `docs/doperpowers/ledgers/2026-12-12-p1-c3-v5-head1-runs/` (`admitted.py`
and `admitted_build.py`)."""

from __future__ import annotations

import functools
import itertools
import math
import re
import sys
import threading
import types
import weakref

import numpy as np
import pytest

from palladion import (Add, AddUpdater, Dot, FadeIn, FadeOut, Indicate, RemoveUpdater, Square, ValueTracker,
                       VGroup)
from palladion.animation import updaters
from palladion.animation.speedmodifier import ChangeSpeed
from palladion.morph.matching import TransformMatchingShapes
from palladion.theme import constants as C
from palladion.timeline import Parallel, Scene, Sequential, Wait
from palladion.timeline.composition import AnimationGroup, Succession

from . import golden
from .updater_seams import classing, emitting, entering, hooks, pending, suspending  # noqa: F401  (fixtures)

FPS = 10


def dot(key, at=(0.0, 0.0, 0.0)):
    d = Dot(at)
    d.node.key = key
    return d


def tracker(key, value=0.0):
    t = ValueTracker(value)
    t.node.key = key
    return t


def scene(*handles, timeline, **kw):
    s = Scene(fps=FPS, **kw)
    s.add(*handles)
    s.timeline = timeline
    return s


def move(m, dt):
    m.shift(C.RIGHT * dt)


def refused(s, clause, facts=""):
    """Builds `s`, which the admission refuses by `clause`, the message naming it and its
    facts matching `facts`."""
    words = rf"clause {clause} \({re.escape(updaters.CLAUSES[clause])}\) fails: "
    with pytest.raises(updaters.Inadmissible, match=rf"^.* is not admitted: {words}{facts}") as got:
        s.to_wire()
    assert got.value.clause == clause
    return got.value


# -- the read's sixteen findings, each refused by the clause it fails first ----------------

def test_s1_a_dt_writer_composed_after_an_absolute_writer_is_clause_5(suspending):
    """Two updaters of one property, the second taking dt, under a hold of the object: each is
    read alone, so the second's dt is never lost to the first's shape."""
    d = dot("d")
    d.add_updater(lambda m: m.set_stroke(width=1))
    d.add_updater(lambda m, dt: m.set_stroke(width=10 * dt))
    refused(scene(d, timeline=Sequential(AnimationGroup(Wait(1), group=d))), 5,
            r"it is stateful \(it takes dt\), and AnimationGroup at .* suspends <Dot key='d'>'s family\.$")


def test_s2_a_cancellation_under_ceil_written_to_another_object_is_clause_1(suspending):
    t, a, b = tracker("t", 3.0), dot("a"), dot("b")
    b.move_to((t.value, 0.0, 0.0))

    def ceil(m):
        x = t.get_value()
        t.set_value(3 + np.ceil(x * 0.1 * 10 - x))

    a.add_updater(ceil)
    refused(scene(a, t, b, timeline=Sequential(FadeIn(a))), 1, r"it writes Tracker\['t'\]'s value")


def test_s2_the_same_cancellation_on_the_carrier_itself_is_stateful_clause_5(suspending):
    """`x * 0.1 * 10 - x` cancels in its coefficients, not in its rounding: under `ceil` the
    previous value is read, so the updater is stateful."""
    t = tracker("t", 3.0)
    t.add_updater(lambda m: m.set_value(3 + np.ceil(m.get_value() * 0.1 * 10 - m.get_value())))
    refused(scene(t, timeline=Sequential(AnimationGroup(Wait(1), group=t))), 5,
            r"it is stateful \(it reads a property it writes\)")


def test_s3_python_state_shared_by_two_carriers_is_clause_3(suspending):
    a, d = dot("a"), dot("d")
    state = [0.0]

    def advance(m, dt):
        state[0] += dt

    a.add_updater(advance)
    d.add_updater(lambda m: m.set_x(state[0]))
    refused(scene(a, d, timeline=Sequential(AnimationGroup(Wait(1), group=d), Wait(1))), 3,
            r"it changes state from call to call")
    assert state == [0.0]


def test_s4_a_follower_of_a_tracker_another_carrier_writes_is_clause_4(suspending):
    d, a, t = dot("d"), dot("a"), tracker("t")
    f = lambda m: m.set_x(t.get_value())  # noqa: E731
    d.add_updater(f)
    a.add_updater(lambda m, dt: t.increment_value(dt))
    tl = Sequential(FadeOut(d, suspend_mobject_updating=False), Wait(1), RemoveUpdater(d, f),
                    FadeIn(d, suspend_mobject_updating=False))
    refused(scene(d, a, t, timeline=tl), 4, r"it reads Tracker\['t'\]'s value, and an updater writes it\.$")


def test_s5_an_implicitly_enrolled_tracker_written_by_another_carrier_is_clause_1(suspending):
    t, a, b = tracker("t"), dot("a"), dot("b")
    b.move_to((t.value, 0.0, 0.0))
    a.add_updater(lambda m, dt: t.increment_value(dt))
    refused(scene(a, b, timeline=Sequential(Indicate(a), Wait(1))), 1, r"it writes Tracker\['t'\]'s value")


def test_s6_an_indirect_read_through_a_bound_object_is_clause_4(suspending):
    """`b`'s place is an expression of `t`, which `t`'s own updater advances: a read of `b` is
    a read of what an updater writes (the bindings' closure)."""
    t, b, d = tracker("t"), dot("b"), dot("d")
    t.add_updater(lambda m, dt: m.increment_value(dt))
    b.move_to((t.value, 0.0, 0.0))
    d.add_updater(lambda m: m.set_x(b.get_x()))
    refused(scene(t, b, d, timeline=Sequential(AnimationGroup(Wait(1), group=d))), 4,
            r"it reads Dot\['b'\]'s \w+, and its value reads Tracker\['t'\], where an updater writes it\.$")


def test_s7_a_group_change_speed_rebuilds_holds_whatever_its_flags_clause_5(suspending):
    d = dot("d")
    d.add_updater(move)
    g = AnimationGroup(Wait(1), group=d)
    g.suspend_mobject_updating = False
    refused(scene(d, timeline=Sequential(ChangeSpeed(g, {0: 1}, suspend_mobject_updating=False))), 5,
            r"it is stateful \(it takes dt\)")


def test_s8_transform_matching_shapes_with_a_captured_write_is_clause_1(suspending):
    a, b = Square(), dot("b")
    a.node.key = "a"
    a.add_updater(lambda m, dt: b.shift(C.RIGHT * dt))
    tms = TransformMatchingShapes(a, Square().shift(C.UP), suspend_mobject_updating=False)
    refused(scene(a, b, timeline=Sequential(tms)), 1, r"it writes Dot\['b'\]'s translation")


def test_s8_transform_matching_shapes_holds_its_source_whatever_its_flag_clause_5(suspending):
    """Manim's `TransformMatchingShapes` is a group, which this SDK builds as one animation:
    it suspends its source whatever its flag."""
    a = Square()
    a.node.key = "a"
    a.add_updater(move)
    tms = TransformMatchingShapes(a, Square().shift(C.UP), suspend_mobject_updating=False)
    refused(scene(a, timeline=Sequential(tms)), 5, r"it is stateful \(it takes dt\), and TransformMatchingShapes at ")


def test_s9_a_collection_with_no_node_writing_another_object_is_clause_1(suspending):
    g, b = VGroup(), dot("b")
    g.add_updater(lambda m, dt: b.shift(C.RIGHT * dt))
    refused(scene(g, b, timeline=Sequential(AnimationGroup(Wait(1), group=g))), 1,
            r"it writes Dot\['b'\]'s translation")


def test_s9_a_collection_with_no_node_is_clause_2(suspending):
    c = dot("c")
    g = VGroup(c)
    g.add_updater(lambda m, dt: m.shift(C.RIGHT * dt))
    refused(scene(g, timeline=Sequential(AnimationGroup(Wait(1), group=g))), 2, r"VGroup\(.*\) has no node")


def test_s10_a_hold_no_read_places_beside_one_it_does_is_clause_5(suspending):
    """Clause 5's second part: a stateless follower under `Indicate(d)`, which V3's read
    places, and under a `Succession` naming `d` inside a group, which it does not: the hold
    the walk finds and the lifecycle read does not cover refuses it."""
    d, t = dot("d"), tracker("t")
    d.add_updater(lambda m: m.set_x(t.get_value()))
    tl = Sequential(Indicate(d), Parallel(AnimationGroup(Succession(Wait(1), group=d)), t.animate.set_value(3)),
                    Wait(1))
    refused(scene(d, t, timeline=tl), 5, r"\w+ at .* names <Dot key='d'> inside a group or a wrapper")


def test_s11_a_collection_writing_an_object_its_attribute_holds_is_clause_1(suspending):
    a, b = dot("a"), dot("b")
    g = VGroup(a)
    g.other = b
    g.add_updater(lambda m: m.other.set_x(1.0))
    refused(scene(g, b, timeline=Sequential(Indicate(g))), 1, r"it writes Dot\['b'\]'s translation .*, outside ")


def test_s12_a_route_aliased_by_another_updater_is_clause_1(suspending):
    a, b = dot("a"), dot("b")

    def place(target, m):
        target.set_x(1.0)

    a.add_updater(lambda m: b)
    a.add_updater(functools.partial(place, b))
    refused(scene(a, b, timeline=Sequential(Indicate(a))), 1, r"it writes Dot\['b'\]'s translation .* through a "
                                                              r"captured name")


def test_s13_a_write_through_a_modules_attribute_is_clause_1(suspending):
    """The object is on no tree the carrier's is until `FadeIn`: every node the build knows
    is compared after the call."""
    a, b = dot("a"), dot("b")
    mod = types.ModuleType("mod")
    mod.target = b
    a.add_updater(lambda m: mod.target.set_x(2.0))
    refused(scene(b, timeline=Sequential(Wait(1), FadeIn(a), Wait(1))), 1, r"it changes Dot\['b'\] on the object "
                                                                           r"itself")


def test_o1_an_iterator_under_a_hold_is_clause_3_and_does_not_move(suspending):
    d, values = dot("d"), iter([1.0, 2.0])
    d.add_updater(lambda m, dt: m.set_x(next(values)))
    refused(scene(d, timeline=Sequential(Indicate(d))), 3, r"it holds values, a list_iterator")
    assert next(values) == 1.0


@pytest.mark.parametrize("form", ["kept state only", "a draw", "an unrebound edit"])
def test_o1_the_other_forms_under_a_hold_are_refused_first_by_the_admission(suspending, form):
    d, e = dot("d"), dot("e")
    history, rng, box = [], np.random.default_rng(1), types.ModuleType("box")
    box.e = e
    fn = {"kept state only": lambda m: history.append(1),
          "a draw": lambda m, dt: m.set_x(rng.normal()),
          "an unrebound edit": lambda m: box.e.set_x(1.0)}[form]
    d.add_updater(fn)
    clause = 1 if form == "an unrebound edit" else 3
    refused(scene(d, e, timeline=Sequential(Indicate(d))), clause)
    assert history == []


def test_o2_a_remedy_of_one_segment_never_precedes_another_updaters_clause(suspending):
    d = dot("d")
    d.add_updater(lambda m: (m.set_x(1.0), d.set_y(1.0)))
    refused(scene(d, timeline=Sequential(Indicate(d), AddUpdater(d, move), Wait(1))), 1, r"it writes Dot\['d'\]'s "
                                                                                          r"translation .* captured")
    d, e, t = dot("d"), dot("e"), tracker("t")
    d.add_updater(lambda m: m.set_x(t.get_value()))
    e.add_updater(lambda m, dt: t.increment_value(dt))
    refused(scene(d, e, t, timeline=Sequential(Indicate(d), Wait(1))), 4)


def test_o3_the_frame_clock_and_placement_refusals_follow_the_admission(suspending):
    d = dot("d")
    d.add_updater(move)
    refused(scene(d, timeline=Sequential(Indicate(d), Wait(1)), frame_clock="manim"), 5)
    d = dot("d")
    refused(scene(d, timeline=Sequential(Indicate(d), Parallel(Wait(1), AddUpdater(d, move)), Wait(1))), 5)


# -- per clause, a case no predicate names ---------------------------------------------------

def test_clause_1_a_write_through_a_weak_reference(suspending):
    d, b = dot("d"), dot("b")
    ref = weakref.ref(b)
    d.add_updater(lambda m: ref().set_x(1.0))
    refused(scene(d, b, timeline=Sequential(Wait(1))), 1, r"it changes Dot\['b'\] on the object itself")


def test_clause_2_an_authors_collection_with_no_node(suspending):
    class Crowd(VGroup):
        pass

    g = Crowd(dot("c"))
    g.add_updater(lambda m: m.set_x(1.0))
    refused(scene(g, timeline=Sequential(Wait(1))), 2, r"Crowd\(.*\) has no node")


class _Table(dict):
    pass


class _Knob:
    x = 1.0


@pytest.mark.parametrize("form", ["a dict subclass", "a class's attribute", "a generator expression",
                                  "a property of an author's object"])
def test_clause_3_state_no_predicate_names(suspending, form):
    class Dial:
        @property
        def x(self):
            return 1.0

    table, gen, dial = _Table(x=1.0), (v for v in (1.0, 2.0)), Dial()
    fn = {"a dict subclass": lambda m: m.set_x(table["x"]),
          "a class's attribute": lambda m: m.set_x(_Knob.x),
          "a generator expression": lambda m: m.set_x(next(gen)),
          "a property of an author's object": lambda m: m.set_x(dial.x)}[form]
    d = dot("d")
    d.add_updater(fn)
    refused(scene(d, timeline=Sequential(Wait(1))), 3, r"it holds ")
    assert next(gen) == 1.0


def test_clause_1_an_attribute_set_on_the_carrier_itself_through_a_weak_reference(suspending):
    """A store on the real handle (`setattr`, which reads no attribute first) is a touch the
    watch sees (`_RealReads.__setattr__`), and the change no view records: clause 1."""
    d = dot("d")
    ref = weakref.ref(d)
    d.add_updater(lambda m: (setattr(ref(), "seen", True), m.set_x(1.0)))
    refused(scene(d, timeline=Sequential(Wait(1))), 1, r"it changes Dot\['d'\] on the object itself")


def test_clause_1_a_touched_object_holding_a_value_no_comparison_reads(suspending):
    """A real handle the step touches is compared by value after the call; one holding a value
    that cannot be read so (a lock: no attributes, and it refuses `__reduce_ex__`) refuses,
    since a change inside it would not show."""
    d = dot("d")
    d.guard = threading.Lock()
    ref = weakref.ref(d)
    d.add_updater(lambda m: (ref().guard, m.set_x(1.0)))
    refused(scene(d, timeline=Sequential(Wait(1))), 1,
            r"it touches Dot\['d'\] on the object itself, which holds lock at it\.guard, a value no comparison reads")


def test_clause_4_a_read_of_a_box_that_holds_what_an_updater_writes(suspending):
    sq, c, d = Square(), dot("c"), dot("d")
    sq.node.key = "sq"
    sq.add(c)
    c.add_updater(move)
    d.add_updater(lambda m: m.next_to(sq, C.UP))
    refused(scene(sq, d, timeline=Sequential(Wait(1))), 4, r"it reads (Dot\['c'\]|\w+\['sq'\])'s \w+, and ")


def test_clause_4_a_chain_of_bindings_to_what_an_updater_writes(suspending):
    t, b, c, d = tracker("t"), dot("b"), dot("c"), dot("d")
    t.add_updater(lambda m, dt: m.increment_value(dt))
    b.move_to((t.value, 0.0, 0.0))
    c.move_to((b.get_x(), 1.0, 0.0))
    d.add_updater(lambda m: m.set_y(c.get_x()))
    refused(scene(t, b, c, d, timeline=Sequential(Wait(1))), 4, r"it reads Dot\['c'\]'s ")


def test_clause_4_read_again_over_the_animations_clips(suspending):
    """`b`'s animation targets `t`, which an updater advances: its clip reads `t`, so a read of
    `b` is refused once the clips are written."""
    t, b, d = tracker("t"), dot("b"), dot("d")
    t.add_updater(lambda m, dt: m.increment_value(dt))
    d.add_updater(lambda m: m.set_y(b.get_x()))
    refused(scene(t, b, d, timeline=Sequential(b.animate.set_x(t.value), Wait(0.5))), 4, r"it reads Dot\['b'\]'s ")


def test_clause_5_a_partial_that_takes_dt(suspending):
    def step(m, dt, speed):
        m.shift(C.RIGHT * speed * dt)

    d = dot("d")
    d.add_updater(functools.partial(step, speed=2.0))
    refused(scene(d, timeline=Sequential(Indicate(d))), 5, r"it is stateful \(it takes dt\)")


def test_clause_5_a_clamped_read_of_its_own_place(suspending):
    d = dot("d")
    d.add_updater(lambda m: m.set_x(np.minimum(m.get_x() + 0.1, 1.0)))
    refused(scene(d, timeline=Sequential(Indicate(d))), 5, r"it is stateful \(it reads a property it writes\)")


def test_clause_5_a_signature_that_cannot_be_read(suspending):
    d = dot("d")
    d.add_updater(max)  # a builtin: inspect.signature raises, as in Manim's own call
    refused(scene(d, timeline=Sequential(Wait(1))), 5, r"whether it takes dt cannot be read")


def test_clause_6_an_at_on_an_unrelated_item_before_the_holder(suspending):
    d, e = dot("d"), dot("e")
    d.add_updater(lambda m: m.set_x(1.0))
    tl = Sequential(Wait(1).at(0), Parallel(AnimationGroup(Wait(1), group=d), Wait(1)), Wait(1))
    refused(scene(d, e, timeline=tl), 6, r"AnimationGroup at .* suspends <Dot key='d'>'s family, so its writes may be "
                                         r"split around holds, and the timeline carries the \.at of Wait at ")


# -- Manim's dt test, exactly ----------------------------------------------------------------

def test_takes_dt_reads_the_signature_as_manim_does():
    """Manim 0.20.1's `Mobject.update`: `"dt" in inspect.signature(updater).parameters`."""
    def plain(m): ...
    def stepped(m, dt): ...
    def star(m, *args): ...
    def kw(m, **dt): ...
    def late(m, k=1, *, dt=0.1): ...

    class Ball:
        def tick(self, m, dt): ...

    assert [updaters._takes_dt(f) for f in (plain, stepped, star, late)] == [False, True, False, True]
    assert updaters._takes_dt(kw)  # a parameter named dt, whatever its kind
    assert updaters._takes_dt(Ball().tick) and updaters._takes_dt(functools.partial(stepped))
    assert not updaters._takes_dt(functools.partial(lambda m, x: None, x=1))
    with pytest.raises(ValueError):
        updaters._takes_dt(max)


# -- the leaks' detectors (C3's second ruling): one case each, refused --------------------------
def test_c3_a_binding_the_compile_changes_after_the_trace_refuses(suspending):
    """A closure's cell the updater reads, rebound by the author's code the compile runs after
    the trace (a rate function, which the leaves' emit calls on the progress's expression):
    read again at the emit."""
    k = 1.0

    def bump(t):
        nonlocal k
        k = 2.0
        return t

    d, e = dot("d"), dot("e")
    d.add_updater(lambda m: m.set_x(k))
    tl = Sequential(e.animate(rate_func=bump).shift(C.RIGHT), Wait(1))
    refused(scene(d, e, timeline=tl), 3, r"k changed between the trace and the emit")


def test_c3_a_change_inside_a_librarys_constant_shows(suspending, monkeypatch):
    """A library's constant (an object a module of palladion's holds at its top level) that
    the capture passes through as it is, compared after the call by value: a change inside
    the list it holds is state the call keeps (clause 3)."""
    probe = types.ModuleType("palladion._leak_probe")
    probe.__file__ = updaters._PKG + "_leak_probe.py"

    class Box:
        def __init__(self):
            self.items = [1.0]

    Box.__module__ = probe.__name__
    probe.BOX = box = Box()
    monkeypatch.setitem(sys.modules, probe.__name__, probe)
    d = dot("d")
    d.add_updater(lambda m: (box.items.append(1.0), m.set_x(1.0)))
    refused(scene(d, timeline=Sequential(Wait(1))), 3, r"it changes box\.items from call to call")


@pytest.mark.parametrize("form", ["the clock", "the date", "the system's entropy, handed to C code"])
def test_c3_a_draw_or_a_read_of_the_clock_refuses(suspending, form):
    """A read of the clock, of the date, and the system's entropy handed to C code that calls
    it: what no frame can show, clause 3, at the line, before the call."""
    import datetime
    import os
    import time

    fn = {"the clock": lambda m: m.set_x(time.time() % 1.0),
          "the date": lambda m: m.set_x(datetime.datetime.now().microsecond * 1e-6),
          "the system's entropy, handed to C code": lambda m: m.set_x(len(list(map(os.urandom, [1]))))}[form]
    d = dot("d")
    d.add_updater(fn)
    what = {"the clock": r"it calls time\.time", "the date": r"it calls datetime\.now",
            "the system's entropy, handed to C code": r"it hands posix\.urandom to map"}[form]
    refused(scene(d, timeline=Sequential(Wait(1))), 3,
            rf"{what} at test_updater_admission\.py:\d+: a draw or a read of the clock, which no frame can show")


def test_c3_other_c_code_reads_as_given(suspending):
    """C code that is neither a draw nor the clock is read as giving the same value for the
    same arguments (root I1): a key handed to `sorted` builds."""
    d = dot("d")
    d.add_updater(lambda m: m.set_x(sorted([2.0, -1.0], key=abs)[0]))
    scene(d, timeline=Sequential(Wait(1))).to_wire()


@pytest.mark.parametrize("form", ["a frozenset's member", "the node's own value", "the handle's own Python value"])
def test_c4_a_read_the_trace_cannot_classify_refuses(suspending, form):
    """A handle the capture does not rebind (a frozenset's member), a node's value read by the
    author's code, and a handle's plain attribute: each read at the compile, not the frame."""
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    held = frozenset([y])
    fn = {"a frozenset's member": lambda m: m.next_to(next(iter(held)), C.UP),
          "the node's own value": lambda m: m.set_x(float(m.node.base("translation")[0]) + 1.0),
          "the handle's own Python value": lambda m: m.set_x(m.radius)}[form]
    x.add_updater(fn)
    what = {"a frozenset's member": r"it reads Dot\['y'\]\.\w+ at .* on the object itself",
            "the node's own value": r"it reads the node behind <Dot key='x'> at .*, the engine's",
            "the handle's own Python value":
                r"it reads <Dot key='x'>\.radius at .*, the handle's own Python value"}[form]
    refused(scene(x, y, timeline=Sequential(y.animate.shift(C.RIGHT), Wait(0.5))), 4, what)


def test_c5_a_class_not_known_as_a_leaf_suspends_whatever_its_flag(suspending):
    """An author's subclass of `FadeIn`, written not to suspend: not a class the walk knows as a
    leaf, so it counts as a group, which suspends its family whatever its flag (clause 5)."""
    class Arrive(FadeIn):
        pass

    d = dot("d")
    d.add_updater(move)
    tl = Sequential(Arrive(d, suspend_mobject_updating=False), Wait(1))
    refused(scene(d, timeline=tl), 5, r"it is stateful \(it takes dt\), and Arrive at .* suspends <Dot key='d'>")
    d = dot("d")
    d.add_updater(move)
    scene(d, timeline=Sequential(FadeIn(d, suspend_mobject_updating=False), Wait(1))).to_wire()


# -- idioms that passed a decider: each refused at its clause, beside a form that builds -------

def test_c1_an_identity_test_outside_any_play_is_refused(suspending):
    """The admission traces the first parameter apart from the captured names (`m is a` is
    False there); outside a play the plan emits the trace with the object itself (True). The
    two must do the same, live play or not: here only the emitted one writes `b`."""
    a, b = dot("a"), dot("b")
    a.add_updater(lambda m, dt: b.shift(C.RIGHT * dt) if m is a else None)
    refused(scene(b, timeline=Sequential(Wait(1), Add(a), Wait(1))), 1,
            r"it does not do the same with <Dot key='a'> itself as its first parameter, as it runs outside a play, "
            r"as with its first parameter apart from the names it captures, as it was admitted: the two traces part "
            r"at test_updater_admission\.py:\d+ \(shift\)\.$")


@pytest.mark.parametrize("form", ["a step through the argument", "an identity test both traces agree on"])
def test_c1_an_updater_that_does_the_same_either_way_builds(suspending, form):
    a, b = dot("a"), dot("b")
    a.add_updater(move if form == "a step through the argument" else
                  lambda m: m.set_x(1.0 if m is not b else 2.0))
    scene(b, timeline=Sequential(Wait(1), Add(a), Wait(1))).to_wire()


def test_c5_a_group_hold_read_only_over_a_shorter_member_is_refused(suspending):
    """The outer group holds `d` from its start, the wait included; the lifecycle read names
    only the later `Indicate`. A member read inside a group covers it only over the group's
    whole span."""
    d = dot("d")
    d.add_updater(lambda m: m.set_x(2))
    refused(scene(d, timeline=Sequential(AnimationGroup(Succession(Wait(1), Indicate(d), group=d)))), 5,
            r"(AnimationGroup|Succession) at .* names <Dot key='d'> inside a group or a wrapper, where the scene's "
            r"lifecycle read does not say whether or over what span it holds")


@pytest.mark.parametrize("member", ["Indicate", "Succession"])
def test_c5_a_group_whose_read_member_spans_it_builds(suspending, member):
    """A member read over the group's whole span covers it."""
    d = dot("d")
    d.add_updater(lambda m: m.move_to(C.ORIGIN + 2 * C.RIGHT))
    inner = Indicate(d) if member == "Indicate" else Succession(Indicate(d), group=d)
    scene(d, timeline=Sequential(AnimationGroup(inner))).to_wire()


def test_c3_a_callable_on_a_handles_attribute_is_met_as_a_captured_value(suspending):
    """Only palladion's own methods are trusted as methods: another callable read from a
    handle's attribute is met as a captured value is, its closure's iterator refused."""
    d = dot("d")
    samples = iter(range(100))
    d.sample = lambda: next(samples)
    d.add_updater(lambda m, dt: m.set_x(m.sample()))
    refused(scene(d, timeline=Sequential(Wait(1))), 3,
            r"it holds samples, a range_iterator, at test_updater_admission\.py:\d+, which a step would advance")
    assert next(samples) == 0


@pytest.mark.parametrize("form", ["a stateless function", "a subclass's method calling super()"])
def test_c3_a_stateless_callable_on_a_handle_builds(suspending, form):
    class Ball(Dot):
        def spot(self):
            return super().get_x() * 0.0 + 0.5

    d = Ball()
    d.node.key = "d"
    if form == "a stateless function":
        d.spot = lambda: 0.5
    d.add_updater(lambda m: m.set_x(m.spot()))
    scene(d, timeline=Sequential(Wait(1))).to_wire()


def test_c3_an_authors_list_of_handles_on_an_attribute_is_refused(suspending):
    d, a, b = dot("d"), dot("a"), dot("b")
    d.targets = [a, b] * 20
    d.add_updater(lambda m, dt: m.move_to(m.targets.pop()))
    refused(scene(d, a, b, timeline=Sequential(Wait(1))), 3,
            r"it holds <Dot key='d'>\.targets, a list holding handles, at .*, Python state that a step or the "
            r"script can change between frames\.$")
    assert len(d.targets) == 40


@pytest.mark.parametrize("form", ["moved to each", "an identity test", "members' views", "a dunder name"])
def test_c3_an_authors_private_list_of_handles_on_an_attribute_is_refused(suspending, form):
    """Held state whatever the attribute's spelling: a leading underscore, or a special-looking
    name set on the handle, is the author's too where palladion's own code sets no such
    attribute (`_sdk_attribute`). Moved to each popped target the read of a real handle refused
    already (clause 4); tested by identity, or holding the object's members, which a private
    attribute holds as views, it built, each frame stepping the trace's one pop."""
    d, a, b = dot("d"), dot("a", (1.0, 0.0, 0.0)), dot("b", (2.0, 0.0, 0.0))
    if form == "members' views":
        d.add(a, b)
    name = "__targets__" if form == "a dunder name" else "_targets"
    setattr(d, name, [a, b] * 20)
    d.add_updater({"moved to each": lambda m, dt: m.move_to(m._targets.pop()),
                   "an identity test": lambda m, dt: m.set_x(1 if m._targets.pop() is a else 2),
                   "members' views": lambda m, dt: m._targets.pop().set_y(1.0),
                   "a dunder name": lambda m, dt: m.set_x(1 if m.__targets__.pop() is b else 2)}[form])
    refused(scene(*([d] if form == "members' views" else [d, a, b]), timeline=Sequential(Wait(1))), 3,
            rf"it holds <Dot key='d'>\.{name}, a list holding handles, at .*, Python state that a step or the "
            r"script can change between frames\.$")
    assert len(getattr(d, name)) == 40


@pytest.mark.parametrize("form", ["a tuple", "a handle alone"])
def test_c3_an_identity_test_through_an_authors_private_attribute_is_refused(suspending, form):
    """A private attribute holds a handle outside the object's family as it is, where the
    captured name gives its view: `m._pair[0] is a` never holds in the trace and does in Manim."""
    d, a, b = dot("d"), dot("a", (1.0, 0.0, 0.0)), dot("b", (2.0, 0.0, 0.0))
    if form == "a tuple":
        d._pair = (a, b)
        d.add_updater(lambda m: m.set_x(1 if m._pair[0] is a else 2))
        what = r"<Dot key='d'>\._pair, a tuple holding <Dot key='a'>"
    else:
        d._lead = a
        d.add_updater(lambda m: m.set_x(1 if m._lead is a else 2))
        what = r"<Dot key='d'>\._lead, <Dot key='a'> itself"
    refused(scene(d, a, b, timeline=Sequential(Wait(1))), 3,
            rf"it holds {what}, at test_updater_admission\.py:\d+, which the trace holds as it is, beside its view")


def test_c3_a_private_tuple_of_members_tested_by_identity_draws_the_release(suspending, pld_ir, tmp_path):
    """Members a private attribute holds are views, as `m.submobjects` gives them: the identity
    holds as in Manim. The family's box is centred on x = 0, so the true branch (`set_x(1)`)
    moves `d` by 1 and holds it there, and the false branch (`set_x(2)`), which a real handle
    in the tuple would take, by 2."""
    d, a, b = dot("d"), dot("a", (-1.0, 0.0, 0.0)), dot("b", (1.0, 0.0, 0.0))
    d.add(a, b)
    d._pair = (a, b)
    d.add_updater(lambda m: m.set_x(1 if m._pair[0] is m.submobjects[0] else 2))
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    assert [x_of(ev, "d", k) for k in range(1, FPS + 1)] == pytest.approx([1.0] * FPS, abs=1e-12)


def test_c3_the_views_own_bookkeeping_builds(suspending):
    d = dot("d")
    d.add(dot("e"))
    d.add_updater(lambda m: m.set_x(len(m._submobjects)))
    scene(d, timeline=Sequential(Wait(1))).to_wire()


def test_c3_held_state_read_only_by_the_emitted_trace_is_refused(suspending):
    """Only the trace with the first parameter the object itself, as the plan emits it, reads
    the author's list (`m is d`): it is held state there as in the admitted trace."""
    d, a, b = dot("d"), dot("a", (1.0, 0.0, 0.0)), dot("b", (2.0, 0.0, 0.0))
    d.targets = [a, b] * 20
    d.add_updater(lambda m, dt: m.move_to(m.targets.pop() if m is d else b))
    refused(scene(d, a, b, timeline=Sequential(Wait(1))), 3,
            r"it holds <Dot key='d'>\.targets, a list holding handles, at .*, Python state that a step or the "
            r"script can change between frames\.$")
    assert len(d.targets) == 40


def test_c3_a_tuple_read_only_by_the_emitted_trace_builds(suspending):
    d, a, b = dot("d"), dot("a", (1.0, 0.0, 0.0)), dot("b", (2.0, 0.0, 0.0))
    d.pair = (b, a)
    d.add_updater(lambda m, dt: m.move_to(m.pair[0] if m is d else b))
    scene(d, a, b, timeline=Sequential(Wait(1))).to_wire()


@pytest.mark.parametrize("form", ["submobjects", "indexing", "an author's tuple"])
def test_c3_members_and_a_tuple_of_handles_build(suspending, form):
    a, c, b = dot("a"), dot("c"), dot("b")
    a.add(c)
    a.pair = (b, c)
    fn = {"submobjects": lambda m: m.submobjects[0].set_x(1.0),
          "indexing": lambda m: m[0].set_x(1.0),
          "an author's tuple": lambda m: m.move_to(m.pair[0])}[form]
    a.add_updater(fn)
    scene(a, b, timeline=Sequential(Wait(1))).to_wire()


@pytest.mark.parametrize("method", ["pop", "index"])
def test_c3_a_captured_bound_method_of_a_list_is_refused(suspending, method):
    """Its receiver is what it holds: bound to the trace's copy of the list, so a call that
    changes it changes the copy (state kept), and one that does not is held mutable state;
    the author's list is left as it was either way."""
    d = dot("d")
    held = [1.0, 2.0] * 20
    take = getattr(held, method)
    d.add_updater((lambda m, dt: m.set_x(take())) if method == "pop" else (lambda m, dt: m.set_x(take(2.0))))
    refused(scene(d, timeline=Sequential(Wait(1))), 3,
            r"it changes take from call to call, state kept in Python" if method == "pop" else
            r"it holds take, the index method of a list, at .*, Python state that a step or the script can change")
    assert held == [1.0, 2.0] * 20


def test_c3_a_captured_method_of_a_number_or_a_module_builds(suspending):
    d = dot("d")
    double, root = (2.0).__mul__, math.sqrt
    d.add_updater(lambda m: m.set_x(double(root(0.25))))
    scene(d, timeline=Sequential(Wait(1))).to_wire()


def test_c5_feedback_across_one_carriers_updaters_under_a_hold_is_refused(suspending):
    """Each updater alone is stateless; together, as Manim runs them, the second reads what
    the first writes from what the second wrote: a recurrence, so the family's hold refuses."""
    d = dot("d").set_stroke(opacity=1)
    d.add_updater(lambda m: m.set_fill(opacity=m.get_stroke_opacity() / 2))
    d.add_updater(lambda m: m.set_stroke(opacity=m.get_fill_opacity()))
    refused(scene(d, timeline=Sequential(Wait(1), Indicate(d))), 5,
            r"traced with the updater at .*, in force with it on <Dot key='d'> as Manim runs them together, it is "
            r"stateful \(together they read Dot\['d'\]'s \w+_opacity, which they write\), and Indicate at .* "
            r"suspends <Dot key='d'>'s family\.$")


def test_c5_one_carriers_updaters_without_feedback_build_under_a_hold(suspending):
    d = dot("d").set_stroke(opacity=1)
    d.add_updater(lambda m: m.set_fill(opacity=0.5))
    d.add_updater(lambda m: m.set_stroke(width=2.0))
    scene(d, timeline=Sequential(Wait(1), Indicate(d))).to_wire()


def test_c3_a_handles_attribute_rebound_by_the_compile_is_refused(suspending):
    """A handle's attribute the trace read through a view, rebound by a rate function the
    compile runs after the trace: read again at the emit, a handle by identity."""
    d, a, b = dot("d"), dot("a"), dot("b")
    d.leader = a
    d.add_updater(lambda m: m.set_x(m.leader.get_x()))
    tl = Sequential(a.animate(rate_func=lambda p: setattr(d, "leader", b) or p).shift(C.UP))
    refused(scene(d, a, b, timeline=tl), 3, r"<Dot key='d'>\.leader changed between the trace and the emit")


def test_c3_a_handles_attribute_left_as_it_was_builds(suspending):
    d, a, b = dot("d"), dot("a"), dot("b")
    d.leader = a
    d.add_updater(lambda m: m.set_x(m.leader.get_x()))
    scene(d, a, b, timeline=Sequential(a.animate(rate_func=lambda p: p).shift(C.UP))).to_wire()


@pytest.mark.parametrize("form", ["type", "__class__"])
def test_c4_a_test_of_a_views_class_is_refused(suspending, form):
    """The first parameter is the trace's view of the object, of a class of its own
    (`Dot_View`): a test of its concrete class reads what no frame has."""
    d = dot("d")
    if form == "type":
        d.add_updater(lambda m: m.set_x(1 if type(m).__name__ == "Dot" else 2))
        what = r"the type of <Dot key='d'>"
    else:
        d.add_updater(lambda m: m.set_x(1 if m.__class__.__name__ == "Dot" else 2))
        what = r"<Dot key='d'>\.__class__"
    refused(scene(d, timeline=Sequential(Wait(1))), 4,
            rf"it reads {what} at test_updater_admission\.py:\d+, the class of the trace's view of it \(Dot_View\), "
            r"not Dot")


@pytest.mark.parametrize("form", ["type through map", "isinstance through map", "id as a key", "hash through map",
                                  "type under another name"])
def test_c4_a_class_or_identity_test_passed_as_a_value_is_refused(suspending, form):
    """`map` calls `type` from C, where no call event shows it, on the trace's views
    (`Dot_View`): passed as a value, each of these reads the view's class or identity. Under
    another name it is seen handed to `map`."""
    kind = type
    d = dot("d")
    d.add(dot("e"))
    fn, name = {
        "type through map": (lambda m, dt: m.set_x(1 if Dot in map(type, m.submobjects) else 2), "type"),
        "isinstance through map": (lambda m, dt: m.set_x(1 if all(map(isinstance, m.submobjects, [Dot])) else 2),
                                   "isinstance"),
        "id as a key": (lambda m, dt: m.set_x(len(sorted(m.submobjects, key=id))), "id"),
        "hash through map": (lambda m, dt: m.set_x(len(set(map(hash, m.submobjects)))), "hash"),
        "type under another name": (lambda m, dt: m.set_x(1 if Dot in map(kind, m.submobjects) else 2), "type"),
    }[form]
    d.add_updater(fn)
    refused(scene(d, timeline=Sequential(Wait(1))), 4,
            rf"it reads {name} passed as a value( \(\w+\))? at test_updater_admission\.py:\d+, ")


@pytest.mark.parametrize("form", ["groupby keyed by type", "sorted keyed by type"])
def test_c4_type_as_a_key_written_in_the_updater_is_refused(suspending, form):
    d = dot("d")
    d.add(dot("e"))
    fn = {"groupby keyed by type":
          lambda m, dt: m.set_x(1 if next(itertools.groupby(m.submobjects, key=type))[0] is Dot else 2),
          "sorted keyed by type": lambda m, dt: m.set_x(len(sorted(m.submobjects, key=type)))}[form]
    d.add_updater(fn)
    refused(scene(d, timeline=Sequential(Wait(1))), 4,
            r"it reads type passed as a value at test_updater_admission\.py:\d+, ")


def test_c4_isinstance_in_a_filter_written_in_the_updater_draws_the_release(suspending, pld_ir, tmp_path):
    """`filter` calls the lambda from C; the lambda calls `isinstance` itself, which a view
    answers as the object (its class derives from the object's): x is 1, as in Manim."""
    d = dot("d")
    d.add(dot("e"))
    d.add_updater(lambda m, dt: m.set_x(1 if list(filter(lambda x: isinstance(x, Dot), m.submobjects)) else 2))
    ev = golden.Evaluated(pld_ir, scene(d, timeline=Sequential(Wait(1))), tmp_path)
    assert [x_of(ev, "d", k) for k in range(1, FPS + 1)] == pytest.approx([1.0] * FPS, abs=1e-12)


def test_c4_isinstance_called_on_each_member_builds(suspending):
    d = dot("d")
    d.add(dot("e"))
    d.add_updater(lambda m, dt: m.set_x(1 if all([isinstance(x, Dot) for x in m.submobjects]) else 2))
    scene(d, timeline=Sequential(Wait(1))).to_wire()


def test_c4_isinstance_on_a_view_builds(suspending):
    d = dot("d")
    d.add_updater(lambda m: m.set_x(1 if isinstance(m, Dot) and not isinstance(m, Square) else 2))
    scene(d, timeline=Sequential(Wait(1))).to_wire()


# -- the admitted forms, each held to a release run (`admitted.py`, `admitted_build.py`) ---------

def x_of(ev, key, k):
    return ev.prop(key, "translation", k)[0]


# The release's rows, from `admitted.out` (frame k is the release's at k / 10 s), and the
# engine's: one step a frame. Manim's zero step at the wait's entry (frame 10) is no event
# here, so from frame 10 a step that advances by dt is one step ahead: the named difference.
_RELEASE_STEP = [0.0, 0.1, 0.2, 0.3, 0.4, 0.5, 0.6, 0.7, 0.8, 0.9, 0.9, 1.0, 1.1, 1.2, 1.3]
_RELEASE_Y = [-2.0, -1.9886, -1.9587, -1.8860, -1.7342, -1.5, -1.2658, -1.1140, -1.0413, -1.0114, -1.0, -1.0,
              -1.0, -1.0, -1.0]


def test_a_follower_next_to_an_animated_object_builds(emitting, pld_ir, tmp_path):
    """Equal to the release from frame 1 (four decimals, as `admitted.out` prints them); frame
    0 is the named first-frame difference: the engine shows the first write one frame after
    the attachment (x as placed, 0.0), the release on the attachment's frame (-2.0)."""
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x.add_updater(lambda m: m.next_to(y, C.UP))
    ev = golden.Evaluated(pld_ir, scene(x, y, timeline=Sequential(y.animate.shift(C.RIGHT), Wait(0.5))), tmp_path)
    assert x_of(ev, "x", 0) == pytest.approx(0.0, abs=1e-12) and _RELEASE_Y[0] == -2.0
    for k in range(1, 15):
        assert x_of(ev, "x", k) == pytest.approx(_RELEASE_Y[k], abs=5e-5)


@pytest.mark.parametrize("form", ["a step on its own object", "a tracker incrementing itself"])
def test_a_dt_step_with_no_suspender_builds_one_step_ahead_from_the_waits_entry(emitting, pld_ir, tmp_path, form):
    """Equal to the release through frame 9; from frame 10, the wait's entry, the engine is one
    step ahead (1.0 against the release's 0.9 there): Manim steps by zero at a play's first
    frame, which the engine's meaning (one step a frame, zero steps no event) does not write."""
    if form == "a step on its own object":
        x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
        x.add_updater(move)
        ev = golden.Evaluated(pld_ir, scene(x, y, timeline=Sequential(y.animate.shift(C.RIGHT), Wait(0.5))),
                              tmp_path)
        got = [x_of(ev, "x", k) for k in range(15)]
    else:
        t = tracker("t")
        t.add_updater(lambda m, dt: m.increment_value(dt))
        ev = golden.Evaluated(pld_ir, scene(t, timeline=Sequential(Wait(1), Wait(0.5))), tmp_path)
        got = [ev.prop("t", "value", k)[0] for k in range(15)]
    assert got[:10] == pytest.approx(_RELEASE_STEP[:10], abs=1e-9)
    assert got[10] == pytest.approx(1.0, abs=1e-9) and _RELEASE_STEP[10] == 0.9
    assert [g - r for g, r in zip(got[10:], _RELEASE_STEP[10:])] == pytest.approx([0.1] * 5, abs=1e-9)


@pytest.mark.parametrize("form", ["a step on its own object", "a tracker incrementing itself"])
def test_under_manims_frame_clock_the_dt_forms_are_refused(emitting, form):
    """`Scene(frame_clock="manim")` refuses every run of a traced updater by name
    (`manimsteps.refuse`): this build draws no updater call on that clock yet."""
    if form == "a step on its own object":
        x = dot("x")
        x.add_updater(move)
        s = scene(x, timeline=Sequential(Wait(1), Wait(0.5)), frame_clock="manim")
    else:
        t = tracker("t")
        t.add_updater(lambda m, dt: m.increment_value(dt))
        s = scene(t, timeline=Sequential(Wait(1), Wait(0.5)), frame_clock="manim")
    with pytest.raises(updaters.UpdaterRefused, match=r"runs on Manim's frame clock \(frame_clock='manim'\), where "
                                                      r"Manim calls it \d+ times, .* does not yet draw an updater's "
                                                      r"calls on that clock\. Build the scene on the exact clock"):
        s.to_wire()


def test_a_tracker_copying_another_no_updater_writes_builds(emitting, pld_ir, tmp_path):
    m, t = tracker("m"), tracker("t")
    m.add_updater(lambda mm: mm.set_value(t.get_value()))
    ev = golden.Evaluated(pld_ir, scene(m, t, timeline=Sequential(t.animate.set_value(3.0), Wait(0.5))), tmp_path)
    for k in range(1, 16):
        assert ev.prop("m", "value", k)[0] == pytest.approx(ev.prop("t", "value", k)[0], abs=1e-9)


def test_become_is_not_this_sdks_whatever_the_admission_says(emitting):
    """`m.become(...)` of its own family would pass every clause, but the SDK has no
    `become` (`MANIM_IDIOM`, `palladion.compat.idioms`): it is no admitted form here."""
    from palladion.compat.idioms import IdiomError

    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x.add_updater(lambda m: m.become(Dot(y.get_center() + C.UP)))
    with pytest.raises(IdiomError, match="MANIM_IDIOM"):
        scene(x, y, timeline=Sequential(y.animate.shift(C.RIGHT), Wait(0.5))).to_wire()
