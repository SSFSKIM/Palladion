"""`Layer`: a group drawn as one picture, with a place and an opacity of its own."""

from __future__ import annotations

import numpy as np
import pytest

import palladion as P
from palladion.core.tests.test_lights import package
from palladion.ir import schema_fb as fb


def square(x=0., **kw):
    return P.Square(1, fill_opacity=1, stroke_width=0, **kw).shift(x * P.RIGHT)


def built(*plays, on=()):
    """The scene of `plays` with `on` on it, written; a play is an animation or a list of them."""
    scene = P.Scene()
    scene.add(*on)
    for p in plays:
        scene.play(*p) if isinstance(p, list) else scene.play(p)
    scene.to_wire()
    return scene


def test_a_layer_holds_a_place_a_size_and_an_opacity_of_its_own() -> None:
    a, b = square(-1), square(1)
    layer = P.Layer(a, b, opacity=.5)
    assert layer.node.isolate and [c for c in layer.node.children] == [a.node, b.node]
    assert layer.get_opacity() == .5 and a.get_opacity() == 1
    points = a.node.points.copy()
    layer.shift(P.UP).scale(2).rotate(90 * P.DEGREES)
    assert np.array_equal(a.node.points, points)
    assert np.allclose(a.get_center(), (0, -1, 0)) and np.allclose(b.get_center(), (0, 3, 0)) and np.isclose(a.width, 2)
    assert np.isclose(layer.height, 6) and layer[0] is a and len(layer) == 2
    layer.set_opacity(1).set_fill(P.RED, .3)
    assert a.get_fill_opacity() == .3 and layer.get_opacity() == 1


def test_what_joins_or_leaves_stays_where_it_was_drawn() -> None:
    layer = P.Layer(square()).shift(2 * P.UP).rotate(30 * P.DEGREES).scale(.5)
    late = square(3)
    layer.add(late)
    assert np.allclose(late.get_center(), (3, 0, 0)) and np.isclose(late.width, 1)
    layer.shift(P.RIGHT)
    assert np.allclose(late.get_center(), (4, 0, 0))
    inner = P.Layer(square(1)).shift(P.UP)
    layer.add(inner)
    part = inner[0]
    assert np.allclose(part.get_center(), (1, 1, 0))
    layer.remove(inner)
    assert np.allclose(part.get_center(), (1, 1, 0)) and np.allclose(late.get_center(), (4, 0, 0))
    layer.remove(late)
    assert np.allclose(late.get_center(), (4, 0, 0)) and late.node.parent is None
    v = P.ValueTracker(0)
    moving = P.Layer(square()).shift(v.get_value() * P.RIGHT)
    with pytest.raises(ValueError, match="follows a value"):
        moving.add(square(2))
    with pytest.raises(ValueError, match="layout"):
        item = P.Layer(square())
        P.Flex(item, square())
        item.add(square(2))


def test_a_clip_and_a_mask_are_beside_the_parts() -> None:
    card, iris, words = square(), P.Circle(2), P.VGroup(square(-1), square(1))
    layer = P.Layer(card, clip=iris, mask=words, mask_by="luminance", blend="screen")
    node = layer.node
    assert layer.clip is iris and layer.mask.submobjects == [words] and layer.submobjects == [card]
    assert [c.group_part for c in node.children] == [fb.Part.Clip, fb.Part.Content, fb.Part.Mask]
    assert node.mask_kind == fb.MaskKind.Luminance and node.blend == fb.BlendMode.Screen
    assert np.isclose(layer.width, 1)
    layer.set_color(P.BLUE).shift(P.UP)
    assert iris.get_color() != P.BLUE == card.get_color() and np.allclose(iris.get_center(), P.UP)
    other = layer.copy()
    assert other.clip is not iris and other.clip.node.parent is other.node and other.clip.node is other.node.children[0]
    layer.set_clip(None)
    assert iris.node.parent is None and iris.node.group_part == fb.Part.Content
    with pytest.raises(TypeError, match="Union"):
        layer.set_clip(P.VGroup(square(), square()))
    with pytest.raises(ValueError, match="copy"):
        P.Layer(square(), clip=other.clip)
    with pytest.raises(NotImplementedError, match="layer.clip.animate"):
        P.Layer(card.copy(), clip=square()).animate.set_clip(square())


