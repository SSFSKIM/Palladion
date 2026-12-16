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


# -- the node behind: refused by name inside a call (main's narrow form) -------------------------------

class _Moving:
    """The working source, but the nodes of `moving` (and their descendants) are animated: the
    first stage serves none of their properties."""

    def __init__(self, *moving):
        self.working = bake._Working(None)
        self.moving = set()
        for m in moving:
            stack = [m.node]
            while stack:
                n = stack.pop()
                self.moving.add(id(n))
                stack.extend(n.children)

    def read(self, node, prop):
        return None if id(node) in self.moving else self.working.read(node, prop)


def test_a_nodes_property_read_in_a_step_is_refused_by_name_and_its_getter_builds():
    d = dot("d")
    with pytest.raises(UpdaterRefused, match=r"at test_bake_callform\.py:\d+ reads translation "
                                             r"of Dot\['d'\] while it steps, which reaches the node behind the object: "
                                             r"the value the compile holds, not the frame's\. Read the object's "
                                             r"get_center\(\) instead\.$"):
        step(d, lambda m: m.set_x(m.node.translation[0] + 1.0))
    assert value(step(d, lambda m: m.set_x(m.get_center()[0] + 1.0)), d) == pytest.approx((1.0, 0.0, 0.0))


def test_a_nodes_property_write_in_a_step_is_refused_by_name_and_its_setter_builds():
    d = dot("d")

    def poke(m):
        m.node.fill_opacity = 0.3

    with pytest.raises(UpdaterRefused, match=r"writes fill_opacity of Dot\['d'\] while it steps, which reaches the "
                                             r"node behind the object.*Set it with the object's "
                                             r"set_fill\(opacity=\.\.\.\) instead\.$"):
        step(d, poke)
    assert d.node.fill_opacity == 1.0  # refused before the write
    assert value(step(d, lambda m: m.set_fill(opacity=0.3)), d, "fill_opacity") == (0.3,)


def test_a_nodes_base_read_in_a_step_is_refused_by_name_even_where_the_step_catches_it():
    d = dot("d")

    def peek(m):
        try:
            m.node.base("translation")
        except UpdaterRefused:
            pass
        m.set_x(1.0)

    with pytest.raises(UpdaterRefused, match=r"reads the base of translation of Dot\['d'\] while it steps"):
        step(d, peek)


def test_outside_a_call_a_node_reads_writes_and_gives_its_base_as_before():
    d = dot("d")
    d.node.translation = (1.0, 2.0, 0.0)
    assert d.node.translation == (1.0, 2.0, 0.0) and d.node.base("translation") == (1.0, 2.0, 0.0)
    b, c = d.node.base("translation"), d.node.current("translation")
    assert type(b) is type(c) and b == c
    assert d.node.current("angle") == d.node.base("angle") and type(d.node.current("angle")) is float


def test_a_tracker_prints_its_frame_value_in_a_step():
    v = ValueTracker(4.0, key="t")
    seen = []
    w = bake._Working(None)
    w.write(v.node, "value", (7.0,), 0)
    step(v, lambda m: seen.append(repr(m)), source=w)
    assert seen == ["ValueTracker(7.0)"] and repr(v) == "ValueTracker(4.0)"


def test_the_sheen_direction_turns_from_call_to_call_as_manims_and_is_undone_after():
    from palladion.mobject import manim_math as mm

    d = dot("d")
    original = d.sheen_direction
    seen = []

    def turn(m):
        m.rotate(0.5)
        seen.append(m.get_sheen_direction())

    b = bake.Builder(bake._Working(None))
    b.call(d, [(turn, None)], 0)
    b.call(d, [(turn, None)], 1)
    once = mm.rotate_vector(original, 0.5, C.OUT)
    np.testing.assert_allclose(seen, [once, mm.rotate_vector(once, 0.5, C.OUT)])
    assert d.sheen_direction is original


def test_a_member_of_an_owner_reads_its_points_once_through_the_owner():
    """The member's points in the call are in its owner's coordinates, which the owner's
    frame maps to the scene's once (a world read mapped through the owner again doubled it)."""
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner, VMobject

    child = VMobject(key="c").set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    owner = Owner(CoreGroup(key="o"), child)
    owner.node.translation = (2.0, 0.0, 0.0)
    want = child.get_end()
    seen = []
    step(child, lambda m: seen.append(m.get_end()))
    np.testing.assert_allclose(seen[0], want)
    np.testing.assert_allclose(want, (3.0, 1.0, 0.0))


def test_a_member_of_an_owner_moved_in_the_call_then_read_is_refused_by_name():
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner, VMobject

    child = VMobject(key="c").set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    Owner(CoreGroup(key="o"), child)
    with pytest.raises(UpdaterRefused, match=r"reads the points of .*, which .* holds, after it was moved in the "
                                             r"same call"):
        step(child, lambda m: m.shift(C.RIGHT).get_end())


# -- the migrated reads: a still value served, an animated one refused by name -------------------------

def test_c2p_on_still_axes_is_served_in_a_step():
    from palladion import Axes

    ax, d = Axes(x_range=[0, 4, 1], y_range=[0, 4, 1]), dot("d")
    want = ax.c2p(1.0, 2.0)
    got = step(d, lambda m: m.move_to(ax.c2p(1.0, 2.0)))
    assert value(got, d) == pytest.approx(tuple(want))


def test_c2p_on_animated_axes_is_refused_by_name():
    from palladion import Axes

    ax, d = Axes(x_range=[0, 4, 1], y_range=[0, 4, 1]), dot("d")
    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: the updater .*at test_bake_callform\.py"):
        step(d, lambda m: m.move_to(ax.c2p(1.0, 2.0)), source=_Moving(ax))


