"""The call on the author's object (M1's page, section 4.1): a baked step calls the real handle
with its own class, members and Python state, and the SDK's primitives journal into one call
context. Each test compares a step's call with the release's (the call Manim makes on the
object itself) or with the refusal it names; a silently different branch would be a wrong
frame. Call-level: no solve, no pld-ir."""

from __future__ import annotations

import functools

import numpy as np
import pytest

from palladion import Dot, ValueTracker, VGroup
from palladion.animation import bake
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject.stepping import CALL
from palladion.theme import constants as C

from .test_bake import dot


def step(h, fn, source=None, dt=None):
    return bake.Builder(source or bake._Working(None)).call(h, [(fn, dt)], 0)


def value(writes, obj, prop="translation"):
    return writes[(id(obj.node), prop)][1]


# -- the eleven routes ------------------------------------------------------------------------------

@pytest.mark.parametrize("verb", ["move_to", "next_to", "match_style"])
def test_leader_as_argument(verb):
    """A method given another object reads that object as the frame has it (the working
    leader), not its base."""
    d, f = dot("leader"), dot("follower")
    w = bake._Working(None)
    w.write(d.node, "translation", (3.0, 1.0, 0.0), 0)
    w.write(d.node, "fill_opacity", (0.25,), 0)
    w.write(d.node, "fill_color", (0.25, 0.5, 0.75), 0)
    got = step(f, lambda m: getattr(m, verb)(d), source=w)
    if verb == "match_style":
        assert value(got, f, "fill_opacity") == (0.25,)
        assert value(got, f, "fill_color") == (0.25, 0.5, 0.75)
    else:
        assert value(got, f) == pytest.approx((3.0 if verb == "move_to" else 3.41, 1.0, 0.0))


def test_member_is_the_same_handle():
    """A member read through the bound list and through the family is the child itself, during
    the call and after it."""
    c = dot("child")
    p = VGroup(c)
    saved = []

    def run(m):
        saved.append(m.submobjects[0])
        m.set_x(1 if saved[0] is c and m.get_family()[1] is c else -1)

    got = step(p, run)
    assert value(got, c)[0] == 1.0
    assert saved[0] is c and p.submobjects[0] is c


@pytest.mark.parametrize("make", [
    lambda d: type("Step", (), {"__call__": lambda self, m: m.set_x(1 if m is d else -1)})(),
    lambda d: functools.partial(lambda k, m: m.set_x(k if m is d else -1), 1),
], ids=["object", "partial"])
def test_callable_instance(make):
    """A callable object, or a partial, gets the object itself."""
    d = dot("d")
    assert value(step(d, make(d)), d)[0] == 1.0


def test_alias_new_and_augmented():
    """An attribute the step sets on the object, and `+=` on it, keep the list the step shares."""
    history = []
    d = dot("d")

    def run(m):
        m.history = history
        history.append(1)
        m.set_x(len(m.history))
        m.history += [2]

    assert value(step(d, run), d)[0] == 1.0
    assert d.history is history and history == [1, 2]


def test_saved_setter_reaches_current_call():
    """A setter the step saved on its first call writes on every call, the call running."""
    d = dot("d")
    saved = []

    def run(m, dt):
        if not saved:
            saved.append(m.set_x)
        saved[0](dt)

    w = bake._Working(None)
    b = bake.Builder(w)
    for k in (1, 2, 3):
        w.frame = k
        got = b.call(d, [(run, float(k))], k)
        assert value(got, d)[0] == k
        w.write(d.node, "translation", value(got, d), k)
    assert saved[0].__self__ is d


def test_author_getattribute():
    class Speed(Dot):
        def __getattribute__(self, name):
            v = super().__getattribute__(name)
            return 2 * v if name == "speed" else v

    d = Speed()
    d.speed = 3
    assert value(step(d, lambda m: m.set_x(m.speed)), d)[0] == 6.0


