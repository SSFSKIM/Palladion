"""Gradients: what each way of writing one says, and the nodes a shape gets for it."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core import nodes as N
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.paint import node as on
from palladion.paint.gradients import LinearGradient, RadialGradient, Stop, _encoded, _mixing


def painted_at(g, p: float) -> list[float]:
    """The colour and opacity a gradient gives at `p`, worked out as the renderer does: premultiplied, in its mix."""
    stops = g.stops
    k = max(i for i, s in enumerate(stops) if s.at <= p) if p >= stops[0].at else 0
    a, b = stops[k], stops[min(k + 1, len(stops) - 1)]
    w = 0.0 if b.at == a.at else min(max((p - a.at) / (b.at - a.at), 0.0), 1.0)
    o = a.opacity + w * (b.opacity - a.opacity)
    if o == 0:
        return [0.0] * 4
    x, y = np.array(_mixing(a.color, g.mix)), np.array(_mixing(b.color, g.mix))
    mixed = (a.opacity * (1 - w) * x + b.opacity * w * y) / o
    return [*(min(max(v, 0.0), 1.0) for v in _encoded(list(mixed), g.mix)), o]


@pytest.mark.parametrize("mix", ["oklab", "srgb", "linear"])
def test_more_colours_paint_the_same(mix) -> None:
    g = LinearGradient({0: "#1b1546", .3: ("#d8467e", .5), 1: ("#ffb45e", 0)}, mix=mix)
    for count in (3, 4, 7, 10):
        more = LinearGradient("#000000", mix=mix)
        more.stops = g.with_count(count)
        assert len(more.stops) == count and set(g.stops) <= set(more.stops)
        for p in np.linspace(0, 1, 23):
            a, b = painted_at(g, p), painted_at(more, p)
            assert np.allclose(a if a[3] > 1e-9 else a[3:], b if a[3] > 1e-9 else b[3:], atol=2e-3), (count, p)


def test_the_ways_to_write_one() -> None:
    a, b, c = P.color("#1b1546"), P.color("#d8467e"), P.color("#ffb45e")
    assert LinearGradient(a, b, c).stops == (Stop(0, a), Stop(.5, b), Stop(1, c))
    assert LinearGradient({0: a, .7: (b, .4)}).stops == (Stop(0, a), Stop(.7, b, .4))
    assert LinearGradient((1.0, 0.0, 0.0), "RED").stops[0].color == P.color("#ff0000")
    assert LinearGradient(a, b) == LinearGradient(a, b) != LinearGradient(a, b, direction=P.RIGHT)
    for wrong, says in ((lambda: LinearGradient([a, b]), "one after another"), (lambda: LinearGradient(), "a colour at least"),
                        (lambda: LinearGradient({.7: a, .2: b}), "rise"), (lambda: LinearGradient(a, (b, 2)), "from 0 to 1"),
                        (lambda: LinearGradient(a, b, direction=P.ORIGIN), "direction"), (lambda: RadialGradient(a, radius=0), "radius"),
                        (lambda: LinearGradient(a, b, start=P.UP), "together"), (lambda: LinearGradient(a, b, mix="hsv"), "mix")):
        with pytest.raises((ValueError, TypeError), match=says):
            wrong()


def colours(g) -> list:
    return [s.color.hex for s in g.stops]


def test_brightness_is_said_like_any_number() -> None:
    line, two, layer = P.Line(brightness=.5), P.VGroup(P.Square(), P.Circle(glow=True)).set_brightness(.4), P.Layer(P.Dot(), brightness=.3)
    assert (line.get_brightness(), [m.node.base("brightness") for m in two], layer.get_brightness()) == (.5, [.4, .4], .3)
    assert P.Text("a", brightness=.5).copy().get_brightness() == .5
    arrow = P.Arrow(P.LEFT, P.RIGHT, brightness=.5)
    assert arrow.tip.get_brightness() == .5 and arrow.set_brightness(.7).tip.get_brightness() == .7
    axes = P.Axes().set_brightness(.5)  # over what its parts have
    assert axes.get_brightness() == .5 and axes.x_axis.get_brightness() == 1
    with pytest.raises(ValueError, match="from 0"):
        line.set_brightness(-1)
    scene = P.Scene()
    scene.add(line, two, layer)
    scene.play(line.animate.set_brightness(.8), layer.animate.set_brightness(1))
    assert line.get_brightness() == .8
    scene.play(P.Transform(two[0], P.Star(brightness=.1)))
    assert two[0].get_brightness() == .1
    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
    moved = [comp.Tracks(k) for k in range(comp.TracksLength()) if comp.Tracks(k).Property() == fb.PropertyId.Brightness]
    assert sorted(comp.Nodes(t.Node()).KindType() for t in moved) == sorted([fb.NodeKind.Path2D, fb.NodeKind.Group, fb.NodeKind.Path2D])


def test_a_colours_own_opacity_counts() -> None:
    g = LinearGradient("#ffffff80", ("#ffffff80", .25), "#102030", P.RED.opacity(.5))
    assert [round(s.opacity, 3) for s in g.stops] == [.502, .25, 1.0, .5]


def test_a_shape_holds_its_gradient_in_its_own_box() -> None:
    box = P.Rectangle(width=4, height=2, fill_color=LinearGradient("#ff0000", "#0000ff", direction=P.UR), fill_opacity=1)
    use = box.node.fill_paint
    assert use.unit == "box" and use.place is None and use.node.parent is box.node
    assert use.node.start[:2] == (0.0, 0.0) and use.node.end[:2] == (1.0, 1.0)
    light = RadialGradient("#ff0000", "#0000ff", focus=.4 * P.UL)
    box.set_fill(light)
    use = box.node.fill_paint
    assert [type(c) for c in box.node.children] == [N.RadialGradient]
    assert use.node.end[:] == (.5, .5, .5) and np.allclose(use.node.start[:], (.3, .7, 0))
    assert colours(box.get_fill_color()) == colours(light) and box.fill_color.radial
    box.set_fill(P.RED)
    assert box.node.children == [] and box.get_fill_color() == P.RED


def test_a_getter_gives_back_what_a_setter_took() -> None:
    g = LinearGradient("#ff0000", ("#0000ff", .25), direction=P.RIGHT, mix="srgb")
    a = P.Square(fill_color=g, fill_opacity=.5, stroke_color=LinearGradient("#00ff00", "#0000ff"))
    assert a.get_fill_color() == g and a.get_color() == g and a.get_fill_opacity() == .5
    b = P.Circle().match_style(a)
    assert b.get_fill_color() == g and b.get_stroke_color() == a.get_stroke_color()
    c = a.copy()
    c.set_fill(P.RED)
    assert a.get_fill_color() == g and c.get_fill_color() == P.RED and c.get_stroke_color() == a.get_stroke_color()
    group = P.VGroup(P.Square(), P.Circle()).set_fill(g, 1)
    assert [m.get_fill_color() for m in group] == [g, g] and group[0].node.fill_paint.node is not group[1].node.fill_paint.node
    faded = P.Square(fill_color=LinearGradient(P.BLACK, P.WHITE), fill_opacity=1).fade_to(P.BLACK, .5)
    assert colours(faded.get_fill_color()) == ["#000000", "#808080"]


def test_manims_list_of_colours() -> None:
    a = P.Square(color=[P.RED, P.BLUE])
    assert a.get_stroke_color().ends == ((1.0, -1.0, 0.0), (-1.0, 1.0, 0.0))  # from the lower right corner, as Manim's
    a.set_sheen_direction(P.RIGHT)
    assert a.get_stroke_color() == LinearGradient(P.RED, P.BLUE, direction=P.RIGHT) == a.get_fill_color()


def test_a_place_in_the_scene_is_where_things_stand_before_the_timeline() -> None:
    hills = P.VGroup(P.Square(2).shift(3 * P.LEFT), P.Square(2).shift(3 * P.RIGHT))
    hills.set_fill(LinearGradient("#ff0000", "#0000ff", direction=P.RIGHT, across=hills), 1)
    hills.shift(P.UP)
    for hill in hills:
        use = hill.node.fill_paint
        assert use.unit == "user" and np.allclose(use.placed(hill.node), (4, 0, 0, 1, 0, 1))
        assert hill.get_fill_color().across is hills
    line = P.Square(2, stroke_color=LinearGradient("#ff0000", "#0000ff", start=P.LEFT, end=P.RIGHT)).shift(P.UP).scale(2)
    assert line.node.stroke_paint.placed(line.node) == (1, 0, 0, 1, 0, 0)
    assert line.node.stroke_paint.node.start[:] == (-1.0, 0.0, 0.0)


@pytest.mark.parametrize("camera", [False, True])
@pytest.mark.parametrize("follow, stands", [
    (lambda m, v, dot: m, (0, 0)), (lambda m, v, dot: m.shift(X.time() * P.RIGHT), (0, 0)), (lambda m, v, dot: m.shift(v.value * P.RIGHT), (3, 0)),
    (lambda m, v, dot: m.shift(dot.live.get_center()), (1, 1)), (lambda m, v, dot: m.always.move_to(dot), (1, 1))])
def test_a_place_in_the_scene_on_what_follows_a_value_is_where_that_begins(camera, follow, stands, monkeypatch) -> None:
    """And whatever part of the scene the camera shows."""
    seen, placed = [], N.PaintUse.placed
    monkeypatch.setattr(N.PaintUse, "placed", lambda use, node: seen.append(placed(use, node)) or seen[-1])
    scene, v, dot = P.Scene(fps=10), P.ValueTracker(3), P.Dot((1, 1, 0))
    follow(sun := P.Square(1, fill_opacity=1, fill_color=RadialGradient(P.RED, P.BLUE, at=(2, 0), radius=1)), v, dot)
    follow(row := P.Square(1, fill_opacity=1), v, dot)
    row.set_fill(LinearGradient(P.RED, P.BLUE, across=row))
    if camera:
        scene.camera.frame.set(width=7).move_to(P.RIGHT)
    scene.add(v, dot, sun, row)
    scene.play(v.animate.set_value(1), dot.animate.shift(P.UP))
    for at in ({}, {"at": .3}):
        scene.to_wire(**at)
        assert np.allclose(seen, [(1, 0, 0, 1, -stands[0], -stands[1]), (.5, 0, 0, .5, 0, 0)])
        seen.clear()


def test_a_colour_turns_into_a_gradient_and_one_into_another() -> None:
    day, dusk = LinearGradient("#3d8bd4", "#bfe3f5"), LinearGradient("#1b1546", "#d8467e", "#ffb45e")
    sky = P.Square(fill_opacity=1)
    first = sky.animate.set_fill(day)
    assert sky.get_fill_color() == P.WHITE  # as it stands before the timeline
    second, third = sky.animate.set_fill(dusk), sky.animate.set_fill(P.RED)
    stops = sky.node.fill_paint.node.stop_list().children
    assert [s.offset for s in stops] == [0.0, .5, 1.0]
    ends = [{(n, prop): v for n, prop, v in on.targets(sky.node, "fill", g)} for g in (day, dusk, P.RED)]
    assert ends[1][stops[1], "fill_color"] == tuple(P.color("#d8467e")) and ends[1][stops[1], "offset"] == (.5,)
    assert {v for (_, prop), v in ends[2].items() if prop == "opacity"} == {(1.0,)}
    scene = P.Scene()
    scene.add(sky)
    scene.play(P.Sequential(first, second, third))
    scene.to_wire()
    for wrong, says in ((RadialGradient("#ffffff", "#000000"), "linear and the other radial"),
                        (LinearGradient("#ffffff", "#000000", start=P.UP, end=P.DOWN), "different places"),
                        (LinearGradient("#ffffff", "#000000", mix="srgb"), "give both the same")):
        with pytest.raises(NotImplementedError, match=says):
            P.Square(fill_color=day).animate.set_fill(wrong)


def test_a_getter_after_a_play_gives_what_the_play_left() -> None:
    class Dusk(P.Scene):
        def construct(self):
            day, dusk = LinearGradient("#3d8bd4", "#bfe3f5"), LinearGradient("#1b1546", "#d8467e", "#ffb45e")
            sky = P.Square(fill_color=day, fill_opacity=1)
            self.add(sky)
            self.play(sky.animate.shift(P.UP))
            assert sky.get_fill_color() == day
            self.play(sky.animate.set_fill(dusk))
            self.got = [colours(sky.get_fill_color()), colours(sky.copy().get_fill_color())]
            self.play(sky.animate.set_fill(P.RED))
            self.got.append(sky.get_fill_color())

    scene = Dusk()
    scene.construct()
    assert scene.got == [["#1B1546", "#D8467E", "#FFB45E"]] * 2 + [P.RED]
    scene.to_wire()


@pytest.mark.parametrize("morph", [P.Transform, P.ReplacementTransform, P.TransformFromCopy, P.FadeTransform])
def test_a_morph_carries_gradients(morph) -> None:
    red, two, three = P.RED, LinearGradient("#3d8bd4", "#bfe3f5"), LinearGradient("#1b1546", "#d8467e", "#ffb45e")
    for one, other in ((red, two), (two, red), (two, three), (three, two)):
        a = P.Square(fill_color=one, fill_opacity=1)
        b = P.Circle(fill_color=other, fill_opacity=1).shift(P.RIGHT)
        scene = P.Scene()
        scene.add(a)
        scene.play(a.animate.set_opacity(.8))
        scene.play(morph(a, b))
        assert scene.to_wire() and scene.to_wire(at=1.5)
    a = P.Square(fill_color=two, fill_opacity=1)
    b = P.Circle(fill_color=RadialGradient("#ffffff", "#000000"), fill_opacity=1)
    if morph is not P.FadeTransform:
        scene = P.Scene()
        with pytest.raises(NotImplementedError, match="linear and the other radial"):
            scene.play(morph(a, b))
            scene.to_wire()


def test_what_follows_a_value_in_a_gradient() -> None:
    x = P.ValueTracker(0)
    sun = P.Circle(fill_opacity=1, fill_color=RadialGradient(
        P.interpolate_color(P.RED, P.BLUE, x.value), ("#ffffff", 1 - x.value), focus=(.5 * x.value, 0)))
    scene = P.Scene()
    scene.add(sun)
    scene.play(x.animate.set_value(1), P.Create(P.Square(fill_color=LinearGradient(P.RED, P.BLUE), fill_opacity=1)))
    assert scene.to_wire() and scene.to_wire(at=.5)


def test_what_takes_one_colour_says_so() -> None:
    g = LinearGradient(P.RED, P.BLUE)
    for wrong in (lambda: P.interpolate_color(g, P.RED, .5), lambda: P.Text("a", color=g), lambda: P.Text("a").set_fill(g),
                  lambda: P.VGroup(P.Square(), P.Text("a")).set_fill(g),
                  lambda: P.Square(fill_color=g).animate.fade_to(P.RED, .5)):
        with pytest.raises((TypeError, NotImplementedError), match="[Gg]radient"):
            wrong()


def test_a_blend_mode() -> None:
    from palladion.ir import schema_fb as fb

    a = P.Circle(blend="screen")
    assert a.node.blend == a.copy().node.blend == fb.BlendMode.Screen
    assert [m.node.blend for m in P.VGroup(P.Square(), P.Circle()).set_blend("multiply")] == [fb.BlendMode.Multiply] * 2
    with pytest.raises(ValueError, match='"soft-light"|soft-light'):
        a.set_blend("burn")
    for name, mode in (("hard-light", "HardLight"), ("color-dodge", "ColorDodge"), ("color-burn", "ColorBurn"), ("difference", "Difference"),
                       ("exclusion", "Exclusion"), ("hue", "Hue"), ("saturation", "Saturation"), ("color", "Color"), ("luminosity", "Luminosity"),
                       ("plus-lighter", "PlusLighter")):
        assert P.Circle(blend=name).node.blend == getattr(fb.BlendMode, mode)
    with pytest.raises(NotImplementedError, match="does not change during the scene"):
        a.animate.set_blend("plus")
    scene = P.Scene()
    scene.add(a)
    with pytest.raises(NotImplementedError, match="different blend modes"):
        scene.play(P.Transform(a, P.Square()))
        scene.to_wire()


def test_a_layout_measures_a_group_with_a_gradient() -> None:
    from palladion.layout.measure import _group_extent
    from palladion.layout.projection import still_group

    plain, painted = (N.Group(P.Circle(fill_color=c, fill_opacity=1).node, P.Square().shift(P.RIGHT).node)
                      for c in (P.RED, LinearGradient(P.RED, P.BLUE)))
    assert _group_extent(painted, painted, dict) == _group_extent(plain, plain, dict)
    assert [len(c.children) for c in still_group(painted, frozenset()).children] == [0, 0]


def test_a_copy_lies_across_its_own_group_and_keeps_its_light() -> None:
    hills = P.VGroup(P.Square(2).shift(3 * P.LEFT), P.Square(2).shift(3 * P.RIGHT))
    hills.set_fill(LinearGradient(P.RED, P.BLUE, direction=P.RIGHT, across=hills), 1)
    more = hills.copy().shift(12 * P.RIGHT)
    assert np.allclose(more[0].node.fill_paint.placed(more[0].node), (4, 0, 0, 1, 12, 0))

    class Copied(P.Scene):
        def construct(self):
            ball = P.Circle(fill_opacity=1, fill_color=LinearGradient(P.RED, P.BLUE, start=P.UP, end=P.DOWN))
            self.add(ball)
            self.play(ball.animate.shift(3 * P.RIGHT))
            self.twin = ball.copy()
            assert self.twin.get_fill_color() == ball.get_fill_color()
            self.play(P.Add(self.twin))
            self.play(self.twin.animate.set_fill(LinearGradient(P.RED, P.GREEN, P.BLUE, start=P.UP, end=P.DOWN)))

    scene = Copied()
    scene.construct()
    twin = scene.twin.node
    assert np.allclose(on._through(on._scene_from_local(twin), twin.fill_paint.placed(twin)), (1, 0, 0, 1, 3, 0))
    scene.to_wire()


def test_a_list_of_colours_turns_on_a_copy_and_in_a_play() -> None:
    a = P.Square(color=[P.RED, P.BLUE]).copy()
    turned = LinearGradient(P.RED, P.BLUE, direction=P.RIGHT)
    b = P.Circle().match_style(a).set_sheen_direction(P.RIGHT)
    assert b.get_stroke_color() == turned != a.get_stroke_color()

    class Turned(P.Scene):
        def construct(self):
            self.add(a)
            self.play(a.animate.set_sheen_direction(P.RIGHT))
            self.got = a.get_stroke_color()

    scene = Turned()
    scene.construct()
    assert scene.got == turned


def test_a_gradient_of_a_later_animation_does_not_count_in_a_morph() -> None:
    a, b, group = P.Square(fill_opacity=1), P.Circle(fill_opacity=1), P.VGroup(P.Square(), P.Circle().shift(P.UP))
    scene = P.Scene()
    scene.add(a)
    scene.play(P.ReplacementTransform(a, b))
    scene.play(b.animate.set_fill(LinearGradient(P.RED, P.BLUE, across=group)))
    assert scene.to_wire()


def test_a_gradient_that_follows_a_value_comes_back_whole() -> None:
    class Followed(P.Scene):
        def construct(self):
            x = P.ValueTracker(0)
            sun = P.Circle(fill_opacity=1, fill_color=RadialGradient(P.interpolate_color(P.RED, P.BLUE, x.value), P.WHITE))
            self.add(sun)
            self.play(sun.animate.set_fill(P.GREEN))
            self.got = sun.get_fill_color()

    scene = Followed()
    scene.construct()
    with pytest.warns(UserWarning):
        scene.to_wire()
    assert isinstance(scene.got, RadialGradient) and scene.got.stops[1].color == P.WHITE


def test_what_draws_a_shape_in_its_place_has_its_gradient() -> None:
    dot = P.Dot()
    trail = P.TracedPath(dot.get_center, stroke_color=[P.BLUE, P.YELLOW])
    scene = P.Scene()
    scene.add(dot, trail)
    scene.play(dot.animate.shift(P.RIGHT))
    assert scene.to_wire().count(b"StrokeGradient") >= 1
    few = P.VGroup(P.Square(fill_color=LinearGradient(P.RED, P.BLUE), fill_opacity=1))
    many = P.VGroup(*(P.Circle(fill_color=LinearGradient(P.RED, P.GREEN), fill_opacity=1).shift(k * P.RIGHT) for k in range(3)))
    for a, b in ((few, many), (many.copy(), few.copy())):
        scene = P.Scene()
        scene.add(a)
        scene.play(P.Transform(a, b))
        assert scene.to_wire()