def test_a_dashed_lines_end_on_a_still_line_is_served_in_a_step():
    from palladion import DashedLine

    line, d = DashedLine(C.LEFT, C.RIGHT), dot("d")
    want = line.get_end()
    assert value(step(d, lambda m: m.move_to(line.get_end())), d) == pytest.approx(tuple(want))


def test_a_dashed_lines_end_on_a_moving_line_is_refused_by_name():
    from palladion import DashedLine

    line, d = DashedLine(C.LEFT, C.RIGHT), dot("d")
    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: the updater .*at test_bake_callform\.py"):
        step(d, lambda m: m.move_to(line.get_end()), source=_Moving(line))


# -- no base-derived cache hit or fill during a call (NumberLine's ends) --------------------------------

def test_a_warmed_endpoint_is_not_served_from_the_cache_in_a_step():
    from palladion import NumberLine
    from palladion.plot import number_line as NL

    line, d = NumberLine(x_range=[0, 4, 1]), dot("d")
    line.get_end()
    line.get_end()  # warmed: the second read is the cache's
    hits = NL.HITS[0]
    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ"):
        step(d, lambda m: m.move_to(line.get_end()), source=_Moving(line))  # the line moves: never the base's
    assert NL.HITS[0] == hits
    assert value(step(d, lambda m: m.move_to(line.get_end())), d) == pytest.approx(tuple(line.get_end()))


def test_a_nested_n2p_in_a_step_fills_no_cache():
    from palladion import NumberLine
    from palladion.plot import number_line as NL

    line, d = NumberLine(x_range=[0, 4, 1]), dot("d")
    want = line.n2p(1.0)
    NL._ENDS.pop(line, None)
    got = step(d, lambda m: m.move_to(line.n2p(line.p2n(line.n2p(1.0)))))
    assert value(got, d) == pytest.approx(tuple(want))
    assert line not in NL._ENDS  # nothing kept from inside the call


def test_an_ordinary_endpoint_after_a_call_reads_and_caches_as_before():
    from palladion import NumberLine
    from palladion.plot import number_line as NL

    line, d = NumberLine(x_range=[0, 4, 1]), dot("d")
    step(d, lambda m: m.move_to(line.get_end()))
    end = line.get_end()
    hits = NL.HITS[0]
    np.testing.assert_allclose(line.get_end(), end)
    assert NL.HITS[0] == hits + 1


# -- the audit: bypasses refused by name before their side effect, in a Do too -------------------------

def test_a_do_that_moves_the_camera_frame_is_refused_before_it_moves():
    from palladion.animation.do import Do
    from palladion.timeline import Scene
    from palladion.timeline.view import frame_of

    s = Scene(fps=30)
    frame = s.camera.frame
    before = frame_of(s)
    with pytest.raises(UpdaterRefused, match=r"^Do\(.*\) at test_bake_callform\.py:\d+ moves the camera's frame "
                                             r"while it runs, which the bake does not record yet"):
        bake.Builder(bake._Working(None)).run_do(Do(lambda: frame.move_to(C.RIGHT)))
    assert frame_of(s) == before


def test_a_step_that_moves_the_camera_frame_is_refused_before_it_moves():
    from palladion.timeline import Scene
    from palladion.timeline.view import frame_of

    s, d = Scene(fps=30), dot("d")
    frame = s.camera.frame
    before = frame_of(s)
    with pytest.raises(UpdaterRefused, match=r"moves the camera's frame while it runs"):
        step(d, lambda m: frame.move_to(m.get_center()))
    assert frame_of(s) == before


def test_a_step_reads_a_still_camera_frame_and_a_moving_one_is_refused_by_name():
    from palladion.timeline import Scene

    s, d = Scene(fps=30), dot("d")
    frame = s.camera.frame
    frame.move_to((1.0, 0.5, 0.0))
    assert value(step(d, lambda m: m.move_to(frame.get_center())), d) == pytest.approx((1.0, 0.5, 0.0))
    g = s.__dict__["_view"]

    class _CameraMoves(_Moving):
        def __init__(self):
            super().__init__()
            self.moving = {id(g)}

    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ"):
        step(d, lambda m: m.move_to(frame.get_center()), source=_CameraMoves())


@pytest.mark.parametrize("write", [lambda m: m._pts.__setitem__((0, 0), 5.0),
                                   lambda m: m.points.__setitem__((0, 0), 12.0)], ids=["own points", "a read's"])
def test_an_item_write_into_points_in_a_step_is_the_points_rows_refusal_before_it_writes(write):
    d = dot("d")
    pts = d._pts.copy()
    with pytest.raises(DiagnosticError, match=r"test_bake_callform\.py:\d+: MANIM_IDIOM: `mob\.points`"):
        step(d, write)
    np.testing.assert_array_equal(d._pts, pts)
    assert d._pts.flags.writeable


