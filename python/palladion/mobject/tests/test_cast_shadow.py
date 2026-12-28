"""Shadows on walls and grounds: the map through which each draws its object's picture, and how soft that is where."""

import math

import numpy as np
import pytest

import palladion as P
from palladion import expr as X
from palladion.core import SoftPicture
from palladion.core.properties import linear_part
from palladion.ir.schema_fb import ExprOp as Op
from palladion.mobject import effects

_OPS = {Op.Add: lambda a, b: a + b, Op.Sub: lambda a, b: a - b, Op.Mul: lambda a, b: a * b, Op.Div: lambda a, b: a / b,
        Op.Neg: lambda a: -a, Op.Abs: abs, Op.Max: max, Op.Min: min, Op.Sqrt: math.sqrt, Op.Cos: math.cos, Op.Sin: math.sin,
        Op.Atan2: math.atan2, Op.Select: lambda c, a, b: a if c else b, Op.Lt: lambda a, b: a < b, Op.Le: lambda a, b: a <= b}


AT: dict = {}  # an object whose place is read, by its node


def ev(e) -> float:
    """An expression's value where what it reads has not moved yet."""
    if not isinstance(e, X.Expr):
        return float(e)
    if e.op == Op.Const:
        return e.value
    if e.op == Op.Read:
        o = e.owner
        to = np.eye(4) if o.frame is None else np.linalg.inv(world(o.frame))
        if o.channel == "world":
            return (to @ world(o.node)).T.flat[o.component]
        if o.channel.endswith("_box"):  # its middle, for both ends of a box
            return float((to @ [*AT[id(o.node)].get_center(), 1])[o.component % 3])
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
    own[:3, :3] = linear_part(base(n, "rotation"), *base(n, "angle"), base(n, "skew"), base(n, "scale"))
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
    lambda wall, shadow, *rest: P.Layer(P.Layer(wall, shadow).scale(.5).rotate(-1), *rest).shift(P.LEFT),
    lambda *all: P.Layer(*all).rotate(.4).stretch(1.8, 0),
    lambda wall, shadow, *rest: P.Layer(P.Layer(wall, shadow).rotate(-1).stretch(.5, 0), *rest).flip(),
    lambda wall, shadow, *rest: P.Layer(P.Layer(wall, shadow).apply_matrix([[1, .7], [0, 1]]).flip(P.RIGHT), *rest).rotate(2)])
def test_a_scene_moved_as_one_keeps_its_shadow_where_it_falls(moved) -> None:
    man, lamp = P.Square(1, fill_opacity=1), P.Dot((2, 1, 0))
    AT[id(lamp.node)] = lamp
    shadow = P.CastShadow(man, lamp, size=1.5)
    flat = P.CastShadow(man, ground=0, lean=-.6, length=.4)
    moved(P.Rectangle(width=9, height=5), P.VGroup(shadow, flat), man, lamp)
    x, y = map(float, lamp.get_center()[:2])
    assert np.allclose(seen(shadow, (x, y)), (x, y)) and np.allclose(seen(shadow, (x - 2, y)), (x - 3, y))
    assert np.allclose(seen(flat, (1, 2)), (1 - 1.2, .8))


def test_on_a_card_it_falls_as_on_the_flat_drawing_however_the_card_stands(monkeypatch) -> None:
    def drawn(*card):
        man, lamp, floor = P.Square(1, fill_opacity=1), P.Dot((2, 1, 0)), P.Line((-3, -1, 0), (3, -1, 0))
        shadows = [P.CastShadow(man, (0, 0, 0), size=2), P.CastShadow(man, lamp, size=1.5), P.CastShadow(man, ground=floor)]
        for x in (lamp, floor):
            AT[id(x.node)] = x
        held = P.VGroup(floor, P.VGroup(*shadows).shift(P.UP), man, lamp).shift(P.RIGHT)
        scene = P.Scene(camera=P.Camera(look_at=(0, 0, 0), distance=9)) if card else P.Scene()
        if card:
            held = P.InWorld(held)
            for how in card:
                how(held)
        scene.add(held)
        out, was = [], effects.gather

        def gather(core):
            out.extend([base(n, name) for name in ("rotation", "angle", "skew", "scale")] +
                       [base(n.fill_paint.node, name) for name in ("angle", "scale", "translation", "blur_sigma", "blur_growth")
                        if name in n.fill_paint.node.stated_properties()]
                       for shadow in shadows for n in [shadow[0].node])
            was(core)

        monkeypatch.setattr(effects, "gather", gather)
        assert scene.to_wire()
        monkeypatch.setattr(effects, "gather", was)
        return out

    flat = drawn()
    assert len(flat) == 3
    for how in ([lambda c: c.shift(3 * P.RIGHT)], [lambda c: c.scale(1.5), lambda c: c.rotate(1.2, axis=P.RIGHT), lambda c: c.shift((3, 1, 2))]):
        for one, other in zip(flat, drawn(*how), strict=True):
            assert all(np.allclose(a, b, atol=1e-9) for a, b in zip(one, other, strict=True))