def written(scene) -> dict:
    """The properties the package moves of each type of node."""
    c, out = package(scene).Composition(), {}
    names = {v: k for k, v in vars(fb.PropertyId).items() if isinstance(v, int)}
    for t in (c.Tracks(i) for i in range(c.TracksLength())):
        out.setdefault(c.Nodes(t.Node()).TypeName().decode(), set()).add(names[t.Property()])
    return out


def test_a_layer_fades_moves_and_opens() -> None:
    layer = P.Layer(square(-.3), square(.3, color=P.BLUE), clip=P.Circle(.5))
    scene = P.Scene()
    scene.play(P.FadeIn(layer))
    scene.play(layer.animate.set_opacity(.4).shift(P.UP), layer.clip.animate.scale(4), layer[0].animate.set_color(P.RED))
    assert layer.get_opacity() == .4 and np.allclose(layer[1].get_center(), (.3, 1, 0)) and np.isclose(layer.clip.width, 4)
    scene.play(P.FadeOut(layer))
    scene.play(P.FadeIn(layer))
    assert layer.get_opacity() == .4
    moved = written(scene)
    assert {"Opacity", "LayerOpacity", "Translation"} <= moved["Layer"] and "Scale" in moved["Circle"]
    assert not {"FillOpacity", "StrokeOpacity", "Opacity", "Translation"} & moved["Square"]


def test_its_opacity_follows_a_value_and_is_read() -> None:
    v = P.ValueTracker(1)
    layer = P.Layer(square(), opacity=v.get_value())
    shade = P.Layer(square(2)).set_opacity(1 - layer.live.get_opacity())
    built([v.animate.set_value(0)], on=(layer, shade))
    blinks = P.Layer(square())
    blinks.add_updater(lambda m, dt: m.set_opacity(m.get_opacity() - .1 * dt))
    built(P.Wait(1), on=(blinks,))


def test_layers_in_layers_and_an_order() -> None:
    hand = P.Layer(square(2))
    arm = P.Layer(square(1), hand)
    figure = P.Layer(square(), arm, z_index=3)
    scene = P.Scene()
    scene.add(figure)
    scene.play(P.Rotate(arm, 90 * P.DEGREES, about_point=P.RIGHT / 2), figure.animate.shift(P.UP))
    assert np.allclose(hand[0].get_center(), (.5, 2.5, 0))
    scene.play(P.Rotate(hand, 90 * P.DEGREES, about_point=arm[0].get_center()))
    scene.play(hand[0].animate.set_fill(P.RED), P.FadeOut(arm[0]))
    scene.to_wire()
    lagged = P.FadeIn(P.Layer(P.Layer(square(), square(1)), square(2)), lag_ratio=.5)
    P.Scene().play(lagged)


def test_a_group_fades_the_layer_in_it_as_one_picture() -> None:
    part = P.Square(fill_opacity=.2)
    layer = P.Layer(part, opacity=.4)
    P.VGroup(layer, P.Circle()).set_opacity(.5)
    assert layer.get_opacity() == .5 and part.get_fill_opacity() == .2


def test_lines_stay_as_wide_as_drawn_where_an_imported_layer_scales_them() -> None:
    def drawing(*parts):
        layer = P.Layer(*parts)
        layer._scale_strokes()
        return layer

    line = P.Square(stroke_width=4)
    layer = drawing(line).scale(2)
    width = lambda m: m.node.base("stroke_width")  # noqa: E731
    said = width(line)
    assert width(line.copy()) == 2*said and width(layer.copy()[0]) == said
    layer.remove(line)
    assert width(line) == 2*said
    layer.add(line)
    assert width(line) == said
    inner = drawing(P.Square(stroke_width=4))
    drawing(inner).scale(3)
    assert width(inner.copy()[0]) == said


def test_the_clip_of_a_layer_is_no_member() -> None:
    layer = P.Layer(P.Square(), clip=P.Circle())
    with pytest.raises(ValueError, match="is the clip of"):
        layer.add(layer.clip)