def _placed_scene():
    from palladion import Axes, DashedLine, Dot, FadeIn, VMobject
    from palladion.core import Group as CoreGroup
    from palladion.layout import Flex
    from palladion.mobject import Owner
    from palladion.plot.regions import MovingRegion
    from palladion.timeline import Scene, Sequential, Wait

    ax = Axes(x_range=[0, 4, 1], y_range=[0, 4, 1]).shift(C.LEFT * 0.5)
    child = VMobject(key="c").set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    owner = Owner(CoreGroup(key="o"), child)
    owner.node.translation = (2.0, 0.0, 0.0)
    a, b = Dot(key="a").move_to(ax.c2p(1.0, 2.0)), Dot(key="b").move_to(child.get_end())
    s = Scene(fps=30)
    s.camera.frame.move_to((1.0, -0.5, 0.0)).scale(0.5)  # the camera's frame placed, then read
    cam = Dot(key="cam").move_to(s.camera.frame.get_center())
    bound = ValueTracker(2.0, key="bound")
    area = ax.get_area(ax.plot(lambda x: x), x_range=(0, bound.value), color="#3366ff")  # a region's paint
    assert isinstance(area, MovingRegion)  # the varying bound's class, whose paint is `MovingRegion._get_paint`'s
    area.node.fill_color = tuple(c + 0.0 * bound.value for c in area.node.base("fill_color"))  # read at its base
    paint = Dot(key="paint").set_fill(color=area.get_fill_color())
    dashed = DashedLine(C.LEFT, C.RIGHT, key="dl")  # dash pieces, under an offset
    dashed.node.dash_offset = 0.25
    dash_end = Dot(key="dend").move_to(dashed.get_end())
    item = Dot(key="item")
    row = Flex(Dot(key="first"), item, key="row").shift(C.DOWN)
    row.layout(gap=0.5)
    slot = Dot(key="slot").move_to(item.get_center())  # a layout item's box, at its measured slot
    s.add(ax, owner, a, b, cam, area, paint, dashed, dash_end, row, slot, bound)
    s.timeline = Sequential(FadeIn(a, run_time=0.2), Wait(0.1))
    return s


class _Slots:
    """A measure provider for the fixture's row: item i's box is [i, i + 1] x [0, 1], its
    origin at (i, 0)."""

    def __new__(cls):
        from palladion.layout.measure import RecordedLayout

        class Slots(RecordedLayout):
            def layout_boxes(self, request):
                self.asked.append(request)
                return [(i, 0, i + 1, 1, i, 0, 0) for i in range(len(request.nodes))]

        return Slots()


def test_outside_a_call_the_migrated_reads_leave_the_wire_byte_equal(monkeypatch):
    """A scene placed through `c2p`, an owner member's points, the camera's frame, a moving
    region's paint, a dashed line's dashes under an offset and a layout item's measured slot
    compiles to the same bytes with `Node.current` as with the base reads it replaced."""
    from palladion.core.nodes import Node
    from palladion.mobject import using_measure_provider

    with using_measure_provider(_Slots()) as p:
        after = _placed_scene().to_wire()
        assert p.asked  # the slot read asked the layout
        monkeypatch.setattr(Node, "current", Node.base)
        before = _placed_scene().to_wire()
    assert after == before


def test_a_step_reading_a_moving_regions_paint_is_served():
    """A region whose bound varies (`MovingRegion`) reads its paint through `Node.current` in a
    step: served, where the base read it made before was refused by the node guard."""
    from palladion import Axes
    from palladion.core import Tracker
    from palladion.plot.regions import MovingRegion

    ax, d, e = Axes(), dot("d"), dot("e")
    bound = Tracker().read("value")
    area = ax.get_area(ax.plot(lambda x: x), x_range=(0, bound), color="#3366ff")
    assert isinstance(area, MovingRegion)
    e.set_fill(color=area.get_fill_color())
    got = step(d, lambda m: m.set_fill(color=area.get_fill_color()))
    assert value(got, d, "fill_color") == pytest.approx(tuple(e.node.base("fill_color")))


# -- the guard's count (`core.nodes._ANY`): a hint, the ContextVar the rule ----------------------------

@pytest.fixture(params=["counted", "always checked"])
def guard_mode(request, monkeypatch):
    """The guard with the bake's counts, and as it is without them (every access takes the full
    ContextVar check): each test below must see the same outcomes in both."""
    from palladion.core import nodes
    from palladion.mobject import stepping

    if request.param == "always checked":
        monkeypatch.setattr(bake, "_active", lambda by: None)
        monkeypatch.setattr(nodes, "_ANY", 1)
        monkeypatch.setattr(stepping, "ANY", 1)
        for g in stepping.HOOKS.values():  # each hook module's own hint
            monkeypatch.setitem(g, "_IN_CALL", True)
    return request.param


def _hints() -> set:
    """The hook modules' hints (`stepping.HOOKS`), as a set of their values."""
    from palladion.mobject import stepping

    return {g["_IN_CALL"] for g in stepping.HOOKS.values()}


def test_the_guard_holds_through_a_nested_call_and_the_bakes_own_reads(guard_mode):
    from palladion.core import nodes

    d, other = dot("d"), dot("o")
    seen = []

    def outer(m):
        try:
            bake.Builder(bake._Working(None)).call(other, [(lambda o: o.set_x(1.0), None)], 0)
        except RuntimeError as e:
            seen.append("nested refused" if "while another runs" in str(e) else str(e))
        m.get_x()  # a read through the source, outside the guard and back
        m.node.translation

    with pytest.raises(UpdaterRefused, match=r"reads translation of Dot\['d'\] while it steps, which reaches"):
        step(d, outer)
    assert seen == ["nested refused"]
    assert nodes._ANY == (0 if guard_mode == "counted" else 1)
    assert _hints() == ({False} if guard_mode == "counted" else {True})
    assert d.node.translation == (0.0, 0.0, 0.0)  # after the call: unguarded


