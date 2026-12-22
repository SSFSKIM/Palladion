"""One frame's own wire (`Scene.to_wire(at=...)`, timeline/oneframe.py) draws what the whole
scene's package draws at that frame: the same `frame_key`. `oneframe_plugin.py` puts every
scene of the suite to this test."""

from __future__ import annotations

from fractions import Fraction

import pytest

import palladion as P
from palladion.core import nodes as N
from palladion.core.timing import make_interval
from palladion.expr import Expr, Op
from palladion.mobject.typeset import using_measure_provider
from palladion.runner import DaemonMeasure
from palladion.timeline import oneframe

from .oneframe_plugin import Builder, compare, wire as _wire
from .test_camera_emitters import daemon  # noqa: F401 (private build runtime)


def _folded(s):
    a = P.Square()
    s.add(a)
    s.timeline = P.Sequential(*(P.Succession(*(a.animate(rate_func=P.linear).shift(.3 * P.RIGHT) for _ in range(3)),
                                             lag_ratio=0) for _ in range(4)))


def _moved_binding(s):
    """A dot at a live chart point, in a group that is moved, scaled and turned."""
    x, ax = P.ValueTracker(0.), P.Axes((-1, 5), (-1, 5), x_length=5, y_length=4)
    dot = P.Dot(ax.c2p(x.value, x.value * .5))
    name = P.Text("p")
    name.always.next_to(dot, P.UP, buff=.1)
    group = P.VGroup(ax, dot)
    s.add(x, group, name)
    s.play(group.animate.shift(P.RIGHT))
    s.play(group.animate.scale(.5), x.animate.set_value(3))
    s.play(P.Rotate(group, .4), P.Indicate(name))
    s.play(x.animate.set_value(1))


def _traced(s):
    dot = P.Dot(2 * P.RIGHT)
    s.add(P.TracedPath(dot, stroke_color=P.YELLOW), dot)
    s.play(dot.animate.shift(P.UP))
    s.play(dot.animate(run_time=0).move_to(3 * P.LEFT))
    s.play(P.Rotate(dot, 2, about_point=P.ORIGIN))


def _zoomed(s):
    view = P.LiveRange((0, 4), (1, 2))
    ax = P.Axes(view, (0, 8), x_length=8, y_length=4, tips=False, axis_config={"include_numbers": True})
    curve = ax.plot(lambda x: 2 * x)
    s.add(ax)
    s.play(P.Create(curve))
    s.play(view.to((1, 2)))
    s.play(P.FadeIn(ax.get_area(curve)))
    s.play(view.to((0, 4)))


def _letters(s):
    text = P.Text("a caption long enough to need three lines of it", font_size=40)
    stack = P.Flex(text, P.Text("under", font_size=30), direction="column", gap=.3, width=5.)
    s.add(stack)
    s.play(P.Write(text))
    s.play(stack.animate.shift(P.UP))
    s.play(P.FadeOut(stack))


def _updaters(s):
    """Steps, whose value at a frame is that of every frame before it."""
    a, b, t = P.Dot(P.LEFT), P.Square(.5), P.ValueTracker(0.)
    b.add_updater(lambda m, dt: m.rotate(dt).next_to(a, P.RIGHT))
    s.add(a, b, t)
    s.play(a.animate.shift(P.UP), t.animate.set_value(1))
    s.wait(.5)
    s.play(a.animate.shift(P.DOWN))


def _captured(s):
    """Changes that start from what others left, one of them instant, and take each other's box."""
    a, b = P.Square(.6), P.Circle(.3)
    s.add(a, b)
    s.play(a.animate.shift(P.RIGHT))
    s.play(a.animate(run_time=0).shift(P.UP))
    s.play(b.animate.next_to(a, P.RIGHT), a.animate.set_opacity(.5))
    s.play(P.LaggedStart(a.animate.scale(2), b.animate.move_to(a), lag_ratio=.3))
    s.play(P.Indicate(a))
    s.play(P.FadeOut(a), P.Circumscribe(b))


def _morphs(s):
    a, b, c = P.Square(), P.Circle().shift(P.RIGHT), P.MathTex("a^2 + b^2")
    s.play(P.Create(a))
    s.play(P.Transform(a, b))
    s.play(P.FadeOut(a), P.Write(c))
    d = P.MathTex("c^2 = a^2 + b^2")
    s.play(P.TransformMatchingTex(c, d))
    s.play(P.FadeOut(c))


def _camera(s):
    a = P.Square().shift(P.LEFT)
    s.add(a, P.Dot())
    s.play(s.camera.frame.animate.scale(.5).move_to(a))
    s.play(a.animate.shift(2 * P.RIGHT))
    s.play(s.camera.frame.animate.scale(2))


@pytest.mark.usefixtures("needs_solver", "daemon")
@pytest.mark.parametrize("make", [_folded, _moved_binding, _traced, _zoomed, _letters, _updaters, _captured, _morphs,
                                  _camera])
def test_one_frame_alone_is_the_whole_scenes(tmp_path, make) -> None:
    s = P.Scene(fps=10)
    builder = Builder(tmp_path.resolve())
    with using_measure_provider(DaemonMeasure(builder.runner.connect)):
        make(s)
        got = compare(s, builder, 12)
    assert got["moves"] > 3 and not got["wrong"] and got["whole_same"], got


def test_only_what_the_frame_reaches_is_written() -> None:
    s, a, b = P.Scene(fps=10), P.Dot(key="one"), P.Dot(key="another")
    s.add(a)
    s.play(a.animate.shift(P.RIGHT))
    s.play(P.FadeOut(a))
    s.play(P.FadeIn(b))
    whole, one = _wire(s), _wire(s, Fraction(1, 2))
    assert b"one" in one and b"another" in whole and b"another" not in one


def test_what_the_whole_scene_refuses_is_left_to_it() -> None:
    s = P.Scene(fps=10)
    s.add(P.Square())
    s.timeline = P.Sequential(P.Wait(1), P.Indicate(P.Circle()))
    assert _wire(s, Fraction(1, 2))
    with pytest.raises(ValueError, match="never on screen"):
        _wire(s)


def test_a_time_past_the_end_is_the_last_frame() -> None:
    s = P.Scene(fps=10)
    a = P.Square()
    s.add(a)
    s.play(a.animate.shift(P.UP))
    assert _wire(s, Fraction(9)) == _wire(s, Fraction(9, 10))


def test_a_deferred_clip_is_traced_at_its_first_read_and_ends_as_a_value() -> None:
    n, calls = N.Path([0, 1], [[0, 0], [1, 0]]), []
    during = make_interval(1.0)

    def turn(p, x, y, z):
        calls.append(p)
        return x + p, y, z * 2

    with N.deferring():
        clip = n.progress("translation", turn, during=during)
        plain = n.tween("opacity", to=0.5, during=during, start=1.0)
    assert not calls and isinstance(clip, N.DeferredClip) and plain.rate is None
    end = clip.ended()
    assert calls == [1.0] and type(end) is N.Clip and not [e for e in _all(end.expr) if e.op == Op.Param and not e.index]
    assert len(clip.expr) == 3 and clip.expr is clip.expr and len(calls) == 2
    assert type(n.progress("translation", turn, during=during)) is N.Clip


def _all(exprs):
    return oneframe._exprs(exprs) + [x for e in exprs for x in _all(e.args)]
