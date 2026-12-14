"""Call-level probes; no solver, GPU, daemon, or external release required."""

import math

import numpy as np
import pytest

from palladion import Dot, Group, Square, ValueTracker, VGroup
from palladion.animation import bake
from palladion.animation.updaters import UpdaterRefused
from palladion.ir.diagnostics import DiagnosticError
from palladion.theme import constants as C

from .test_bake import dot


def step(h, fn, *also, source=None):
    with bake._redirected([h, *also]):
        return bake.Builder(source or bake._Working(None)).call(h, [(fn, None)], 0)


def value(writes, obj, prop="translation"):
    return writes[(id(obj.node), prop)][1]


@pytest.mark.parametrize("verb", ["move_to", "next_to", "match_style"])
def test_leader_as_argument(verb):
    d, f = dot("leader"), dot("follower")
    w = bake._Working(None)
    w.write(d.node, "translation", (3., 1., 0.), 0)
    w.write(d.node, "fill_opacity", (.25,), 0)
    w.write(d.node, "fill_color", (.25, .5, .75), 0)
    got = step(f, lambda m: getattr(m, verb)(d), d, source=w)
    if verb == "match_style":
        assert value(got, f, "fill_opacity") == (.25,)
        assert value(got, f, "fill_color") == (.25, .5, .75)
    else:
        assert value(got, f) == pytest.approx((3. if verb == "move_to" else 3.41, 1., 0.))


def test_member_is_the_same_handle():
    c = dot("child")
    p = VGroup(c)
    saved = []

    def run(m):
        saved.append(m.submobjects[0])
        m.set_x(1 if saved[0] is c and m.get_family()[1] is c else -1)

    got = step(p, run)
    assert value(got, c)[0] == 1.
    assert saved[0] is c


def test_callable_instance():
    d = dot("d")

    class Step:
        def __call__(self, m):
            m.set_x(1 if m is d else -1)

    assert value(step(d, Step()), d)[0] == 1.


def test_alias_new_and_augmented():
    history = []
    d = dot("d")

    def run(m):
        m.history = history
        history.append(1)
        m.set_x(len(m.history))
        m.history += [2]

    assert value(step(d, run), d)[0] == 1.
    assert d.history is history and history == [1, 2]


def test_saved_setter_reaches_current_call():
    d = dot("d")
    saved = []

    def run(m, dt):
        if not saved:
            saved.append(m.set_x)
        saved[0](dt)

    w = bake._Working(None)
    b = bake.Builder(w)
    with bake._redirected([d]):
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
    assert value(step(d, lambda m: m.set_x(m.speed)), d)[0] == 6.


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
    class Hook(Dot):
        def __setattr__(self, name, v):
            if direct:
                object.__setattr__(self, name, v)
            else:
                super().__setattr__(name, v)

    d = Hook()
    with pytest.raises(UpdaterRefused, match="_z_index"):
        step(d, lambda m: setattr(m, "_z_index", 3))
    assert d._z_index == 0


# Probe the literal inject/diff proposal on disposable objects, independently of the
# new calling convention. These are the SDK's own base setters, not the bake's.
def test_physical_injection_and_ambiguous_diff():
    d = Square(side_length=2.)
    n = d.node
    n.translation, n.angle, n.scale = (4., 1., 0.), math.pi / 2, (2., 3., 1.)
    n.fill_color, n.fill_opacity = (.2, .3, .4), .6
    np.testing.assert_allclose(d.get_center(), [4, 1, 0])
    assert (d.width, d.height) == pytest.approx((6., 4.))
    assert tuple(d.get_fill_color()) == (.2, .3, .4) and d.get_fill_opacity() == .6
    d.shift(C.RIGHT)
    np.testing.assert_allclose(d.get_center(), [5, 1, 0])
    assert n.base("translation") == (0., 0., 0.)  # folded, not a property diff
    assert n.base("angle") == 0. and n.base("scale") == (1., 1., 1.)
    # At zero scale, infinitely many rotations give exactly the same geometry.
    a, b = dot("a"), dot("b")
    for obj, angle in [(a, .7), (b, .8)]:
        obj.scale(0)
        obj.rotate(angle)
    np.testing.assert_array_equal(a.points, b.points)
    assert a.node.base("angle") == b.node.base("angle") == 0.