def across(M: np.ndarray, sigma, growth, horizon, x: float, y: float) -> np.ndarray:
    """How wide a picture's blur is in the scene along the two axes of its source, whose matrix in the scene is `M`, at a place of that."""
    u, v = np.linalg.solve(M[np.ix_((0, 1, 3), (0, 1, 3))], (x, y, 1))[:2]
    much = (growth[0] + growth[1] * u + growth[2] * v) / (1 + horizon[0] * u + horizon[1] * v)
    return np.linalg.norm(M[:3, :2], axis=0) * sigma * max(much, 0.0)


def written(shadow, x: float, y: float) -> np.ndarray:
    shadow._settle(shadow.source)
    paint = shadow[0].node.fill_paint.node
    told = lambda name, unset: base(paint, name) if name in paint.stated_properties() else unset  # noqa: E731
    return across(world(paint.source), base(paint, "blur_sigma"), told("blur_growth", (1, 0, 0)), told("blur_horizon", (0, 0)), x, y)


def disc(lean, length, soft, seen=.3, rise=1.0) -> np.ndarray:
    """How wide a lamp's edge is on the ground for what is one unit high as drawn, along x and up in what throws it: an edge along the one is
    blurred by the inverse's share of the disc that a lamp makes there through one point, laid back into that."""
    way = np.array([lean, length / seen]) / rise  # over the ground, for each unit that it falls
    far = soft * rise * math.sqrt(1 + way @ way)
    ground = np.eye(2) + np.outer(way, way)
    M, drawn = np.array([[1, lean], [0, length]]), np.diag([1, seen])
    back = np.linalg.inv(M) @ drawn
    return far / np.sqrt(np.diag(np.linalg.inv(back @ ground @ back.T)))


def test_on_the_ground_it_is_crisp_where_she_stands_and_softer_with_every_unit_it_has_come() -> None:
    girl = P.Square(1, fill_opacity=1)
    low, high = (P.CastShadow(girl, ground=-1, lean=lean, length=.4, **how) for lean, how in ((.3, {}), (2, {"soft": .1})))
    for x, y, up in ((.4, -1, 0), (0, 0, 1), (-.5, 1, 2), (3, 3, 4)):
        assert np.allclose(written(low, x, y), up * disc(.3, .4, .04)), "a lamp's by itself"
        assert np.allclose(written(high, x, y), up * disc(2, .4, .1)), "a low lamp's has come far"
    assert np.allclose(written(low, 0, -2), 0), "what is under the ground has come no way"
    girl.shift(2 * P.UP)  # she jumps
    assert np.allclose(written(low, 0, 1), 2 * disc(.3, .4, .04))
    said = P.CastShadow(girl, ground=-1, blur=.3)
    assert written(said, 0, 3)[0] == pytest.approx(.4 * .3, rel=.1) and np.allclose(written(said, 0, 1) * 2, written(said, 0, 3)) and np.allclose(written(said, 0, -1), 0)


def test_from_straight_before_or_behind_her_it_is_as_flat_as_the_ground() -> None:
    girl = P.Square(1, fill_opacity=1)
    for length in (.5, -.2, .05):
        x, y = written(P.CastShadow(girl, ground=-1, lean=0, length=length, soft=.05), 0, 0)
        assert x == pytest.approx(.05 * math.hypot(1, length / .3)) and y * abs(length) == pytest.approx(x * math.hypot(.3, length))
    assert np.all(np.isfinite(written(P.CastShadow(girl, ground=-1, length=0), 0, 0)))


def test_on_a_wall_it_is_as_soft_everywhere_and_softer_the_larger_it_is() -> None:
    man = P.Square(1, fill_opacity=1)
    shadow = P.CastShadow(man, P.ORIGIN, size=1.5)
    for at in ((0, 0), (1, 3)):
        assert np.allclose(written(shadow, *at) * 1.5, .04 * 5 * .5)
    assert np.allclose(written(P.CastShadow(man, P.ORIGIN, size=1), 0, 0), 0), "where he touches the wall"
    lamp, scene = P.Lamp((2, 1), front=2, soft=.1), P.Scene()
    named = P.CastShadow(man, lamp, size=1.5)
    assert base(named.soft.node, "value")[0] == .1 and base(P.CastShadow(man, P.Lamp((2, 1))).soft.node, "value")[0] == .04
    scene.add(named, man)
    scene.play(lamp.soft.animate.set_value(.02))
    assert scene.to_wire()
    assert np.allclose(written(P.CastShadow(man, P.ORIGIN, size=2, blur=.3), 1, 1) * 2, .4 * .3)


