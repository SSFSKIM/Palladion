"""A figure written as a class: its functions name `self`, its value and its other parts, and in a copy they name the
copy's. Every way a function can hold something is tried, and the copy has to move with its own value and with that alone."""

import copy
import functools
from collections import deque, namedtuple
from dataclasses import dataclass
from types import FunctionType, SimpleNamespace

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.animation import bake
from palladion.animation.tests.golden import Evaluated
from palladion.animation.updaters import UpdaterRefused, _attached_now
from palladion.ir.diagnostics import DiagnosticError


def evaluated(pld_ir, s) -> Evaluated:
    try:
        return Evaluated(pld_ir.exe, s, pld_ir.tmp)
    except DiagnosticError as e:
        if e.code != "BAKE_NEEDS_RUNNER":
            raise
    bake.provide(s, bake.record(s))  # a function that Python has to run: the two runs of the script, in one process
    return Evaluated(pld_ir.exe, s, pld_ir.tmp)


def centre(ev, key, frame):
    p = ev.points(key, frame)
    return ((p.min(0) + p.max(0)) / 2)[:2]


class Figure(P.VGroup):
    """An arm that stands at the figure's own value, moved there by a function that `attach` makes."""

    def __init__(self, attach, start=0.):
        self.wave, self.arm = P.ValueTracker(start), P.Square(.5)
        super().__init__(self.arm)
        self.add(self.wave)
        attach(self)


Pair = namedtuple("Pair", "wave arm")


@dataclass
class Rig:
    wave: object
    reach: float = 1.


def to(m, wave, times=1.):
    return m.move_to((times * wave.get_value(), 0, 0))


class Swinging(Figure):
    """Its function is a method of the figure."""

    def __init__(self, bind):
        super().__init__(lambda f: f.arm.add_updater(bind(f)))

    def swing(self, m, times=1.):
        to(m, self.wave, times)

    @property
    def now(self):
        return self.wave.get_value()


def by_names(f):
    wave, arm = f.wave, f.arm
    arm.add_updater(lambda m: arm.move_to((wave.get_value(), 0, 0)))


def by_a_helper(f):
    def place(m):
        to(m, f.wave)

    f.arm.add_updater(lambda m: place(m))


def by_itself(f):
    def step(m):
        assert step is not None
        to(m, f.wave)

    f.arm.add_updater(step)


def by_a_rig(f):
    f.rig = Rig(f.wave)
    f.arm.add_updater(lambda m: to(m, f.rig.wave, f.rig.reach))


def by_a_namespace_it_keeps(f):
    f.parts = SimpleNamespace(wave=f.wave)
    f.arm.add_updater(lambda m: to(m, f.parts.wave))


def by_an_expression(f):
    at = f.wave.value
    f.arm.add_updater(lambda m: m.move_to((at, 0, 0)))


def by_what_is_live(f):
    lead = f.wave.live
    f.arm.add_updater(lambda m: to(m, lead))


WAYS = {
    "self": lambda f: f.arm.add_updater(lambda m: to(m, f.wave)), "names": by_names, "a helper": by_a_helper, "itself": by_itself,
    "a default": lambda f: f.arm.add_updater(lambda m, wave=f.wave: to(m, wave)),
    "a keyword's default": lambda f: f.arm.add_updater(lambda m, *, wave=f.wave: to(m, wave)),
    "a partial": lambda f: f.arm.add_updater(functools.partial(to, wave=f.wave)),
    "a tuple": lambda f, h=None: f.arm.add_updater((lambda pair: lambda m: to(m, pair[0]))((f.wave, f.arm))),
    "a named tuple": lambda f: f.arm.add_updater((lambda pair: lambda m: to(m, pair.wave))(Pair(f.wave, f.arm))),
    "a list": lambda f: f.arm.add_updater((lambda items: lambda m: to(m, items[1]))([f.arm, f.wave])),
    "a deque": lambda f: f.arm.add_updater((lambda items: lambda m: to(m, items[0]))(deque([f.wave]))),
    "a dict": lambda f: f.arm.add_updater((lambda d: lambda m: to(m, d["wave"]))({"wave": f.wave})),
    "a namespace": lambda f: f.arm.add_updater((lambda n: lambda m: to(m, n.wave))(SimpleNamespace(wave=f.wave))),
    "a namespace it keeps": by_a_namespace_it_keeps, "an object it keeps": by_a_rig, "an expression": by_an_expression,
    "what is live": by_what_is_live, "a method of its value": lambda f: f.arm.add_updater(
        (lambda get: lambda m: m.move_to((get(), 0, 0)))(f.wave.get_value)),
}
METHODS = {"a method": lambda f: f.swing, "a partial of a method": lambda f: functools.partial(f.swing, times=1.),
           "a property": lambda f: lambda m: m.move_to((f.now, 0, 0)), "a call of a method": lambda f: lambda m: f.swing(m)}