def test_symbolic_injection_is_not_general():
    d = dot("d")
    d.node.translation = tuple(d.node.read("translation", i) for i in range(3))
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        float(d.get_x())
    d.shift(C.RIGHT)
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        float(d.get_x())
    s = dot("s")
    with pytest.raises(TypeError, match="control point"):
        s._points = [[s.node.read("angle"), 0., 0.]]
    s.node.angle = s.node.read("angle")
    with pytest.raises(DiagnosticError, match="TIME_VARYING_READ"):
        s.get_center()  # linear_of needs float(angle); not a deferred expression


@pytest.mark.parametrize("kind", ["vm", "group", "vgroup", "tracker", "same-value"])
def test_same_writes_as_view(kind):
    """Relative transforms and paint, including no-ops: diffing values alone loses writes."""
    a, b = dot("a", 1., 0.), dot("b", -2., 1.)
    t = ValueTracker(4., key="t")
    w = bake._Working(None)
    w.write(a.node, "translation", (1., -2., 0.), 0)
    w.write(a.node, "angle", (.2,), 0)
    w.write(a.node, "scale", (2., 2., 2.), 0)
    w.write(b.node, "fill_opacity", (.2,), 0)
    w.write(t.node, "value", (7., 0.), 0)

    def edit(m):
        m.shift(C.RIGHT)
        m.rotate(.5)
        m.scale(1.25)
        m.set_color("#123456")
        m.set_opacity(.7)

    h = {"vm": a, "group": Group(a, b), "vgroup": VGroup(a, b), "tracker": t, "same-value": a}[kind]
    fn = {"tracker": lambda m: m.increment_value(1.), "same-value": lambda m: m.shift(C.ORIGIN)}.get(kind, edit)
    with bake._legacy_redirected([h]):
        old = bake._ViewBuilder(w).call(h, [(fn, None)], 0)
    got = step(h, fn, source=w)
    assert old and got == old


def test_real_points_and_box_of_composed_frame():
    d = Square(side_length=2.)
    w = bake._Working(None)
    for name, v in [("translation", (4., 1., 0.)), ("scale", (2., 3., 1.)), ("angle", (math.pi / 2,)),
                    ("rotation", (0., 0., 1., 0.))]:
        w.write(d.node, name, v, 0)
    p = d.points.copy()

    def run(m):
        np.testing.assert_allclose(m.points, p @ [[0., -2., 0.], [3., 0., 0.], [0., 0., 1.]] + (4., 1., 0.))
        assert (m.width, m.height) == pytest.approx((6., 4.))
        m.shift(C.RIGHT)
        assert m.get_center() == pytest.approx((5., 1., 0.))
        np.testing.assert_allclose(m.points, p @ [[0., -2., 0.], [3., 0., 0.], [0., 0., 1.]] + (5., 1., 0.))

    assert value(step(d, run, source=w), d) == (5., 1., 0.)


def test_animated_source_cannot_leak_through_a_method_or_a_type_probe():
    d, f = dot("d"), dot("f")

    class Unknown(bake._Working):
        def read(self, n, prop):
            return None if n.key == "d" else super().read(n, prop)

    for fn in (lambda m: m.move_to(d), lambda m: m.match_style(d), lambda m: m.set_x(float(d.points[0][0])),
               lambda m: m.set_x(1. if isinstance(d.get_x(), float) else -1.)):
        with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
            step(f, fn, d, source=Unknown(None))


def test_call_position_not_frame_is_read_boundary():
    d, f = dot("d"), dot("f")

    class Position(bake._Working):
        def read(self, n, prop):
            if n.key == "d" and prop == "translation":
                if self.row is None:
                    raise UpdaterRefused("no pinned row: d.translation")
                return self.row, 0., 0.
            if n.key == "d" and prop == "fill_color":
                raise AssertionError("unused colour was requested")
            return super().read(n, prop)

    source = Position(None)
    b = bake.Builder(source)
    follow = lambda m: m.move_to(d)
    for x in (2., 5.):
        source.row = x
        assert value(b.call(f, [(follow, None)], 4), f)[0] == pytest.approx(x)
    source.row = None
    with pytest.raises(UpdaterRefused, match="no pinned row"):
        b.call(f, [(follow, None)], 4)


def test_geometry_edit_refused_before_mutation():
    d = dot("d")
    p = d.points.copy()
    with pytest.raises(UpdaterRefused, match="geometry"):
        step(d, lambda m: m.set_points_as_corners([C.LEFT, C.RIGHT]))
    np.testing.assert_array_equal(d.points, p)