def test_inherited_getattr_once():
    log = []

    class Parent(Dot):
        def __getattr__(self, name):
            if name == "missing":
                log.append(name)
            raise AttributeError(name)

    class Child(Parent):
        pass

    d = Child()
    step(d, lambda m: m.set_x(getattr(m, "missing", 0)))
    assert log == ["missing"]


@pytest.mark.parametrize("direct", [False, True])
def test_author_setattr_cannot_edit_sdk(direct):
    """A write of the SDK's own state, through the author's `__setattr__` by either delegation,
    is refused by name and undone."""
    class Hook(Dot):
        def __setattr__(self, name, v):
            if direct:
                object.__setattr__(self, name, v)
            else:
                super().__setattr__(name, v)

    d = Hook()
    with pytest.raises(UpdaterRefused, match="sets _z_index on"):
        step(d, lambda m: setattr(m, "_z_index", 3))
    assert d._z_index == 0


# -- no context, journal or cache survives the call ------------------------------------------------

def _sdk_snapshot(handles):
    return {id(h): (dict(vars(h)), dict(vars(h.node)) if h.node is not None else {},
                    dict(h.node.stated_properties()) if h.node is not None else {}) for h in handles}


@pytest.mark.parametrize("abort", [False, True])
def test_original_sdk_state_after_steps_and_exception(abort):
    d, v = dot("d"), ValueTracker(4.0, key="t")
    p = VGroup(d)
    d.node.translation = (1.0, 2.0, 0.0)
    original = _sdk_snapshot([d, p, v])
    points, background, style = d.points.copy(), dict(d._background), dict(p._style)
    w, seen = bake._Working(None), []
    w.write(d.node, "translation", (8.0, 5.0, 0.0), 0)

    def run(m, dt):
        seen.append((m.get_x(), v.get_value()))
        m.shift(C.RIGHT).rotate(0.2).set_opacity(0.2)
        v.increment_value(1.0)
        if abort and dt == 2:
            raise LookupError("abort")

    def loop():
        b = bake.Builder(w)
        for k in (1, 2):
            w.frame = k
            for (_, prop), (n, val) in b.call(p, [(run, k)], k).items():
                w.write(n, prop, val, k)

    if abort:
        with pytest.raises(LookupError, match="abort"):
            loop()
    else:
        loop()
    assert CALL.get() is None
    np.testing.assert_allclose(seen, [(8, 4), (9, 5)])
    for h in (d, p, v):
        fields, node_fields, props = original[id(h)]
        assert vars(h).keys() == fields.keys() and all(vars(h)[k] is x for k, x in fields.items())
        if h.node is not None:
            assert vars(h.node).keys() == node_fields.keys()
            assert all(vars(h.node)[k] is x for k, x in node_fields.items())
            assert dict(h.node.stated_properties()).keys() == props.keys()
    np.testing.assert_array_equal(d.points, points)
    assert d._background == background and p._style == style and v.base == 4.0
    assert p.get_x() == pytest.approx(1.0)


@pytest.mark.parametrize("abort", [False, True])
def test_compile_after_call_keeps_identical_wire(abort):
    from palladion.timeline import Scene, Sequential, Wait

    v = ValueTracker(2.0, key="v")
    d = dot("d")
    p = VGroup(d)
    scene = Scene(fps=10)
    scene.add(p, v)
    scene.timeline = Sequential(Wait(0.5))
    wire = scene.to_wire()

    def edit(m):
        v.set_value(7.0)
        m.rotate(0.5).set_opacity(0.3).shift(C.RIGHT)
        assert v.get_value() == 7.0 and m.submobjects[0] is d
        if abort:
            raise RuntimeError("after writes")

    if abort:
        with pytest.raises(RuntimeError, match="after writes"):
            step(p, edit)
    else:
        got = step(p, edit)
        assert value(got, v, "value") == (7.0, 0.0)
        assert value(got, d, "fill_opacity") == (0.3,)
    assert scene.to_wire() == wire


