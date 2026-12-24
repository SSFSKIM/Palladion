"""A copy of a number that follows a value is what the same line would make again: with a value of its own, or following the
copy's of what it follows, or what is outside of what was copied. So each figure is made twice in one film and once and
copied in another, and what is drawn at each frame is the same."""

import numpy as np
import pytest

import palladion as P
from palladion.animation.tests.test_transform_owned_build import _run
from palladion.layout.tests.test_number_items import measured  # noqa: F401
from palladion.runner.tests.test_runner import needs_daemon, runtime  # noqa: F401

pytestmark = [needs_daemon, pytest.mark.usefixtures("measured")]
OUT = {}  # the value outside of the figures, by film


def number(value, **how):
    return lambda: owned(value, lambda w: P.DecimalNumber(w.value, **how))


def owned(value, make, group=P.VGroup):
    w = P.ValueTracker(value)
    return group(make(w), P.Square(.3).shift((w.value / 10, 1, 0))).add(w)


class Dial(P.VGroup):
    """A figure of the author's own class, whose number is moved by a function and read by another part."""

    def __init__(self):
        self.level = P.ValueTracker(2.)
        self.text = P.DecimalNumber(self.level.value, value_range=(-9, 9))
        self.mark = P.Square(.2)
        super().__init__(self.text, self.mark)
        self.add(self.level)
        self.mark.next_to(self.text, P.RIGHT)


MADE = {
    "plain": number(1.), "with a range": number(1., value_range=(-20, 20)), "with a unit": number(1., unit=r"\,m", value_range=(0, 9)),
    "in a text's face": number(1., font="Noto Serif", value_range=(-20, 20)), "whole": lambda: owned(1., lambda w: P.Integer(w.value)),
    "edited": lambda: owned(1., lambda w: P.DecimalNumber(w.value, color=P.RED).scale(2).shift((1, .5, 0)).rotate(.3)),
    "placed by its value": lambda: owned(1., lambda w: P.DecimalNumber(w.value).shift((w.value, 0, 0))),
    "of a formula": lambda: owned(1., lambda w: P.DecimalNumber(w.value * 3 + OUT["value"].value)),
    "in a line of words": lambda: owned(1., lambda w: P.Readout("x = ", P.DecimalNumber(w.value, value_range=(-20, 20)), " m")),
    "in a matrix": lambda: owned(1., lambda w: P.MobjectMatrix([[P.DecimalNumber(w.value, value_range=(-20, 20))], [P.MathTex("2")]])),
    "in a class": Dial,
    "in a readout in a readout": lambda: owned(1., lambda w: P.Readout("so ", P.Readout(P.DecimalNumber(w.value, value_range=(-20, 20)),
                                                                                       " m"), " or ", P.Integer(w.value * 2, value_range=(-99, 99)), "!")),
    "in a row": lambda: owned(1., lambda w: P.Flex(P.Square(.3), P.DecimalNumber(w.value, value_range=(-20, 20)), P.Circle(.2), gap=.2), P.Group),
    "beside labels": lambda: owned(1., lambda w: P.LabelColumn(
        [((0, .4, 0), P.DecimalNumber(w.value, value_range=(-20, 20))), ((0, w.value / 10, 0), P.Text("two"))], side=P.RIGHT)),
    "words beside marks": lambda: owned(1., lambda w: (lambda a, b: P.VGroup(a, b, P.LabelColumn({a: P.Text("one"), b: P.Text("two")}, side=P.RIGHT)))(
        P.Dot((0, .4, 0)), P.Dot((0, w.value / 10, 0)))),
    "on a point of a curve": lambda: owned(1., lambda w: (lambda ax: (lambda c, d: P.VGroup(ax, c, d, P.CurveLabels({c: P.Text("c", font_size=20), d: P.Text("d", font_size=20)}, ax)))(
        ax.plot(lambda x: x * x / 9), P.Dot(ax.c2p(w.value / 3 + 1.5, 1.))))(P.Axes((-1, 10), (-1, 10), x_length=4, y_length=3))),
    "with a mark that follows it": lambda: owned(1., lambda w: (lambda n: P.VGroup(n, P.Square(.2).next_to(n.live, P.RIGHT)))(
        P.DecimalNumber(w.value))),
    "sized by its value": lambda: owned(1., lambda w: P.DecimalNumber(w.value, value_range=(-20, 20)).scale(1 + w.value / 20)),
    "coloured by its value": lambda: owned(1., lambda w: P.DecimalNumber(w.value, value_range=(-20, 20)).set_color(
        P.interpolate_color(P.RED, P.BLUE, w.value / 10))),
}
STAY = "beside labels", "words beside marks", "on a point of a curve"
CHANGES = {name: (lambda f: f.trackers[0].animate.set_value(7.25), lambda f: f.trackers[0].animate.set_value(-3.5)) for name in MADE}


def film(pld_ir, name, copying, change):
    OUT["value"] = P.ValueTracker(0.)
    first = MADE[name]()
    second = first.copy() if copying else MADE[name]()
    for f, k in ((first, "a"), (second, "b")):
        for i, m in enumerate(f.get_family()):
            if m.node is not None:
                m.node.key = f"{k}{i}"
    s = P.Scene(fps=10)
    s.add(OUT["value"], first, second if name in STAY else second.shift((0, -2, 0)))  # a column stays where it is
    for c in change(first, second):
        s.play(c, run_time=.2)
    s.play(OUT["value"].animate.set_value(5.), run_time=.2)
    s.wait(.1)
    return built(s, pld_ir, "copy" if copying else "made")