MAKES = {**{k: functools.partial(Figure, v) for k, v in WAYS.items()}, **{k: functools.partial(Swinging, v) for k, v in METHODS.items()}}


TRACED = ("self", "a helper", "a default", "a keyword's default", "a partial", "a tuple", "an expression", "what is live",
          "a method of its value", "a property")  # the others are run by Python, which reads no value that a play moves


def each_moves_by_itself(pld_ir, first, second, played=True):
    first.arm.node.key, second.arm.node.key = "first", "second"
    s = P.Scene(fps=10)
    s.add(*(getattr(f, "body", f) for f in (first, second)))
    if played:
        s.play(first.wave.animate(run_time=.2).set_value(2.))
        s.play(second.wave.animate(run_time=.2).set_value(-3.))
    else:
        first.wave.set_value(2.)
        second.wave.set_value(-3.)
    s.wait(.2)
    ev = evaluated(pld_ir, s)
    for frame, want in ((0, (0, 0)), (2, (2, 0)), (4, (2, -3))) if played else ((1, (2, -3)),):
        np.testing.assert_allclose([centre(ev, k, frame)[0] for k in ("first", "second")], want, atol=1e-6, err_msg=f"at {frame}")


@pytest.mark.parametrize(("way", "played"), [*((w, False) for w in MAKES), *((w, True) for w in TRACED)])
def test_a_copys_functions_name_the_copy(pld_ir, way, played) -> None:
    figure = MAKES[way]()
    each_moves_by_itself(pld_ir, figure, figure.copy(), played)


@pytest.mark.parametrize("way", ["self", "names", "a list", "an object it keeps", "a method"])
def test_a_copy_of_a_copy_and_a_copy_in_a_group(pld_ir, way) -> None:
    figure = MAKES[way]()
    each_moves_by_itself(pld_ir, figure.copy(), P.VGroup(figure.copy(), P.Dot()).copy()[0], way in TRACED)


SCRIPT = """
import palladion as P
wave, arm = P.ValueTracker(0.), P.Square(.5)
def place(m):
    m.move_to((wave.get_value() + LATER, 0, 0))
arm.add_updater(lambda m: place(m))
girl = P.VGroup(arm).add(wave)
twin = girl.copy()
LATER = 0.
"""


def test_a_script_without_a_class_names_its_values_by_its_modules_names(pld_ir, tmp_path) -> None:
    """The copy's functions read every other name of the module as it stands when they run."""
    path, names = tmp_path / "script.py", {"__name__": "script"}
    path.write_text(SCRIPT)
    exec(compile(SCRIPT, str(path), "exec"), names)
    girl, twin = names["girl"], names["twin"]
    girl.wave, girl.arm, twin.wave, twin.arm = names["wave"], names["arm"], twin.trackers[0], twin[0]
    each_moves_by_itself(pld_ir, girl, twin)


def test_a_part_that_follows_another_part_follows_the_copys(pld_ir) -> None:
    """Without a value of its own too: the hand is where the arm is, in the copy as in the figure."""
    arm, hand = P.Square(.5, key="arm"), P.Dot(key="hand")
    hand.add_updater(lambda m: m.next_to(arm, P.UP, buff=0))
    figure = P.VGroup(arm, hand)
    twin = figure.copy()
    twin[0].node.key, twin[1].node.key = "arm2", "hand2"
    s = P.Scene(fps=10)
    s.add(figure, twin)
    s.play(twin[0].animate(run_time=.2).shift((3, 0, 0)))
    s.wait(.1)
    ev = evaluated(pld_ir, s)
    assert [round(float(centre(ev, k, 2)[0]), 6) for k in ("hand", "hand2")] == [0, 3]


def test_what_a_function_counts_is_the_copys_own(pld_ir) -> None:
    class Walker(P.VGroup):
        def __init__(self, speed):
            self.speed, self.wave = speed, P.ValueTracker(0.)
            super().__init__(P.Square(.5).shift((self.wave.value, 0, 0)))
            self.add(self.wave)
            self.wave.add_updater(lambda m, dt: m.increment_value(self.speed * dt))

    one = Walker(1.)
    two = one.copy()
    two.speed = -2.
    one[0].node.key, two[0].node.key = "one", "two"
    s = P.Scene(fps=10)
    s.add(one, two)
    s.wait(1.)
    ev = evaluated(pld_ir, s)
    a, b = (centre(ev, k, 9)[0] for k in ("one", "two"))
    assert a > .8 and b == pytest.approx(-2 * a)