def test_a_thread_outside_the_call_reads_and_writes_nodes_while_another_bakes(guard_mode):
    import threading

    from palladion.core import nodes

    d, e, g = dot("d"), dot("e"), dot("g")
    inside, go, got = threading.Event(), threading.Event(), {}

    def wait_then_reach(m):
        got["hints in"] = _hints()
        inside.set()
        go.wait(10)
        m.node.translation  # still refused in the baking thread

    def bake_in_thread():
        try:
            step(d, wait_then_reach)
        except UpdaterRefused as x:
            got["refused"] = str(x)

    t = threading.Thread(target=bake_in_thread)
    t.start()
    assert inside.wait(10)
    try:
        assert nodes._ANY >= 1
        assert _hints() == {True}  # set for every thread: a hint, this thread's CALL is None
        e.node.translation = (2.0, 0.0, 0.0)  # this thread is outside any call: as without the count
        got["outside"] = (e.node.translation, e.node.base("translation"))
        g.set_fill(opacity=0.5).shift(C.UP)  # the SDK's hooks, as without the hints
        got["sdk"] = (g.get_fill_opacity(), g.get_y())
    finally:
        go.set()
        t.join(10)
    assert got["outside"] == ((2.0, 0.0, 0.0), (2.0, 0.0, 0.0))
    assert got["sdk"] == (0.5, 1.0)
    assert got["hints in"] == {True}
    assert "reads translation of Dot['d'] while it steps" in got["refused"]
    assert nodes._ANY == (0 if guard_mode == "counted" else 1)
    assert _hints() == ({False} if guard_mode == "counted" else {True})


def test_the_count_returns_to_zero_after_a_refusal_and_an_exception():
    from palladion.core import nodes

    d = dot("d")
    with pytest.raises(UpdaterRefused):
        step(d, lambda m: m.node.translation)

    def boom(m):
        assert _hints() == {True}
        raise LookupError("boom")

    with pytest.raises(LookupError):
        step(d, boom)
    assert nodes._ANY == 0
    assert _hints() == {False}


def test_the_hints_stay_up_until_the_count_returns_to_zero():
    """The hints are set while the count is above 0 and only where it crosses 0: a second count
    (another thread's call, the bake's own nesting) keeps them up when the first ends, and a
    module imported while the count is up registers its hint up."""
    from palladion.mobject import stepping

    assert stepping.ANY == 0 and _hints() == {False}
    try:
        bake._active(1)
        bake._active(1)
        bake._active(-1)
        assert stepping.ANY == 1 and _hints() == {True}
        late = {"__name__": "test.late_module"}
        stepping.register(late)
        assert late["_IN_CALL"] is True
    finally:
        stepping.HOOKS.pop("test.late_module", None)
        bake._active(-1)
    assert stepping.ANY == 0 and _hints() == {False}


def test_every_module_with_an_sdk_hook_has_its_hint_registered():
    """A hook reads its module's own `_IN_CALL` before `CALL`: every module that reads the call
    (`CALL.get()`) outside the bake's own is one of `stepping.HOOKS`, and none reads the count
    `stepping.ANY` for a hook. A hook cannot be added without its module's hint."""
    import importlib
    import pathlib

    import palladion
    from palladion.mobject import stepping

    root = pathlib.Path(palladion.__file__).parent
    own = {"mobject/stepping.py", "animation/bake.py", "animation/running.py", "animation/callform.py"}
    hooks, counts = set(), []
    for f in sorted(root.rglob("*.py")):
        rel = f.relative_to(root).as_posix()
        if "/tests/" in f"/{rel}" or rel in own:
            continue
        src = f.read_text()
        if "CALL.get()" in src or "_IN_CALL" in src:
            hooks.add("palladion." + rel[:-3].replace("/", "."))
        if "_stepping.ANY" in src or "stepping.ANY" in src:
            counts.append(rel)
    for name in hooks:
        importlib.import_module(name)
    assert hooks and hooks <= set(stepping.HOOKS)
    assert counts == []


def test_an_arrow_scaled_in_a_step_keeping_its_tips_is_refused_by_name_and_scale_tips_builds():
    from palladion import Arrow

    a = Arrow(C.LEFT, C.RIGHT)
    a.node.key = "a"
    members = list(a.submobjects)
    with pytest.raises(UpdaterRefused, match=r"scales <Arrow key='a'> while it steps, keeping its tips' size, which "
                                             r"temporarily removes its tips and reattaches them; a package has a "
                                             r"fixed set of nodes\. Scale it with scale_tips=True, which scales the "
                                             r"tips with the line\.$"):
        step(a, lambda m: m.scale(0.5))
    assert a.submobjects == members  # refused before the tips came off
    got = step(a, lambda m: m.scale(0.5, scale_tips=True))
    assert value(got, a, "scale")[0] == pytest.approx(0.5)


def test_a_shift_of_a_member_of_a_still_scaled_owner_reaches_the_final_writes():
    """The lowering of a member's move reads its owner's frame while the source serves it (after
    the call it was the traced read, which the write's refusal blamed on another clip)."""
    from palladion.core import Group as CoreGroup
    from palladion.mobject import Owner, VMobject

    child = VMobject(key="c").set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    owner = Owner(CoreGroup(key="o"), child)
    owner.node.scale = (2.0, 2.0, 1.0)
    got = step(child, lambda m: m.shift(C.RIGHT))
    # the move in the owner's coordinates, which its scale of 2 maps to RIGHT in the scene's
    assert value(got, child) == pytest.approx((0.5, 0.0, 0.0))


