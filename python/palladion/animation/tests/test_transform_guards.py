"""What a change of shape takes and leaves of an object that is not whole, still or as it was made."""

import numpy as np
import pytest

import palladion as P
from palladion.ir.diagnostics import DiagnosticError
from palladion.mobject import using_measure_provider

from . import golden, morph_golden
from .test_transform_owned_build import _run
from .test_transform_typeset_build import daemon, release  # noqa: F401


def _scene(source, *items):
    scene = P.Scene(fps=30)
    scene.add(source)
    scene.timeline = P.Sequential(*items)
    return scene


def test_a_write_after_a_transform_draws_all_the_object_looks_like(pld_ir, tmp_path):
    """The circle is still one member, whatever it looks like: a write of one member's length and lag, and the
    squares that belong to it are drawn with it."""
    a, b = P.Circle(), P.VGroup(*(P.Square().shift(3 * i * P.RIGHT) for i in range(15)))
    change, write = P.Transform(a, b, run_time=1 / 30), P.Write(a, key="w")
    ev = golden.Evaluated(pld_ir, _scene(a, change, write, P.Wait(1 / 30)), tmp_path)
    nodes = golden.drawers(change)
    assert len(nodes) == 15 and ev.spans["w"] == (1, 31)
    for f in range(2, 32):
        first = ev.points(a.node, f)
        for i, n in enumerate(nodes):
            np.testing.assert_allclose(ev.points(n, f), first + 3 * i * np.asarray(P.RIGHT), atol=golden.TOL)
            assert ev.style(n, f).tolist() == ev.style(a.node, f).tolist()
    assert golden.drawn_apart(golden.drawn_curves(ev.points(a.node, 31), 1e-9),
                              np.asarray(b[0].points).reshape(-1, 4, 3), golden.TOL) <= golden.TOL


@pytest.mark.parametrize("trimmed", ["as made", "by a play"])
def test_a_trimmed_target_gives_what_it_draws(trimmed, pld_ir, tmp_path):
    """Half a triangle, repeated or not: the object ends as what is seen of the target."""
    b, one, two = P.Triangle(key="b"), P.Square(key="one"), P.VGroup(P.Square(key="two"), P.Circle())
    scene = P.Scene(fps=30)
    scene.add(b, one, two)
    if trimmed == "as made":
        b.node.trim_end = 0.5
        scene.play(P.Wait(1 / 30))
    else:
        scene.play(P.Create(b, rate_func=lambda t: t / 2, run_time=1 / 30))
    scene.play(P.Transform(one, b, run_time=.1), P.Transform(two, b, run_time=.1))
    scene.play(P.Wait(1 / 30))
    ev = golden.Evaluated(pld_ir, scene, tmp_path)
    want = golden.drawn_curves(ev.points("b", 4), 1e-9)
    assert len(want) == 2  # the first side and half of the second
    for k in ("one", "two"):
        assert golden.drawn_apart(golden.drawn_curves(ev.points(k, 4), 1e-9), want, golden.TOL) <= golden.TOL


def test_a_failed_compile_leaves_the_objects_as_they_were():
    a, b, c = P.Circle(), P.VGroup(P.Square(), P.Circle()), P.Triangle().set_blend("screen")
    first = P.Transform(a, b)
    scene = _scene(a, first, P.Transform(a, c))

    def export():
        return scene.to_wire()

    with pytest.raises(NotImplementedError, match="different blend modes"):
        export()
    assert not a.submobjects and c.node.parent is None and not a.node.drawings and not a.node.children
    scene.timeline = P.Sequential(first)
    assert export() == export()


def test_a_plot_that_follows_a_tracker_goes_from_the_curve_it_shows(pld_ir, tmp_path):
    """The outline at the start is the one of that instant, and the square it has become follows nothing."""
    from palladion.mobject import RecordedBoxes
    from palladion.plot import Axes

    def film(value, *plays):
        with using_measure_provider(RecordedBoxes(default=(-0.3, -0.35, 0.3, 0.35))):
            ax, v = Axes(), P.ValueTracker(value)
            g = ax.plot(lambda x: v.get_value() * x ** 2 / 4, key="g")
            s = P.Scene(fps=30)
            s.add(ax, g, v)
            s.timeline = P.Sequential(*(p(g, v) for p in plays))
            return golden.Evaluated(pld_ir, s, tmp_path, name=f"at{value}")

    def raised(g, v):
        return v.animate(run_time=1 / 30).set_value(.5)

    def change(g, v):
        return P.Transform(g, P.Square(), run_time=.5)

    moved, still = film(1., raised, change, raised, raised), film(.5, change)
    for f in range(15):
        np.testing.assert_allclose(moved.points("g", 1 + f), still.points("g", f), atol=golden.TOL)
    np.testing.assert_allclose(moved.points("g", 17), moved.points("g", 16), atol=golden.TOL)


@pytest.mark.parametrize("cls", [P.Transform, P.TransformMatchingTex, P.ReplacementTransform])
def test_a_label_that_follows_changes_where_it_stands(cls, release, pld_ir, tmp_path):
    dot, a, b = P.Dot(key="dot"), P.MathTex("x", "=", "1"), P.MathTex("x", "=", "2")
    for label in (a, b) if cls is P.ReplacementTransform else (a,):
        label.always.next_to(dot, P.UP)
    if cls is not P.ReplacementTransform:
        b.next_to(dot, P.UP)
    s = P.Scene(fps=10)
    s.add(dot, a)
    change = cls(a, b, rate_func=P.linear)
    s.timeline = P.Sequential(change, dot.animate.shift(P.RIGHT), P.Wait(.1))
    ev = _run(s, tmp_path, pld_ir)
    kept = [n for n in golden.drawers(change) if ev.index[id(n)] in morph_golden.seen(ev, 10)]
    ends = [ev.points(n, 10) for n in kept]
    assert len(kept) == 3
    for f in range(11):  # the letters that stay never leave their place above the dot
        x, equals = (ev.points(n, f) for n in kept[:2])
        assert abs(x[:, 0].max() - ends[0][:, 0].max()) < .1 and abs(equals[:, 1].max() - ends[1][:, 1].max()) < .1
    for n, end in zip(kept, ends, strict=True):
        np.testing.assert_allclose(ev.points(n, 20), end + P.RIGHT, atol=2e-5)


@pytest.mark.parametrize("cls", [P.Transform, P.TransformMatchingTex])
def test_a_target_that_follows_and_is_never_shown_is_refused_at_the_line(cls):
    """Manim never updates an object that is not on the screen."""
    from palladion.tex.tests.conftest import FakeStructures

    with using_measure_provider(FakeStructures()):
        dot, a, b = P.Dot(key="dot"), P.MathTex("x", "=", "1", key="a"), P.MathTex("x", "=", "2", key="b")
        b.always.next_to(dot, P.UP)
        s = _scene(dot, cls(a, b), dot.animate.shift(P.RIGHT))
        s.add(a)
        with pytest.raises(DiagnosticError, match=r"nothing puts on screen, and MathTex 'b' holds a value that follows Dot "
                                                  r"'dot'.*`mob.f\(...\)` in place of `mob.always.f\(...\)`"):
            s.to_wire()