def test_a_copys_function_is_taken_off_by_the_name_the_script_has_for_it() -> None:
    figure = Figure(lambda f: None)
    follow = lambda m: to(m, figure.wave)  # noqa: E731
    figure.arm.add_updater(follow)
    figure.step = follow
    twin, third = figure.copy(), figure.copy()
    assert len(_attached_now(twin.arm)) == 1 and _attached_now(twin.arm) == [twin.step] != [follow]
    twin.arm.remove_updater(follow)
    third.arm.remove_updater(third.step)
    assert not _attached_now(twin.arm) and not _attached_now(third.arm) and _attached_now(figure.arm) == [follow]


def test_a_function_that_holds_nothing_copied_stays_the_one_it_is() -> None:
    out = P.ValueTracker(0.)
    follow = lambda m: to(m, out)  # noqa: E731
    group = P.VGroup(P.Square().add_updater(follow))
    assert _attached_now(group.copy()[0]) == [follow]


class Slider(P.VGroup):
    """Its value is only an attribute, or belongs to it, or is in something that it keeps."""

    def __init__(self, how):
        level = P.ValueTracker(1.)
        self.values = {"kept": level, "added": level, "in a list": [level], "in an object": SimpleNamespace(level=level)}[how]
        super().__init__(P.Square(.5).shift(level.value * P.RIGHT))
        if how == "added":
            self.add(level)

    @property
    def level(self):
        v = self.values
        return v[0] if isinstance(v, list) else getattr(v, "level", v)


@pytest.mark.parametrize("how", ["kept", "added", "in a list", "in an object"])
def test_a_copy_after_a_play_starts_where_the_plays_left_the_figures_value(pld_ir, how) -> None:
    f = Slider(how)
    s = P.Scene(fps=10)
    s.add(f)
    s.play(f.level.animate.set_value(3.), run_time=.2)
    twin = f.copy()
    f[0].node.key, twin[0].node.key = "a", "b"
    s.add(twin)
    s.wait(.1)
    s.play(twin.level.animate.set_value(5.), f.level.animate.set_value(0.), run_time=.2)
    s.wait(.1)
    ev = evaluated(pld_ir, s)
    assert [[round(centre(ev, k, i)[0], 6) for i in frames] for k, frames in (("a", (0, 2, 3, 5)), ("b", (2, 3, 5)))] == [
        [1., 3., 3., 0.], [3., 3., 5.]]


class Runner(P.VGroup):
    """A part moved by a function and one by a value that follow the clock of the scene and a thing in it, and a value and a
    mark made here that it keeps and was never given."""

    def __init__(self, clock, lead):
        self.clock, self.lead, self.leads, self.pace = clock, lead, [lead], P.ValueTracker(1.)
        self.mark = P.Dot((0, 1, 0))
        self.arm, self.leg = P.Square(.5), P.Square(.5).shift((clock.value * self.pace.value, 0, 0))
        super().__init__(self.arm, self.leg)
        self.arm.add_updater(lambda m: m.move_to((self.clock.get_value() * self.pace.get_value(), self.lead.get_y(), 0)))


def test_what_a_figure_only_keeps_is_shared_unless_its_class_made_it(pld_ir) -> None:
    clock, lead = P.ValueTracker(1.), P.Dot((5, 2, 0))
    one = Runner(clock, lead)
    two = one.copy().copy()
    assert two.clock is clock and two.lead is two.leads[0] is lead and two.pace is not one.pace and two.mark is not one.mark
    two.pace.set_value(-1.)
    for f, name in ((one, "1"), (two, "2")):
        f.arm.node.key, f.leg.node.key = "arm" + name, "leg" + name
    s = P.Scene(fps=10)
    s.add(lead, one, two)
    s.play(clock.animate(run_time=.2).set_value(3.))
    s.wait(.1)
    ev = evaluated(pld_ir, s)
    np.testing.assert_allclose([centre(ev, k, 2) for k in ("arm1", "leg1", "arm2", "leg2")], [(3, 2), (3, 0), (-3, 2), (-3, 0)],
                               atol=1e-6)


class Girl:
    """A figure that isn't an object of the scene but holds one."""

    def __init__(self):
        self.wave, self.arm = P.ValueTracker(0.), P.Square(.5)
        self.body = P.VGroup(self.arm).add(self.wave)
        self.arm.add_updater(lambda m: to(m, self.wave))


def test_a_value_reached_through_what_is_not_copied_is_refused_and_the_whole_can_be_copied(pld_ir) -> None:
    girl = Girl()
    with pytest.raises(UpdaterRefused, match=r"the updater of self.arm reads ValueTracker\(0.0\), a value that belongs to what is "
                                             r"copied, through .*Girl.*which is not copied with it.*copy\.deepcopy"):
        girl.body.copy()
    each_moves_by_itself(pld_ir, girl, copy.deepcopy(girl), played=False)