def test_a_stretch_after_an_earlier_calls_turn_is_the_bakes_refusal_of_a_shear():
    """The lowering's checks read the frame's transform: a stretch of an object an earlier call
    turned is a shear in the scene's coordinates (the base, never turned, let it through),
    refused naming the updater, not `.animate`."""
    import math

    from palladion import Square

    sq = Square(key="sq")
    w = bake._Working(None)
    b = bake.Builder(w)
    w.frame = 1
    got = b.call(sq, [(lambda m: m.rotate(math.pi / 4), None)], 1)
    w.write(sq.node, "angle", value(got, sq, "angle"), 1)
    w.frame = 2

    def widen(m):
        m.stretch(2.0, 0)

    with pytest.raises(UpdaterRefused) as e:
        b.call(sq, [(widen, None)], 2)
    assert str(e.value) == (f"the updater widen stretches {sq!r} unevenly while it is turned: in the scene's "
                            "coordinates that is a shear, which the object's transform cannot hold.")


def test_a_dashed_lines_end_read_after_a_shift_in_the_call_has_the_shift():
    """A DashedLine's ends are its dashes' (Manim's submobjects), which move with it: a read after
    the call's own shift has it (the dashes were placed by the frame's transform alone)."""
    from palladion import DashedLine

    def make():
        return DashedLine(C.LEFT, C.RIGHT, key="dl")

    want = make().shift(C.UP).get_end()
    line, seen = make(), []
    step(line, lambda m: seen.append(m.shift(C.UP).get_end()))
    np.testing.assert_allclose(np.asarray(seen[0], dtype=float), np.asarray(want, dtype=float))


def test_a_refused_call_leaves_the_builders_carried_state_as_it_was():
    """What a call leaves for later calls (a turned sheen) is kept only once nothing more refuses
    it: a refusal after the steps ran (an unserved read, the loop's targets, a Do's base edit)
    leaves the builder as it was."""
    from palladion.animation.do import Do

    d, f = dot("d"), dot("f")

    def turn_then_read(m):
        m.rotate(0.5)
        m.set_x(1.0 if isinstance(d.get_x(), float) else -1.0)  # unserved: noted, refused after the values

    b = bake.Builder(_Unknown("d"))
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        b.call(f, [(turn_then_read, None)], 0)
    assert b.carried == {}

    def no(written, origin):
        raise UpdaterRefused("the loop's refusal")

    b = bake.Builder(bake._Working(None), targets=no)
    with pytest.raises(UpdaterRefused, match="the loop's refusal"):
        b.call(f, [(lambda m: m.rotate(0.5), None)], 0)
    assert b.carried == {}

    b = bake.Builder(bake._Working(None))
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        b.run_do(Do(lambda: f.rotate(0.5)))
    assert b.carried == {}


def test_a_collections_own_style_carries_from_call_to_call_and_from_a_do():
    """A collection's own style (no node draws it) and a background stroke's record are Python
    state the author reads back: what a call or a Do set is what the next call reads, as Manim's
    next call does, and the handle keeps its own after."""
    from palladion.animation.do import Do
    from palladion.theme.colors import PURE_BLUE, PURE_RED, WHITE

    g, d = VGroup(dot("a"), dot("b")), dot("d")
    b, seen = bake.Builder(bake._Working(None)), []
    b.call(g, [(lambda m: m.set_fill(PURE_RED, family=False), None)], 0)
    b.call(g, [(lambda m: seen.append(m.get_fill_color()), None)], 1)
    b.run_do(Do(lambda: g.set_fill(PURE_BLUE, family=False)))
    b.call(g, [(lambda m: seen.append(m.get_fill_color()), None)], 2)
    b.call(d, [(lambda m: m.set_stroke(color=PURE_RED, background=True), None)], 3)
    b.call(d, [(lambda m: seen.append(m.get_stroke_color(background=True)), None)], 4)
    assert [c.to_hex() for c in seen] == [PURE_RED.to_hex(), PURE_BLUE.to_hex(), PURE_RED.to_hex()]
    assert g.get_fill_color().to_hex() == WHITE.to_hex()


@pytest.mark.parametrize("verb, of", [("next_to", "item"), ("move_to", "item"), ("move_to", "row")])
def test_a_box_a_layout_places_is_refused_by_name(verb, of):
    """An item's box in a layout is at its slot (the layout's origin for it) and a container's is
    its solved box: neither is in the served box, so a read of either is refused."""
    from palladion.layout import Flex

    a, b, c = dot("a"), dot("b"), dot("c")
    row = Flex(a, b, key="row")
    row.layout(gap=0.5)
    target = b if of == "item" else row
    with pytest.raises(UpdaterRefused, match=r"reads the box of .*, (an item of the layout container|a layout "
                                             r"container).* while it steps; its box is where the layout places it"):
        step(c, lambda m: getattr(m, verb)(target))


def test_the_box_of_an_owner_that_holds_a_layout_is_refused_by_name():
    """A rigid owner around a Flex row is its own box's sole carrier, with no layout above it:
    its box is its members' as the layout places them (each at its slot), which the served box,
    a union of the members' nodes alone, does not hold."""
    from palladion.layout import Flex

    from .golden import Owned

    a, b, c = dot("a"), dot("b"), dot("c")
    row = Flex(a, b, key="row")
    row.layout(gap=0.5)
    owner = Owned(row, key="owner")
    def beside(m):
        m.next_to(owner)

    with pytest.raises(UpdaterRefused) as e:
        step(c, beside)
    assert str(e.value) == (f"the updater beside reads the box of {owner!r}, which holds the layout container "
                            f"{row!r}, while it steps; its box is where the layout places it, which the bake does not "
                            "read yet.")