def built(s, pld_ir, name):
    (tmp := pld_ir.tmp / name).mkdir()
    return _run(s, tmp, pld_ir.exe)


def drawn(ev):
    """What each keyed node has at each frame: its place, whether it shows, and what it shows."""
    return [{k: [np.array([float.fromhex(x) for x in at["world"]]), at["visible"],
                 {p: [float.fromhex(x) if isinstance(x, str) else x for x in v] for p, v in at["properties"].items()}]
             for k, i in ev.ids.items() for at in [nodes[i]]} for nodes in ev.frames]


def alike(a, b):
    assert len(a) == len(b)
    for frame, (x, y) in enumerate(zip(a, b, strict=True)):
        assert x.keys() == y.keys()
        for k in x:
            assert x[k][1] == y[k][1] and x[k][2].keys() == y[k][2].keys(), (frame, k)
            np.testing.assert_allclose(x[k][0], y[k][0], atol=1e-9, err_msg=f"{k} at {frame}")
            for p in x[k][2]:
                np.testing.assert_allclose(x[k][2][p], y[k][2][p], atol=1e-9, err_msg=f"{p} of {k} at {frame}")


@pytest.mark.parametrize("name", list(CHANGES))
def test_a_copy_shows_what_one_made_again_does(pld_ir, name) -> None:
    def change(a, b):
        return CHANGES[name][0](a), CHANGES[name][1](b)

    alike(*(drawn(film(pld_ir, name, copying, change)) for copying in (True, False)))


MADE["on its own"] = lambda: P.VGroup(P.DecimalNumber(1., value_range=(-20, 20)))
MADE["a variable"] = lambda: P.VGroup(P.Variable(1., "x", value_range=(-20, 20)))


def test_a_number_that_was_animated_and_is_copied_changes_apart(pld_ir) -> None:
    alike(*(drawn(film(pld_ir, "on its own", copying, lambda a, b: (P.ChangeDecimalToValue(b[0], 9.), P.ChangeDecimalToValue(a[0], -7.))))
            for copying in (True, False)))


def test_a_variable_and_its_copy_count_apart(pld_ir) -> None:
    alike(*(drawn(film(pld_ir, "a variable", copying, lambda a, b: (b[0].tracker.animate.set_value(9.), a[0].tracker.animate.set_value(-7.))))
            for copying in (True, False)))


def test_a_copy_of_a_copy_and_a_copy_whose_slots_grow(pld_ir) -> None:
    """The copy knows its own format: a value it can't show makes it slots of its own."""
    w = P.ValueTracker(1.)
    g = P.VGroup(P.DecimalNumber(w.value, value_range=(0, 9))).add(w)
    twin = g.copy().copy()
    twin[0].set_value(1234.)
    assert g[0].value_tracker is not twin[0].value_tracker and twin[0]._follow.fmt.int_slots == 4 and g[0]._follow.fmt.int_slots == 1
    assert twin[0].width != g[0].width


@pytest.mark.parametrize("make, number, to", [
    (lambda: (lambda w: P.VGroup(P.DecimalNumber(w.value, value_range=(-20, 20))).add(w))(P.ValueTracker(1.)),
     lambda g: g[0], lambda g, v: g.trackers[0].animate.set_value(v)),
    (lambda: P.DecimalNumber(1., value_range=(-20, 20)), lambda g: g, lambda g, v: P.ChangeDecimalToValue(g, v)),
    (lambda: P.Variable(1., "x", value_range=(-20, 20)), lambda g: g.value, lambda g, v: g.tracker.animate.set_value(v)),
], ids=["of a figure", "alone", "a variable"])
def test_a_copy_after_a_play_starts_where_the_value_stands(pld_ir, make, number, to) -> None:
    g = make()
    s = P.Scene(fps=10)
    s.add(g)
    s.play(to(g, 5.), run_time=.2)
    twin = g.copy()
    s.play(P.Add(twin), to(g, 9.), run_time=.2)
    s.play(to(twin, -4.), run_time=.2)
    s.wait(.1)
    g, twin = number(g), number(twin)
    for x, k in ((g, "a"), (twin, "b")):
        for i, m in enumerate(x._glyphs):
            m.node.key = f"{k}{i}"
    ev = built(s, pld_ir, "scene")
    shown = [[float.fromhex(ev.node(f"{n}{i}", f)["properties"]["choice"][0]) for i in range(len(g._glyphs))] for n, f in
             (("a", 4), ("b", 3), ("b", 6))]
    want = [[float.fromhex(x) for x in digits(pld_ir, v)] for v in (9., 5., -4.)]
    assert shown == want


def digits(pld_ir, v):
    w = P.ValueTracker(v)
    n = P.DecimalNumber(w.value, value_range=(-20, 20))
    for i, m in enumerate(n._glyphs):
        m.node.key = f"n{i}"
    s = P.Scene(fps=10)
    s.add(w, n)
    s.wait(.1)
    ev = built(s, pld_ir, f"digits{v}")
    return [ev.node(f"n{i}", 0)["properties"]["choice"][0] for i in range(len(n._glyphs))]


def test_a_number_whose_value_is_anothers_is_refused_alone() -> None:
    v = P.Variable(1., "x")
    with pytest.raises(NotImplementedError, match=r"follows a value of what holds it, ValueTracker\(1.0\), which is not copied with it.*"
                                                  r"Copy what holds both"):
        v.value.copy()
