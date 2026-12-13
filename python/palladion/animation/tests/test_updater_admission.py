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
import types
import weakref

import numpy as np
import pytest

from palladion import (AddUpdater, Dot, FadeIn, FadeOut, Indicate, RemoveUpdater, Square, ValueTracker,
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
DT = 1 / FPS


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
    """Builds `s`, which the admission refuses by `clause` (None: the hold no read places),
    the message naming it and its facts matching `facts`."""
    words = (rf"clause {clause} \({updaters.CLAUSES[clause].replace('.', r'\.')}\) fails: " if clause is not None
             else "")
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


def test_s10_a_hold_no_read_places_beside_one_it_does_is_refused(suspending):
    """Not one of the six clauses: a stateless follower under `Indicate(d)`, which V3's read
    places, and under a `Succession` naming `d` inside a group, which it does not: the hold
    the walk finds and no read covers refuses it."""
    d, t = dot("d"), tracker("t")
    d.add_updater(lambda m: m.set_x(t.get_value()))
    tl = Sequential(Indicate(d), Parallel(AnimationGroup(Succession(Wait(1), group=d)), t.animate.set_value(3)),
                    Wait(1))
    refused(scene(d, t, timeline=tl), None, r"\w+ at .* names <Dot key='d'> inside a group or a wrapper")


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


def test_clause_3_an_attribute_set_on_the_carrier_itself(suspending):
    d = dot("d")
    ref = weakref.ref(d)
    d.add_updater(lambda m: (setattr(ref(), "seen", True), m.set_x(1.0)))
    refused(scene(d, timeline=Sequential(Wait(1))), 3, r"it changes Dot\['d'\]\.seen on the object itself")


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


# -- the admitted forms, each held to a release run (`admitted.py`, `admitted_build.py`) ---------

def x_of(ev, key, k):
    return ev.prop(key, "translation", k)[0]


def test_a_follower_next_to_an_animated_object_builds(emitting, pld_ir, tmp_path):
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x.add_updater(lambda m: m.next_to(y, C.UP))
    ev = golden.Evaluated(pld_ir, scene(x, y, timeline=Sequential(y.animate.shift(C.RIGHT), Wait(0.5))), tmp_path)
    for k in range(1, 16):
        assert x_of(ev, "x", k) == pytest.approx(x_of(ev, "y", k) - x_of(ev, "y", 0) - 2.0, abs=1e-9)


def test_a_step_on_its_own_object_with_no_suspender_builds(emitting, pld_ir, tmp_path):
    x, y = dot("x"), dot("y", (-2.0, -1.0, 0.0))
    x.add_updater(move)
    ev = golden.Evaluated(pld_ir, scene(x, y, timeline=Sequential(y.animate.shift(C.RIGHT), Wait(0.5))), tmp_path)
    assert [x_of(ev, "x", k) for k in (0, 5, 15)] == pytest.approx([0.0, 0.5, 1.5], abs=1e-9)


def test_a_tracker_incrementing_itself_builds(emitting, pld_ir, tmp_path):
    t = tracker("t")
    t.add_updater(lambda m, dt: m.increment_value(dt))
    ev = golden.Evaluated(pld_ir, scene(t, timeline=Sequential(Wait(1), Wait(0.5))), tmp_path)
    assert [ev.prop("t", "value", k)[0] for k in (0, 5, 15)] == pytest.approx([0.0, 0.5, 1.5], abs=1e-9)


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