@pytest.mark.parametrize("where", ["step", "do"])
def test_a_copy_through_a_bound_copy_saved_before_is_refused(where):
    """A `copy` bound before the bake (`make_trail = dot.copy`) reaches the original method around
    the class's guard: the copy itself refuses in a call, in a step and in a Do."""
    from palladion.animation.do import Do

    d, f = dot("d"), dot("f")
    make_trail, made = d.copy, []
    b = bake.Builder(bake._Working(None))
    with pytest.raises(DiagnosticError, match=r"BAKE_MAKES_MOBJECT.*makes a copy of Dot while it steps"):
        if where == "step":
            b.call(f, [(lambda m: made.append(make_trail()), None)], 0)
        else:
            b.run_do(Do(lambda: made.append(make_trail())))
    assert made == []


def test_a_live_read_in_a_step_is_refused_and_its_remedy_builds():
    """`.live` in a step read the source alone, around the call's own edits (the leader's shift in
    the same step was not in it): refused, and reading the object itself has the shift."""
    leader, f = dot("leader"), dot("f")

    def follow(m):
        leader.shift(C.RIGHT)
        m.move_to(leader.live.get_center())

    with pytest.raises(UpdaterRefused, match=r"reads <Dot key='leader'>\.live while it steps; in a step the object "
                                             r"itself reads the frame's value, its edits in the step included\. Read "
                                             r"<Dot key='leader'> itself\.$"):
        step(f, follow)

    def remedy(m):
        leader.shift(C.RIGHT)
        m.move_to(leader.get_center())

    assert value(step(f, remedy), f) == pytest.approx((1.0, 0.0, 0.0))


@pytest.mark.parametrize("read", ["get_center", "get_fill_opacity", "get_x"])
def test_a_saved_live_method_run_in_a_step_is_refused(read):
    """A `.live` method saved before the step (`center = leader.live.get_center`) never reads
    `live` in the call, and read the source alone, around the leader's shift in the same step:
    refused when it runs, as `.live` read in the call is."""
    leader, f = dot("leader"), dot("f")
    saved = getattr(leader.live, read)

    def follow(m):
        leader.shift(C.RIGHT)
        got = saved()
        m.move_to(got if read == "get_center" else (got, 0.0, 0.0))

    with pytest.raises(UpdaterRefused, match=r"reads <Dot key='leader'>\.live while it steps; in a step the object "
                                             r"itself reads the frame's value, its edits in the step included\. Read "
                                             r"<Dot key='leader'> itself\.$"):
        step(f, follow)


def test_an_at_start_read_in_a_step_is_refused_by_name():
    from palladion.mobject.animate import at_start

    leader, f = dot("leader"), dot("f")
    with pytest.raises(UpdaterRefused, match=r"reads Dot\['leader'\] as it stood when an animation started "
                                             r"\(at_start\) while it steps; a step has no animation start\.$"):
        step(f, lambda m: m.move_to(at_start(leader).get_center()))


@pytest.mark.parametrize("verb", [lambda m, x: m.rotate(x), lambda m, x: m.scale(x), lambda m, x: m.stretch(x, 0)],
                         ids=["rotate", "scale", "stretch"])
def test_a_turn_or_scale_by_an_animated_tracker_names_the_tracker(verb):
    """A factor or angle read from a tracker another clip animates is that read's refusal, naming
    the tracker and the updater's line (it was a base edit's TypeError about expression paths)."""
    t, f = ValueTracker(1.0, key="t"), dot("f")
    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: the updater at .* reads value of "
                                              r"Tracker\['t'\], a value another clip animates"):
        step(f, lambda m: verb(m, t.get_value()), source=_Unknown("t"))


def test_a_moving_regions_animated_fill_read_in_a_step_is_refused_by_name():
    """A region's fill another clip animates is not served: its read is refused as that value,
    before anything evaluates the traced read at the base values (where it read itself)."""
    from palladion import Axes
    from palladion.core import Tracker
    from palladion.plot.regions import MovingRegion

    ax, d = Axes(), dot("d")
    area = ax.get_area(ax.plot(lambda x: x), x_range=(0, Tracker().read("value")), color="#3366ff")
    assert isinstance(area, MovingRegion)

    class _Animated(bake._Working):
        def read(self, n, prop):
            return None if n is area.node and prop == "fill_color" else super().read(n, prop)

    with pytest.raises(DiagnosticError, match=r"BAKE_ANIMATED_READ: the updater .* reads fill_color of "
                                              r"[^,]*, a value another clip animates"):
        step(d, lambda m: m.set_fill(color=area.get_fill_color()), source=_Animated(None))


# -- the SDK's own state of the scene's handles: kept as it was, a change refused ------------------------

def test_a_do_turning_an_arrow_leaves_its_sheen_as_it_was():
    """A Do's turn of an arrow is refused (a base edit), and the sheen the turn replaced first is put
    back (it stayed turned on the handle)."""
    from palladion import Arrow
    from palladion.animation.do import Do

    a = Arrow(C.LEFT, C.RIGHT)
    a.node.key = "a"
    sheens = [m.sheen_direction for m in a.get_family()]
    b = bake.Builder(bake._Working(None), handles=[a])
    with pytest.raises(DiagnosticError, match="BASE_EDIT_AFTER_TIMELINE"):
        b.run_do(Do(lambda: a.rotate(0.2)))
    assert all(m.sheen_direction is s for m, s in zip(a.get_family(), sheens, strict=True)) and b.carried == {}


