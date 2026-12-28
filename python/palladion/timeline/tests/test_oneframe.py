"""One frame's own wire (`Scene.to_wire(at=...)`, timeline/oneframe.py) draws what the whole
scene's package draws at that frame: the same `frame_key`. `oneframe_plugin.py` puts every
scene of the suite to this test."""

from __future__ import annotations

from fractions import Fraction
from pathlib import Path

import pytest

import palladion as P
from palladion.core import Camera
from palladion.expr import time
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.mobject.typeset import using_measure_provider
from palladion.runner import DaemonMeasure

from .oneframe_plugin import Builder, compare, wire as _wire
from .test_camera_emitters import daemon  # noqa: F401 (private build runtime)

STONE = Path(__file__).resolve().parents[2] / "shader/tests/look/stone.slang"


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


def _warp_of_a_moved_shape(s):
    a = P.Square(.5)
    s.add(a)
    s.play(a.animate.shift(P.RIGHT))
    s.play(P.ApplyMatrix([[2, 0], [0, 1]], a))
    s.play(a.animate.move_to(P.ORIGIN))


def _starts_from_anothers(s):
    """A value that follows another's until a change starts from it, which then is set anew."""
    a, b, t = P.Square(.5), P.Circle(.3).shift(P.UP), P.ValueTracker(0.)
    b.always.next_to(a, P.UP)
    s.add(a, b, t)
    s.play(a.animate.shift(P.RIGHT))
    s.play(b.animate.shift(P.UP))
    s.play(a.animate.move_to(2 * P.LEFT))
    s.play(b.animate.shift(P.LEFT))


def _morph_into_what_a_spring_moves(s):
    a, d, b = P.Square(.5), P.Dot(P.UP), P.Circle(.4)
    b.always.next_to(d, P.RIGHT)
    s.add(a, d)
    spring = P.SpringTo(d, 2 * P.UP, stiffness=40, damping=6, run_time=1)
    s.timeline = P.Parallel(P.ReplacementTransform(a, b, run_time=2), P.Sequential(P.Wait(1), spring))


def _reads_a_moment_ago(s):
    """A value and a place of an earlier play, a delay that grows along a curve, and an action's own clock."""
    from palladion import expr as X

    x, dot = P.ValueTracker(0), P.Dot(P.DOWN)
    s.add(dot, P.Dot([X.ago(x.value, .5), 1, 0]), P.Dot(X.ago(dot.live.get_center(), .7) + P.UP),
          P.ParametricFunction(lambda u: (u, X.ago(x.value, u / 2), 0), t_range=(0, 3)))
    s.play(x.animate.set_value(2))
    s.play(go := dot.animate.shift(P.RIGHT), x.animate.set_value(1))
    s.play(P.Add(P.Square(X.maximum(X.time(since=go), .1))))
    s.wait(1)


def _coloured_by_height(s):
    """A surface's colours run over the range that its height has in every frame that shows it."""
    camera, grown = Camera(), P.ValueTracker(0.)
    camera.translation = (.5, .5, 5.)
    sheet = P.ParametricSurface(lambda u, v: (u, v, grown.live.get_value() * u * v), resolution=4)
    other = P.ParametricSurface(lambda u, v: (u + 1, v, time() * u), resolution=4)
    s.add(P.Mobject(camera), grown, sheet)
    s.play(grown.animate.set_value(1))
    s.play(P.FadeIn(other), sheet.animate.shift(.2 * P.RIGHT))
    s.play(P.FadeOut(sheet))
    s.play(grown.animate(run_time=0).set_value(0), P.Add(sheet))
    s.play(grown.animate.set_value(3), P.FadeOut(other))


def _under_lamps(s):
    """A lamp measured as it comes on, by what moved before, and one whose numbers move."""
    ball, sun = P.Sphere(radius=.3), P.Lamp(direction=(1, 0, 1), strength=.5)
    s.add(ball, sun)
    s.play(ball.animate.shift(P.RIGHT))
    panel = P.Lamp(ball, size=(1, 1), aim=(0, 0, -2))
    s.play(P.FadeIn(P.Group(panel)))
    s.play(ball.animate.shift(P.OUT), panel.animate.set(size=(2, 1), strength=2))
    s.play(P.Rotate(sun, 1, axis=P.UP), panel.animate.aim_at(ball))
    s.play(P.FadeOut(panel))


def _in_a_lit_room(s, *moves):
    """What the surfaces send on is measured from all that ever moves in the light, whatever of it the frame shows moving. The dot
    makes each frame another one."""
    dot, ball, floor = P.Dot(3 * P.UP), P.Sphere(radius=.5, color=P.RED).shift(P.OUT), P.Box(6, 6, .1)
    s.camera.set(azimuth=.5, elevation=.5)
    s.add(floor, ball, dot.fix_in_frame())
    for move in moves:
        s.play(move(ball) if move else P.Wait(.4), dot.animate(run_time=.4).shift(.1 * P.RIGHT))


def _at_rest_by_then(s):
    _in_a_lit_room(s, lambda b: b.animate(run_time=.4).shift(P.RIGHT), None, None)


def _moved_later(s):
    _in_a_lit_room(s, None, None, lambda b: b.animate(run_time=.4).shift(P.RIGHT), lambda b: P.FadeOut(b, run_time=.4))


def _coloured_later(s):
    _in_a_lit_room(s, None, None, lambda b: b.animate(run_time=.4).set_color(P.BLUE))