@pytest.mark.parametrize("abort", [False, True])
def test_original_sdk_state_after_steps_and_exception(abort):
    d, v = dot("d"), ValueTracker(4., key="t")
    p = VGroup(d)
    d.node.translation = (1., 2., 0.)
    original = {id(h): (dict(vars(h)), dict(vars(h.node)) if h.node is not None else {},
                        h.node.stated_properties() if h.node is not None else {}) for h in [d, p, v]}
    points, background, style, sheen = d.points.copy(), dict(d._background), dict(p._style), d.sheen_direction.copy()
    w, seen = bake._Working(None), []
    w.write(d.node, "translation", (8., 5., 0.), 0)

    def run(m, dt):
        seen.append((m.get_x(), v.get_value()))
        m.shift(C.RIGHT).rotate(.2).set_opacity(.2)
        v.increment_value(1.)
        if abort and dt == 2:
            raise LookupError("abort")

    def loop():
        b = bake.Builder(w)
        with bake._redirected([p, v]):
            for k in (1, 2):
                w.frame = k
                for (_, prop), (n, val) in b.call(p, [(run, k)], k).items():
                    w.write(n, prop, val, k)

    if abort:
        with pytest.raises(LookupError, match="abort"):
            loop()
    else:
        loop()
    np.testing.assert_allclose(seen, [(8, 4), (9, 5)])
    for h in (d, p, v):
        fields, node_fields, props = original[id(h)]
        assert vars(h).keys() == fields.keys() and all(vars(h)[k] is x for k, x in fields.items())
        if h.node is not None:
            assert vars(h.node).keys() == node_fields.keys() and all(vars(h.node)[k] is x for k, x in node_fields.items())
            assert h.node.stated_properties().keys() == props.keys()
            assert all(h.node.stored(k) is x for k, x in props.items())
    np.testing.assert_array_equal(d.points, points)
    np.testing.assert_array_equal(d.sheen_direction, sheen)
    assert d._background == background and p._style == style and v.base == 4.
    assert p.get_x() == pytest.approx(1.)
    assert value(step(d, lambda m: m.shift(C.RIGHT)), d) == (2., 2., 0.)


@pytest.mark.parametrize("abort", [False, True])
def test_compile_after_call_keeps_identical_wire(abort):
    from palladion.timeline import Scene, Sequential, Wait

    v = ValueTracker(2., key="v")
    d = dot("d")
    p = VGroup(d)
    scene = Scene(fps=10)
    scene.add(p, v)
    scene.timeline = Sequential(Wait(.5))
    wire = scene.to_wire()

    def edit(m):
        v.set_value(7.)
        m.rotate(.5).set_opacity(.3).shift(C.RIGHT)
        assert v.get_value() == 7. and m.submobjects[0] is d
        if abort:
            raise RuntimeError("after writes")

    if abort:
        with pytest.raises(RuntimeError, match="after writes"):
            step(p, edit, v)
    else:
        got = step(p, edit, v)
        assert value(got, v, "value") == (7., 0.)
        assert value(got, d, "fill_opacity") == (.3,)
    assert scene.to_wire() == wire


def test_saved_getter_and_exact_type_now_work():
    """Legacy expects a refusal; no class swap or baked receiver remains to justify it."""
    d = dot("d")
    read = d.get_fill_opacity
    w = bake._Working(None)
    w.write(d.node, "fill_opacity", (.8,), 0)

    def run(m):
        assert type(m) is Dot
        m.set_fill(opacity=read() / 2)

    assert value(step(d, run, source=w), d, "fill_opacity") == (.4,)


def test_absolute_writes_do_not_query_overwritten_props():
    d = dot("d")
    t = ValueTracker(1.)

    class Never:
        def read(self, node, prop):
            raise AssertionError(f"unexpected read: {prop}")

    def run(m):
        m.set_fill(opacity=.5)
        t.set_value(8)
        t.increment_value(m.get_fill_opacity())
        assert t.get_value() == 8.5

    got = step(d, run, t, source=Never())
    assert value(got, t, "value") == (8.5, 0.)


def test_shear_after_earlier_turn_is_not_an_axis_scale():
    d = dot("d")
    w = bake._Working(None)
    w.write(d.node, "angle", (.2,), 0)
    with pytest.raises(UpdaterRefused, match="shear"):
        step(d, lambda m: m.stretch(2., 0), source=w)