def test_a_do_turning_only_the_sheen_carries_it_to_the_next_call():
    """`rotate_sheen_direction` in a Do changes undrawn state alone: carried to the calls after it,
    as a step's is, and the handle keeps its own."""
    from palladion.animation.do import Do
    from palladion.mobject import manim_math as mm

    d = dot("d")
    original, seen = d.sheen_direction, []
    b = bake.Builder(bake._Working(None), handles=[d])
    b.run_do(Do(lambda: d.rotate_sheen_direction(0.5)))
    b.call(d, [(lambda m: seen.append(m.get_sheen_direction()), None)], 0)
    np.testing.assert_allclose(seen[0], mm.rotate_vector(original, 0.5, C.OUT))
    assert d.sheen_direction is original


def test_a_tables_scale_in_a_step_is_refused_and_leaves_its_buffs():
    """`MobjectTable.scale` changes the table's buffs, Python state the bake does not carry: put back
    and refused by name (they stayed scaled on the handle)."""
    from palladion.geometry import Square
    from palladion.table import MobjectTable

    t = MobjectTable([[Square(), Square()]])
    buffs = (t.h_buff, t.v_buff)
    with pytest.raises(UpdaterRefused, match=r"sets h_buff on .*, which the SDK keeps for the object itself; the "
                                             r"bake does not record a change of it from call to call\.$"):
        step(t, lambda m: m.scale(2.0, about_point=C.ORIGIN))
    assert (t.h_buff, t.v_buff) == buffs


@pytest.mark.parametrize("edit", ["add", "del"])
def test_a_vdicts_mapping_changed_in_a_step_is_put_back(edit):
    """A VDict's mapping is Python state: an add under a new key (refused as a new member) and a
    `del` (Manim's: the member stays) leave it as it was, the `del` refused by name."""
    from palladion.mobject.collection import VDict

    a, extra = dot("a"), dot("x")
    vd = VDict({"a": a})
    mapping = dict(vd.submob_dict)

    def run(m):
        if edit == "add":
            m["new"] = extra
        else:
            del m["a"]

    with pytest.raises((UpdaterRefused, DiagnosticError), match=r"BAKE_MAKES_MOBJECT|changes submob_dict of .* in "
                                                                r"place, which the SDK keeps for the object itself"):
        step(vd, run)
    assert vd.submob_dict == mapping and vd.submob_dict["a"] is a


def test_an_authors_own_private_name_on_a_handle_is_the_authors():
    """A name no SDK class of the handle's sets on itself (`m._frame`) is the author's state, kept
    from call to call (a name any SDK code set anywhere was refused)."""
    d = dot("d")
    b, seen = bake.Builder(bake._Working(None)), []

    def count(m):
        m._frame = getattr(m, "_frame", 0) + 1
        seen.append(m._frame)

    for k in range(3):
        b.call(d, [(count, None)], k)
    assert seen == [1, 2, 3] and d._frame == 3


def test_a_dash_read_in_a_step_has_the_frames_offset():
    """The dashes a step reads are placed by the dash offset the frame has (`Node.current`), not the
    base's."""
    from palladion import DashedLine

    want = DashedLine(C.LEFT, C.RIGHT, key="dl")
    want.node.dash_offset = 0.25
    line, seen = DashedLine(C.LEFT, C.RIGHT, key="dl"), []
    w = bake._Working(None)
    w.write(line.node, "dash_offset", (0.25,), 0)
    step(line, lambda m: seen.append(m.get_dash_proportions()), source=w)
    np.testing.assert_allclose(seen[0], want.get_dash_proportions())
    assert not np.allclose(seen[0], line.get_dash_proportions())


def test_a_layout_items_points_read_in_a_step_is_refused_by_name():
    """A layout item's points are at its slot, which the layout solves from the items' bases: that
    read of a base, inside a call, is refused by name (`measure`'s `Node.base`)."""
    from palladion.layout import Flex

    a, b, c = dot("a"), dot("b"), dot("c")
    Flex(a, b, key="row").layout(gap=0.5)
    with pytest.raises(UpdaterRefused, match=r"reads the base of \w+ of Dot\['\w'\] while it steps, which reaches "
                                             r"the node behind the object"):
        step(c, lambda m: m.set_x(b.get_start()[0]))


def test_the_loops_builder_reads_a_handle_no_call_reached_once_a_frame():
    """The loop's builder (`per_frame`) looks at what each call reached, and at every other handle of
    the scene once the frame's calls are made (`settle`): a change of one's SDK state there is put
    back and refused, naming the frame's updaters; its undrawn state is carried."""
    from palladion.mobject import manim_math as mm

    d, far = dot("d"), dot("far")
    original = far.sheen_direction
    b = bake.Builder(bake._Working(None), handles=[d, far])
    b.per_frame = True

    def turn_far(m):
        far.rotate_sheen_direction(0.5)

    b.call(d, [(turn_far, None)], 0)
    b.settle(0)
    assert far.sheen_direction is original
    np.testing.assert_allclose(b.carried[id(far)][1]["sheen_direction"], mm.rotate_vector(original, 0.5, C.OUT))

    def write_far(m):
        far._z_index = 3

    b.call(d, [(write_far, None)], 1)
    with pytest.raises(UpdaterRefused, match=r"a call of frame 1 \(the updater write_far\) sets _z_index on <Dot "
                                             r"key='far'>, which the SDK keeps for the object itself"):
        b.settle(1)
    assert "_z_index" not in far.__dict__ or far._z_index != 3