# -- what the SDK's own parts of a figure keep ------------------------------------------------------
def axes():
    return P.Axes((0, 5), (0, 5), x_length=5, y_length=5)


def with_axes(make):
    return lambda v: (lambda ax: [ax, *make(ax, v)])(axes())


KEEPS = {
    "a graph": with_axes(lambda ax, v: [ax.plot(lambda x: v * x / 5)]),
    "an area": with_axes(lambda ax, v: [ax.get_area(ax.plot(lambda x: x / 2), (0, v))]),
    "bars": with_axes(lambda ax, v: [ax.plot_bars({1: v, 2: 2.})]),
    "rectangles": with_axes(lambda ax, v: [ax.get_riemann_rectangles(ax.plot(lambda x: v * x / 5), (0, 4), dx=1)]),
    "arrows": lambda v: [P.Arrow((0, 0, 0), (v, 1, 0)), P.CurvedArrow((0, 0, 0), (v, 1, 0)), P.DashedLine((0, 0, 0), (v, 1, 0))],
    "a brace and an angle": lambda v: (lambda a, b: [a, b, P.Brace(b), P.Angle(a, b)])(P.Line((0, 0, 0), (1, 0, 0)), P.Line((0, 0, 0), (1, v, 0))),
    "what follows": lambda v: (lambda a, b, c: (b.always.next_to(a, P.RIGHT), [a, b, c, P.Dot(a.live.get_center())])[1])(
        P.Dot((v, 0, 0)), P.Square(.2), P.VGroup(P.Square(.2), P.Dot()).arrange(P.RIGHT).shift((v, 1, 0))),
    "shadows": lambda v: [P.Square(shadow=[P.Shadow(blur=v / 9, offset=(v, 0), color=P.interpolate_color(P.RED, P.BLUE, v)), P.Shadow(inner=True)],
                                   glow=P.Glow(size=v)), P.Square().set_blur(v / 9)],
    "a field": lambda v: [P.ArrowVectorField(lambda p: (p[1] * v, p[0], 0), x_range=(-1, 1, 1), y_range=(-1, 1, 1))],
}


def kept(root):
    """Every expression and handle that `root` keeps, through the SDK's own objects and what functions close over."""
    stack, seen = [root], {}
    while stack:
        v = stack.pop()
        if id(v) in seen or isinstance(v, (str, bytes, int, float, type)):
            continue
        seen[id(v)] = v
        if isinstance(v, (X.Expr, P.VMobject, P.ValueTracker)):
            yield v
        if isinstance(v, (tuple, list, set, frozenset)):
            stack.extend(v)
        elif isinstance(v, dict):
            stack.extend(v.values())
        elif isinstance(v, np.ndarray):
            stack.extend(v.flat if v.dtype == object else [])
        elif isinstance(v, FunctionType):
            stack.extend([c.cell_contents for c in v.__closure__ or ()])
        elif not isinstance(v, X.Expr) and type(v).__module__.startswith("palladion"):
            stack.extend([x for k, x in getattr(v, "__dict__", {}).items() if k not in ("_parents", "_goes_with", "parent")])


@pytest.mark.parametrize("kind", list(KEEPS))
def test_nothing_that_a_copy_keeps_is_of_the_original(kind) -> None:
    w = P.ValueTracker(1.)
    f = P.VGroup(*KEEPS[kind](w.value)).add(w)
    twin, theirs = f.copy(), {id(x) for h in [*f.get_family(), w] for x in (h, h.node) if x is not None}
    assert any(isinstance(v, X.Expr) for v in kept(twin))
    for v in kept(twin):
        assert id(v) not in theirs
        assert not isinstance(v, X.Expr) or not any(id(getattr(e.owner, "node", None)) in theirs for e in X.leaves(v))


def test_a_copied_graph_answers_by_its_own_value(pld_ir) -> None:
    w = P.ValueTracker(1.)
    ax = axes()
    f = P.VGroup(ax, ax.plot(lambda x: w.value * x)).add(w)
    twin = f.copy()
    dots = [P.Dot(g[0].i2gp(1., g[1]), key=k) for g, k in ((f, "a"), (twin, "b"))]
    s = P.Scene(fps=10)
    s.add(f, twin, *dots)
    s.play(twin.trackers[0].animate.set_value(3.), run_time=.2)
    s.wait(.1)
    ev = evaluated(pld_ir, s)
    for k, y in (("a", 1.), ("b", 3.)):
        np.testing.assert_allclose(centre(ev, k, len(ev.frames) - 1), np.asarray(axes().c2p(1., y), dtype=float)[:2], atol=1e-6)
