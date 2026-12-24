"""Shadows on walls and grounds: the map through which each draws its object's picture."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.ir.schema_fb import ExprOp as Op

_OPS = {Op.Add: lambda a, b: a + b, Op.Sub: lambda a, b: a - b, Op.Mul: lambda a, b: a * b, Op.Div: lambda a, b: a / b,
        Op.Neg: lambda a: -a, Op.Abs: abs, Op.Max: max, Op.Min: min, Op.Sqrt: math.sqrt, Op.Cos: math.cos, Op.Sin: math.sin,
        Op.Atan2: math.atan2}


def ev(e) -> float:
    """An expression's value where what it reads has not moved yet."""
    if not isinstance(e, X.Expr):
        return float(e)
    if e.op == Op.Const:
        return e.value
    if e.op == Op.Read:
        o = e.owner
        if o.channel == "world":
            return world(o.node).T.flat[o.component]
        prop = next(k for c in type(o.node).__mro__ for k, p in vars(c).items() if getattr(p, "pid", None) == o.property)
        base = o.node.base(prop)
        return ev(base[o.component] if isinstance(base, tuple) else base)
    return _OPS[e.op](*map(ev, e.args))


def turn(a) -> np.ndarray:
    return np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1]])


def base(n, name: str) -> list:
    return [ev(v) for v in np.atleast_1d(np.array(n.base(name), dtype=object))]


def world(n) -> np.ndarray:
    """Where a node lies in the scene, as a matrix of 4 by 4."""
    own = np.eye(4)
    if n is None or not hasattr(n, "translation"):
        return own
    own[:3, :3] = turn(*base(n, "angle")) @ np.diag(base(n, "scale"))
    own[:3, 3] = base(n, "translation")
    return world(n.parent) @ own


def seen(shadow, point) -> np.ndarray:
    """Where the shadow shows what the object draws at `point` of the scene."""
    node = shadow[0].node
    paint = node.fill_paint.node
    own = turn(*base(paint, "angle")) @ np.diag([*base(paint, "scale")[:2], 1])
    own[:2, 2] = base(paint, "translation")[:2]
    lies = world(node)[np.ix_((0, 1, 3), (0, 1, 3))]
    return (lies @ own @ np.linalg.inv(lies) @ [*point[:2], 1])[:2]


def test_on_a_wall_it_is_larger_about_the_lamp() -> None:
    man = P.Square(1, fill_opacity=1)
    shadow = P.CastShadow(man, (2, 1, 0), size=1.5, offset=(.1, 0))
    assert np.allclose(seen(shadow, (2, 1)), (2.1, 1)) and np.allclose(seen(shadow, (0, 1)), (-.9, 1))
    assert shadow[0].node.fill_paint.node.source is man.node


@pytest.mark.parametrize("lean, length", [(.6, .35), (-1.2, -.4), (0, 1), (0, .2), (.5, 1)])
def test_on_the_ground_it_leans_from_where_he_stands(lean, length) -> None:
    shadow = P.CastShadow(P.Square(1, fill_opacity=1), ground=-2, lean=lean, length=length)
    for x, y in ((0, -2), (3, -2), (1, 0), (-1, 1.5)):
        assert np.allclose(seen(shadow, (x, y)), (x + lean * (y + 2), -2 + length * (y + 2)), atol=1e-9)


@pytest.mark.parametrize("moved", [
    lambda *all: P.VGroup(*all).shift(3 * P.RIGHT + P.UP).scale(1.5).rotate(.4),
    lambda *all: P.Layer(*all).shift(3 * P.RIGHT + P.UP).scale(1.5).rotate(.4),
    lambda wall, shadow, *rest: P.Layer(P.Layer(wall, shadow).scale(.5).rotate(-1), *rest).shift(P.LEFT)])
def test_a_scene_moved_as_one_keeps_its_shadow_where_it_falls(moved) -> None:
    man, lamp = P.Square(1, fill_opacity=1), P.Dot((2, 1, 0))
    shadow = P.CastShadow(man, lamp, size=1.5)
    flat = P.CastShadow(man, ground=0, lean=-.6, length=.4)
    moved(P.Rectangle(width=9, height=5), P.VGroup(shadow, flat), man, lamp)
    x, y = map(float, lamp.get_center()[:2])
    assert np.allclose(seen(shadow, (x, y)), (x, y)) and np.allclose(seen(shadow, (x - 2, y)), (x - 3, y))
    assert np.allclose(seen(flat, (1, 2)), (1 - 1.2, .8))


def test_a_shape_that_turns_into_another_has_its_shadow_from_a_layer() -> None:
    scene, shape = P.Scene(), P.Square(1, fill_opacity=1)
    shadow = P.CastShadow(shape, P.ORIGIN)
    scene.add(shadow, shape)
    scene.play(P.Transform(shape, P.Circle(1)))
    with pytest.raises(NotImplementedError, match="P.Layer"):
        scene.to_wire()
    scene, shape = P.Scene(), P.Square(1, fill_opacity=1)
    scene.add(P.CastShadow(man := P.Layer(shape), P.ORIGIN), man)
    scene.play(P.ReplacementTransform(shape, other := P.Circle(1)))
    scene.play(man.animate.shift(P.LEFT))
    assert other.node.parent is man.node and scene.to_wire()


def test_it_has_one_colour() -> None:
    man = P.Square(1, fill_opacity=1)
    with pytest.raises(NotImplementedError, match="one colour"):
        P.CastShadow(man, P.ORIGIN, color=P.LinearGradient(P.RED, P.BLUE))
    shadow = P.CastShadow(man, P.ORIGIN)
    with pytest.raises(NotImplementedError, match="one colour"):
        shadow.set_color(P.LinearGradient(P.RED, P.BLUE))
    scene = P.Scene()
    scene.add(shadow, man)
    with pytest.raises(NotImplementedError, match="one colour"):
        scene.play(shadow.animate.set_color(P.LinearGradient(P.RED, P.BLUE)))
        scene.to_wire()


def test_it_follows_the_lamp_and_its_own_numbers() -> None:
    scene = P.Scene()
    man, lamp, shelf = P.Layer(P.Circle(1, fill_opacity=1), P.Square(1)), P.Dot(), P.Rectangle(width=6, height=5)
    shadow = P.CastShadow(man, lamp, clip=shelf, color="#201030")
    scene.add(shadow, man, lamp)
    scene.play(lamp.animate.shift(P.LEFT), shadow.size.animate.set_value(1.8), shadow.blur.animate.set_value(.3), man.animate.scale(1.2),
               shadow.animate.set_color("#402010"))
    scene.play(shadow.animate.set_opacity(.2), P.FadeOut(man))
    assert scene.to_wire()
    scene, floor = P.Scene(), P.Line()
    walk = P.CastShadow(man := P.Circle(1, fill_opacity=1), ground=floor)
    scene.add(floor, walk, man)
    scene.play(walk.lean.animate.set_value(-.5), walk.length.animate.set_value(.1))
    assert scene.to_wire()


def test_what_it_needs_is_said() -> None:
    man = P.Square(1)
    for of in ({}, {"lamp": P.ORIGIN, "ground": 0}):
        with pytest.raises(ValueError, match="one of the two"):
            P.CastShadow(man, **of)
    with pytest.raises(ValueError, match="P.Layer"):
        P.CastShadow(P.VGroup(man), P.ORIGIN)
    with pytest.raises(TypeError, match="an object or a point"):
        P.CastShadow(man, "lamp")