def test_the_frames_settle_keeps_what_the_carry_put_and_took_back():
    """The carry puts a handle's carried state on it for a call and takes it back after: the
    frame's settle reads neither as a change (it refused the carried background record, and
    would have carried the handle's own sheen back over the turned one)."""
    from palladion.mobject import manim_math as mm
    from palladion.theme.colors import PURE_RED

    d = dot("d")
    original = d.sheen_direction
    b = bake.Builder(bake._Working(None), handles=[d])
    b.per_frame = True
    b.settle(0)  # before any call: nothing to read
    seen = []
    for k, fn in enumerate([lambda m: m.set_stroke(color=PURE_RED, background=True).rotate(0.5),
                            lambda m: seen.append((m.get_stroke_color(background=True), m.get_sheen_direction()))]):
        b.call(d, [(fn, None)], k + 1)
        b.settle(k + 1)
    assert seen[0][0].to_hex() == PURE_RED.to_hex()
    np.testing.assert_allclose(seen[0][1], mm.rotate_vector(original, 0.5, C.OUT))
    assert d.sheen_direction is original


def test_an_unserved_opacity_is_the_bakes_refusal_and_the_carry_is_put_back():
    """`set_opacity` of an unserved tracker's value also sets the background stroke's record:
    the call is refused by the bake's code for the read, not root I1's raw refusal of a value
    that varies met after the call, and the background record an earlier call left for later
    ones (the carry) is taken back off the handle."""
    from palladion.theme.colors import PURE_RED

    d, t = dot("d"), ValueTracker(0.5, key="t")
    mine = d._background
    b = bake.Builder(_Unknown("t"))
    b.call(d, [(lambda m: m.set_stroke(color=PURE_RED, background=True), None)], 0)
    carried = dict(b.carried[id(d)][1]["_background"])
    with pytest.raises(DiagnosticError, match="BAKE_ANIMATED_READ"):
        b.call(d, [(lambda m: m.set_opacity(t.get_value()), None)], 1)
    assert d._background is mine  # the handle's own, not the carry's
    assert b.carried[id(d)][1]["_background"] == carried  # the refused call left nothing


def test_a_change_the_call_did_not_reach_outlasts_the_carrys_swap_of_a_record():
    """The carry swaps a handle's own style record for the one an earlier call left, and back:
    re-reading that record is all the watch does, so a change elsewhere (a table the call scales
    but does not journal) is still the frame's settle's to refuse, not taken as the new baseline."""
    from palladion.geometry import Square
    from palladion.table import MobjectTable

    d, t = dot("d"), MobjectTable([[Square(), Square()]])
    buffs = (t.h_buff, t.v_buff)
    b = bake.Builder(bake._Working(None), handles=[d, t])
    b.per_frame = True
    b.call(d, [(lambda m: m.set_opacity(0.5), None)], 1)  # leaves its background record for later calls
    b.settle(1)
    assert id(d) in b.carried
    with pytest.raises(UpdaterRefused, match=r"sets h_buff on .*, which the SDK keeps for the object itself"):
        b.call(d, [(lambda m: t.scale(2.0, about_point=C.ORIGIN), None)], 2)
        b.settle(2)
    assert (t.h_buff, t.v_buff) == buffs


@pytest.mark.parametrize("about, builds", [(None, True), (C.ORIGIN, False)], ids=["own-centre", "origin"])
def test_a_flat_members_scale_on_a_card_an_earlier_call_moved_is_checked_on_the_cards_plane(about, builds):
    """A member drawn flat on an in-world card is checked against the plane the frame's card
    stands on: after an earlier call lifted the card to z = 1, a scale about the member's own
    centre keeps it on that plane, and one about the scene's origin takes it off (the bases'
    plane, at z = 0, said the reverse)."""
    from palladion import Square
    from palladion.mobject.embed import InWorld

    sq = Square(key="sq")
    card = InWorld(sq, key="card")
    w = bake._Working(None)
    b = bake.Builder(w)
    w.frame = 1
    got = b.call(card, [(lambda m: m.shift(C.OUT), None)], 1)
    w.write(card.node, "translation", value(got, card), 1)
    w.frame = 2

    def grow(m):
        m.scale(2.0, **({} if about is None else {"about_point": about}))

    if builds:
        got = b.call(sq, [(grow, None)], 2)
        assert value(got, sq, "scale")[:2] == pytest.approx((2.0, 2.0))
    else:
        with pytest.raises(UpdaterRefused) as e:
            b.call(sq, [(grow, None)], 2)
        assert str(e.value) == (f"the updater grow moves {sq!r}, drawn on the in-world plane of InWorld card, off "
                                "that plane (a depth of 1 in its coordinates): a plane draws what it holds flat "
                                "(each node by its x and y), so that depth would not be drawn.")


def test_with_no_call_active_an_expression_factor_and_the_cameras_frame_read_only_the_count(monkeypatch):
    """The idle path's cost: with no bake call active (`stepping.ANY` 0), an expression-valued
    scale or rotate does not enter the call's refusal hook, and `set_frame` binds the stepping
    module once (no import per call)."""
    from palladion import expr as X
    from palladion import VMobject
    from palladion.mobject import placement, stepping
    from palladion.timeline import view

    def entered(v):
        raise AssertionError("the call's hook ran with no call active")

    monkeypatch.setattr(placement, "_refuse_animated", entered)
    assert stepping.ANY == 0
    p = VMobject(expression_points=True)
    p.set_points_as_corners([[0, 0, 0], [1, 0, 0], [1, 1, 0]])
    p.scale(X.cos(X.time()) * 0.0 + 1.0)
    p.rotate(X.time())  # a turn by an expression of an expression path, Manim's matrix of expressions
    assert view._stepping is stepping
