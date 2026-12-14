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