def _glows_for_a_while(s):
    """By a value that its material reads, over by the end."""
    heat = P.ValueTracker(0.)
    lamp = P.Sphere(radius=.3, emission=P.ORANGE, emission_strength=heat.value).shift(P.UP + P.OUT)
    s.add(heat, lamp)
    _in_a_lit_room(s, None, lambda _: heat.animate(run_time=.4).set_value(3), None)


def _cut_later(s):
    whole, knife = P.Sphere(radius=.6).shift(P.UP + P.OUT), P.Box(1, 1, 1).shift(2 * P.UP + P.OUT)
    s.add(whole.cut_by(knife))
    _in_a_lit_room(s, None, None, lambda _: knife.animate(run_time=.4).shift(.6 * P.DOWN))


def _glows_inside(s):
    """With no lamp at all: its light is what a shader says."""
    s.add(P.Sphere(radius=.4, color=P.BLUE, material=P.ShaderMatter(STONE.with_name("inside.slang"), "Pulse", glow=P.RED)).shift(P.UP + P.OUT))
    _in_a_lit_room(s, None, None, lambda b: b.animate(run_time=.4).shift(P.RIGHT))


def _shaded_by_a_value(s):
    grain = P.ValueTracker(.2)
    stone = P.ShaderMaterial(STONE, "Marble", grain=grain.value, stone=P.WHITE, vein=P.BLUE, polish=.5)
    s.add(grain, P.Sphere(radius=.4, material=stone).shift(P.UP + P.OUT))
    _in_a_lit_room(s, lambda _: grain.animate(run_time=.4).set_value(.6), None, None)


def _plot_that_values_move(s, lead=.5):
    """A curve that moves is cut once for several frames, which say nothing of what comes before or after its move."""
    from palladion import expr as X

    dot, near = P.Dot(3 * P.UP), P.Dot()
    ax, v, w = P.Axes((-3, 3), (-2, 2)), P.ValueTracker(0.), P.ValueTracker(1.)
    s.add(dot, near, ax)
    s.play(dot.animate.shift(P.RIGHT), run_time=lead)
    s.add(ax.plot(lambda x: w.live.get_value() * X.sin(3 * x + v.live.get_value()) + near.live.get_center()[0]))
    s.play(v.animate.set_value(1), run_time=.4)
    s.play(v.animate.set_value(3), run_time=.5)
    s.play(v.animate(run_time=1.2).set_value(0), P.Succession(P.Wait(.5), w.animate(run_time=.5).set_value(.4)))
    s.play(P.Indicate(near), run_time=.5)  # which leaves nothing behind
    s.play(near.animate.shift(P.RIGHT), run_time=.6)
    s.wait(.2)


@pytest.mark.usefixtures("needs_solver", "daemon")
@pytest.mark.parametrize("make", [_folded, _moved_binding, _traced, _zoomed, _letters, _updaters, _captured, _morphs,
                                  _camera, _warp_of_a_moved_shape, _starts_from_anothers,
                                  _morph_into_what_a_spring_moves, _reads_a_moment_ago, _coloured_by_height,
                                  _plot_that_values_move, _under_lamps, _at_rest_by_then, _moved_later, _coloured_later,
                                  _glows_for_a_while, _cut_later])
def test_one_frame_alone_is_the_whole_scenes(tmp_path, make) -> None:
    s = P.Scene(fps=10)
    builder = Builder(tmp_path.resolve())
    with using_measure_provider(DaemonMeasure(builder.runner.connect)):
        make(s)
        got = compare(s, builder, 12)
    assert got["moves"] > 3 and not got["wrong"] and got["whole_same"], got


@pytest.mark.usefixtures("needs_solver", "daemon")
@pytest.mark.parametrize("make, lamps", [(_shaded_by_a_value, True), (_glows_inside, False)])
def test_one_frame_alone_has_the_light_of_all_that_a_shader_is_given(tmp_path, make, lamps) -> None:
    """`pld-ir keys` asks no shader, so the measured light itself is compared."""
    s, builder = P.Scene(fps=10, default_lights=lamps), Builder(tmp_path.resolve())
    make(s)

    def sent(wire) -> tuple:
        file = builder.folder / "lit.pldn"
        assert builder.runner.build(wire, file, show=False), builder.runner.report["jobs"][-1]["diagnostics"]
        package = container.read(file.read_bytes())
        light = fb.ScenePackage.GetRootAs(package.ir).Baked().SentLight()
        return light.FramesAsNumpy().tolist(), light.PlacesLength(), light.LightsLength(), package.resources[light.Numbers().Index()]

    whole = sent(_wire(s))
    assert whole[1] and all(sent(_wire(s, Fraction(f, 10))) == whole for f in (0, 5, 11))


@pytest.mark.usefixtures("needs_solver", "daemon")
def test_a_longer_play_before_a_plot_moves_leaves_its_frames_as_they_were(tmp_path) -> None:
    """So a finished video keeps what it has of them when its beginning is edited."""
    builder, tails = Builder(tmp_path.resolve()), []
    for frames in (15, 16, 21, 23):
        s = P.Scene(fps=30)
        with using_measure_provider(DaemonMeasure(builder.runner.connect)):
            _plot_that_values_move(s, frames / 30)
            keys, why = builder.keys(_wire(s))
        assert len(set(keys)) > 90, why
        tails.append(keys[frames + 1:])
    assert all(t == tails[0] for t in tails)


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


def test_a_scene_of_no_length_has_a_first_frame() -> None:
    s = P.Scene(fps=10)
    s.play(P.Add(P.Square()))
    assert _wire(s, Fraction(0)) == _wire(s)