def test_node_and_schedule_guards_still_apply():
    d = dot("d")
    with pytest.raises(UpdaterRefused, match="reaches the node behind"):
        step(d, lambda m: d.node)
    with pytest.raises(DiagnosticError, match="BAKE_EDITS_UPDATERS"):
        step(d, lambda m: m.clear_updaters())


def test_do_sees_working_values_but_cannot_change_a_handle():
    from palladion.animation.do import Do

    d = dot("d")
    w = bake._Working(None)
    w.write(d.node, "translation", (7., 1., 0.), 0)
    b = bake.Builder(w)
    log = []
    b.run_do(Do(lambda: log.append(d.get_x())))
    assert log == [7.]
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        b.run_do(Do(lambda: d.shift(C.RIGHT)))
    assert d.get_x() == 0.


def test_real_clip_on_leader_refused():
    from palladion import core

    d, f = dot("d"), dot("f")
    d.node.tween("translation", during=core.Scene().beat(2), to=(7., 0., 0.))
    w = bake._Working(None)
    # The solve itself is C++; inject its frame into M1's cache.
    w._first[(id(d.node), "translation")] = 2
    w.frame = 1
    assert value(step(f, lambda m: m.move_to(d), d, source=w), f) == (0., 0., 0.)
    w.frame = 2
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        step(f, lambda m: m.move_to(d), d, source=w)


def test_stepped_tracker_reads_after_own_write_and_in_next_call():
    t = ValueTracker(4., key="v")
    w = bake._Working(None)
    w.write(t.node, "value", (8., 0.), 0)
    seen = []

    def run(m):
        seen.append(m.get_value())
        m += 1.
        m.increment_value(2.)
        seen.append(m.value)

    b = bake.Builder(w)
    for k in range(2):
        w.frame = k
        vals = b.call(t, [(run, None)], k)
        w.write(t.node, "value", value(vals, t, "value"), k)
    assert seen == [8., 11., 11., 14.] and t.base == 4.


def test_setattr_delegation_of_an_sdk_rotation():
    class Wrapped(Dot):
        def __setattr__(self, name, value):
            super().__setattr__(name, value)

    d = Wrapped()
    assert value(step(d, lambda m: m.rotate(.5)), d, "angle") == (.5,)


def test_clip_in_a_compound_read_cannot_disagree_with_another():
    """Test double for a Y classifier refusing a mixed reach, not a test of Y's table."""
    d, f = dot("d"), dot("f")

    node_id = id(d.node)

    class Position(bake._Working):
        def admit(self, keys):
            if {(node_id, "angle"), (node_id, "translation")} <= {(id(n), p) for n, p in keys}:
                raise UpdaterRefused("d: angle shown, translation left")

    with pytest.raises(UpdaterRefused, match="angle shown, translation left"):
        step(f, lambda m: m.move_to(d), d, source=Position(None))


def test_refused_read_cannot_be_swallowed_by_an_updater():
    d, f = dot("d"), dot("f")

    class Position(bake._Working):
        def read(self, n, prop):
            if n.key == "d":
                raise UpdaterRefused("d: no row")
            return super().read(n, prop)

    def run(m):
        try:
            m.move_to(d)
        except ValueError:
            m.set_x(-1)

    with pytest.raises(UpdaterRefused, match="d: no row"):
        step(f, run, d, source=Position(None))


def test_private_raw_points_cannot_escape_as_a_stale_mutable_array():
    d = dot("d")
    p = d.points.copy()

    def raw(m):
        m._pts[0, 0] = 99.

    with pytest.raises(UpdaterRefused, match="_pts"):
        step(d, raw)
    np.testing.assert_array_equal(d.points, p)


@pytest.mark.parametrize("name", ["z_index", "visible"])
def test_noninterpolated_state_cannot_expose_unserved_base(name):
    d = dot("d")

    class Unknown(bake._Working):
        def read(self, n, prop):
            return None if prop == name else super().read(n, prop)

    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        step(d, lambda m: m.set_x(1. if getattr(m, name) else -1.), source=Unknown(None))


def test_masked_m1_read_cannot_use_base_tracker():
    t, d = ValueTracker(2.), dot("d")

    class Unknown(bake._Working):
        def read(self, n, prop):
            return None if prop == "value" else super().read(n, prop)

    with pytest.raises((DiagnosticError, UpdaterRefused), match="base|BAKE_ANIMATED_READ"):
        step(d, lambda m: m.set_x(t.base), t, source=Unknown(None))