def test_a_ground_whose_depth_is_seen_has_it_narrower_toward_the_horizon() -> None:
    girl, sun = P.Square(1, fill_opacity=1), {"lean": .5, "length": .6}
    shadow = P.CastShadow(girl, ground=P.Ground(-2, horizon=1, eye=8), **sun)
    for up in (0, 1, 2.5):
        far = up * .6 * 8 / 3  # how far behind the picture it lies: the ground is drawn 3 / 8 as deep as it is, at the feet
        assert np.allclose(written(shadow, .3, up - 2), up * disc(.5, .6, .04, seen=3 / 8) * 8 / (8 + far))
    table = P.CastShadow(girl, ground=P.Ground(-2, horizon=1, eye=8).level(.5), **sun)
    assert np.allclose(seen(table, (0, -.5)), (.5, -.9)) and np.allclose(written(table, 0, -1.5), 0)
    map_ = P.CastShadow(girl, ground=P.Ground(-2, tilt=30 * P.DEGREES), **sun)  # drawn half as deep as it is, and heights by the cosine
    assert np.allclose(written(map_, 0, -1), disc(.5, .6, .04, seen=.5, rise=1 / math.cos(math.pi / 6)))
    with pytest.raises(ValueError, match="On a wall behind him"):
        P.CastShadow(girl, ground=P.Ground(-2, horizon=1).wall(-1))


@pytest.mark.parametrize("held", ["by itself", "in a group", "in a layout"])
def test_it_is_as_soft_however_he_is_turned_and_drawn(held, pld_ir) -> None:
    from palladion.mobject.tests.test_figures_as_classes import evaluated

    man, scene = P.Layer(P.Square(1, fill_opacity=1), key="man"), P.Scene(fps=10)
    shadow = P.CastShadow(man, ground=-2, lean=.5, length=.3)
    shadow[0].node.fill_paint.node.key = "paint"
    scene.add(shadow, {"by itself": lambda: man, "in a group": lambda: P.VGroup(man, P.Dot()).scale(.6).rotate(.3), "in a layout": lambda: P.Flex(man, P.Dot())}[held]())
    for play in man.animate.shift(P.UP).scale(1.7), man.animate.rotate(.7), man.animate.stretch(3, 0), shadow.soft.animate.set_value(.08):
        scene.play(play, run_time=.2)
    ev = evaluated(pld_ir, scene)
    upright = next((str(n["id"]) for n in ev.nodes if n.get("type_name") == "Upright"), ev.ids["man"])
    assert held == "by itself" and upright != ev.ids["man"] or held != "by itself"
    for f, soft in [*((f, .04) for f in range(6)), (len(ev.frames) - 1, None)]:
        M = np.array([float.fromhex(v) for v in ev.frames[f][upright]["world"]]).reshape(4, 4).T
        got = [across(M, *(ev.prop("paint", name, f) for name in ("blur_sigma", "blur_growth")), (0, 0), 1, up - 2) for up in (0, 1, 3)]
        assert np.allclose(got[0], 0) and np.allclose(got[2], 3 * got[1])
        if soft is not None:
            u = M[:2, :2] / np.linalg.norm(M[:2, :2], axis=0)  # the axes of what throws it
            x, y = disc(.5, .3, soft)
            assert min(x, y) * .7 < min(got[1]) and max(got[1]) < max(x, y) * 1.5 and (not np.allclose(u, np.eye(2)) or np.allclose(got[1], (x, y))), f


def pictured(scene, monkeypatch) -> list:
    """What the shadows of the scene are of, by type, as the package is written."""
    seen, was = [], effects.gather

    def gather(core):
        stack = [core.root]
        while stack:
            n = stack.pop()
            stack.extend(reversed(n.children))
            seen.extend([n.source.type_name] if isinstance(n, SoftPicture) else [])
        was(core)

    monkeypatch.setattr(effects, "gather", gather)
    assert scene.to_wire()
    return seen


def test_it_goes_on_with_what_the_object_turns_into(monkeypatch) -> None:
    for turn, then in ((P.Transform, []), (P.ReplacementTransform, ["Circle"])):  # a `Transform` changes the man himself
        scene, man, other = P.Scene(), P.Square(1, fill_opacity=1), P.Circle(1)
        shadow = P.CastShadow(man, P.ORIGIN)
        scene.add(shadow, man)
        scene.play(turn(man, other))
        scene.play((man if turn is P.Transform else other).animate.shift(P.LEFT), shadow.animate.set_color(P.RED))
        once = pictured(scene, monkeypatch)
        assert sorted(once) == sorted(["Square", *then])
        assert len(shadow.node.children) == 1 and scene.to_wire() == scene.to_wire()
    scene, man = P.Scene(), P.Square(1, fill_opacity=1)
    scene.add(P.CastShadow(man, P.ORIGIN), man)
    scene.play(P.TransformFromCopy(man, P.Circle(1)))
    assert pictured(scene, monkeypatch) == ["Square"]


def test_a_copy_of_them_both_is_as_soft(pld_ir) -> None:
    from palladion.mobject.tests.test_figures_as_classes import evaluated

    man, scene = P.Square(2, fill_opacity=1), P.Scene(fps=10)
    both = P.Layer(P.CastShadow(man, ground=-1), man.scale(1.5))
    scene.add(both, both.copy())
    scene.wait(.1)
    ev = evaluated(pld_ir, scene)
    said = [[ev.frames[0][str(n["id"])]["properties"][name] for name in ("blur_sigma", "blur_growth")] for n in ev.nodes if n["kind"]["type"] == "SoftPicture"]
    assert len(said) == 2 and said[0] == said[1]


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
    scene.play(walk.lean.animate.set_value(-.5), walk.length.animate.set_value(.1), walk.soft.animate.set_value(.1))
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
