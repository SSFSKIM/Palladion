"""Grain between a gradient's colours: what an author says of it, and what the package has."""

from __future__ import annotations

import pytest

import palladion as P
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.paint import node as paint
from palladion.paint.tests.test_edge import written


def strength(shape, part="fill"):
    return paint.paint_of(shape.node, part).node.base("strength")


def test_a_gradient_has_grain() -> None:
    scene = P.Scene()
    sky = P.Rectangle(width=4, height=2).set_fill(P.LinearGradient("#102030", "#f0a070", grain=.5), 1).shift(P.RIGHT)
    plain = P.Square().set_fill(P.LinearGradient("#102030", "#f0a070"), 1)
    ring = P.Circle().set_stroke(P.RadialGradient("#102030", "#f0a070", grain=1), 8)
    scene.add(sky, plain, ring)
    kinds = written(scene)
    grains = [g for k, table in ((fb.NodeKind.LinearGradient, fb.LinearGradient), (fb.NodeKind.RadialGradient, fb.RadialGradient))
              for n in kinds[k] if (t := table()) is not None and (t.Init(n.Kind().Bytes, n.Kind().Pos) or (g := t.Grain()) is not None)]
    assert len(grains) == 2 and len(kinds[fb.NodeKind.ImagePaint]) == 2
    assert sky.get_fill_color().grain == .5 and sky.copy().get_fill_color() == sky.get_fill_color() != plain.get_fill_color()
    assert "0.5" in repr(sky.get_fill_color())


def pictures(scene) -> int:
    return len(written(scene).get(fb.NodeKind.ImagePaint, ()))


def moved(scene) -> int:
    """How many of the package's tracks are of a grain."""
    comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir, 0).Composition()
    return sum(comp.Tracks(i).Property() == fb.PropertyId.Grain for i in range(comp.TracksLength()))


def test_it_animates_with_its_gradient() -> None:
    scene, a = P.Scene(), P.Square().set_fill(P.LinearGradient("#102030", "#f0a070"), 1)
    scene.add(a)
    scene.play(a.animate.set_fill(P.LinearGradient("#f0a070", "#ffffff", "#102030", grain=.8), 1))
    assert strength(a) in ((0.0,), 0.0)
    scene.play(a.animate.set_fill("#ff0000", 1))
    assert pictures(scene) == moved(scene) == 1


def test_two_without_a_grain_write_none() -> None:
    P.LinearGradient("#102030", "#f0a070", grain=.5)
    scene, b = P.Scene(), P.Square().set_fill(P.LinearGradient("#102030", "#f0a070"), 1)
    scene.add(b)
    scene.play(b.animate.set_fill(P.LinearGradient("#f0a070", "#102030"), 1))
    scene.play(P.Transform(b, P.Circle().set_fill(P.LinearGradient("#102030", "#f0a070"), 1)))
    assert pictures(scene) == moved(scene) == 0


def test_its_grain_follows_a_tracker() -> None:
    scene, much = P.Scene(), P.ValueTracker(.2)
    a = P.Square().set_fill(P.LinearGradient("#102030", "#f0a070", grain=much.value), 1)
    scene.add(a, much)
    scene.play(much.animate.set_value(1))
    scene.play(a.animate.set_fill(P.LinearGradient("#f0a070", "#102030"), 1))
    assert pictures(scene) == 1 and moved(scene)


def test_more_colours_leave_its_grain() -> None:
    g = P.LinearGradient({0: "#000000", .5: "#808080", 1: "#ffffff"}, grain=.5)
    assert {s.at for s in g.with_count(6)} == {0, .5, 1}
    assert {s.at for s in P.LinearGradient("#000000", "#ffffff").with_count(3)} == {0, .5, 1}


def test_a_shape_that_turns_into_another_takes_it_on() -> None:
    scene, a, b = P.Scene(), P.Square(fill_color="#102030", fill_opacity=1), P.Circle().set_fill(P.LinearGradient("#102030", "#f0a070", grain=1), 1)
    scene.add(a)
    scene.play(P.Transform(a, b))
    assert len(written(scene)[fb.NodeKind.ImagePaint]) >= 1


def test_what_it_refuses() -> None:
    with pytest.raises(ValueError, match="from 0 to 1"):
        P.LinearGradient("#000000", "#ffffff", grain=2)
    with pytest.raises(TypeError, match="is a number"):
        P.RadialGradient("#000000", "#ffffff", grain="much")