def test_saved_getter_and_exact_type_now_work():
    """With no stand-in class, `type(m)` is the object's own and a getter saved before the
    timeline reads the call's source."""
    d = dot("d")
    read = d.get_fill_opacity
    w = bake._Working(None)
    w.write(d.node, "fill_opacity", (0.8,), 0)

    def run(m):
        assert type(m) is Dot
        m.set_fill(opacity=read() / 2)

    assert value(step(d, run, source=w), d, "fill_opacity") == (0.4,)


def test_absolute_writes_do_not_query_overwritten_props():
    d = dot("d")
    t = ValueTracker(1.0)

    class Never:
        def read(self, node, prop):
            raise AssertionError(f"unexpected read: {prop}")

    def run(m):
        m.set_fill(opacity=0.5)
        t.set_value(8)
        t.increment_value(m.get_fill_opacity())
        assert t.get_value() == 8.5

    got = step(d, run, source=Never())
    assert value(got, t, "value") == (8.5, 0.0)


def test_stepped_tracker_reads_after_own_write_and_in_next_call():
    t = ValueTracker(4.0, key="v")
    w = bake._Working(None)
    w.write(t.node, "value", (8.0, 0.0), 0)
    seen = []

    def run(m):
        seen.append(m.get_value())
        m += 1.0
        m.increment_value(2.0)
        seen.append(m.value)

    b = bake.Builder(w)
    for k in range(2):
        w.frame = k
        vals = b.call(t, [(run, None)], k)
        w.write(t.node, "value", value(vals, t, "value"), k)
    assert seen == [8.0, 11.0, 11.0, 14.0] and t.base == 4.0


def test_a_trackers_base_read_in_a_step_is_refused_and_get_value_builds():
    t, d = ValueTracker(2.0, key="t"), dot("d")
    with pytest.raises(UpdaterRefused, match=r"reads the base of .* Read get_value\(\) instead"):
        step(d, lambda m: m.set_x(t.base))
    assert value(step(d, lambda m: m.set_x(t.get_value())), d)[0] == 2.0


# -- the latch: the first forbidden operation fails the call -----------------------------------------

class _Unknown(bake._Working):
    """A source that serves nothing of `key`'s node."""

    def __init__(self, key):
        super().__init__(None)
        self.key = key

    def read(self, n, prop):
        return None if n.key == self.key else super().read(n, prop)


def test_a_fetched_value_tested_only_for_its_type_is_a_read():
    d, f = dot("d"), dot("f")
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        step(f, lambda m: m.set_x(1.0 if isinstance(d.get_x(), float) else -1.0), source=_Unknown("d"))


def test_a_skipped_short_circuit_operand_is_not_a_read():
    d, f = dot("d"), dot("f")
    got = step(f, lambda m: m.set_x(1.0 if True or d.get_x() else -1.0), source=_Unknown("d"))
    assert value(got, f)[0] == 1.0


def test_a_caught_refusal_still_fails_the_call():
    d, f = dot("d"), dot("f")

    def run(m):
        try:
            m.move_to(d)
        except Exception:
            m.set_x(-1.0)

    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        step(f, run, source=_Unknown("d"))


def test_a_caught_refusal_of_a_do_still_fails_it():
    from palladion.animation.do import Do

    d = dot("d")
    log = []

    def peek():
        try:
            log.append(d.get_x())
        except Exception:
            log.append(None)

    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        bake.Builder(_Unknown("d")).run_do(Do(peek))


def test_a_do_sees_working_values_but_cannot_change_a_handle():
    from palladion.animation.do import Do

    d = dot("d")
    w = bake._Working(None)
    w.write(d.node, "translation", (7.0, 1.0, 0.0), 0)
    b = bake.Builder(w)
    log = []
    b.run_do(Do(lambda: log.append(d.get_x())))
    assert log == [7.0]
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        b.run_do(Do(lambda: d.shift(C.RIGHT)))
    assert d.get_x() == 0.0


def test_a_change_of_members_in_a_step_is_refused_before_it_changes_them():
    c, e = dot("c"), dot("e")
    p = VGroup(c)
    with pytest.raises(DiagnosticError, match="BAKE_MAKES_MOBJECT"):
        step(p, lambda m: m.add(e))
    assert p.submobjects == [c]
