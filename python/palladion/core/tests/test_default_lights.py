"""A 3D scene that states no lamp is lit; one that states any is left as it is."""

from __future__ import annotations

import math

import pytest

import palladion.expr as E
from palladion.core import Camera, Group, Light, Path, Scene, Surface, Tracker
from palladion.core.lighting import KEY
from palladion.core.tests.test_compiling import SQUARE
from palladion.ir import container
from palladion.ir import schema_fb as fb


def surface(**kw):
    return Surface(lambda u, v: (u, v, u * v), **kw)


def lamps(scene) -> list:
    c = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
    return [n for n in (c.Nodes(i) for i in range(c.NodesLength())) if n.KindType() == fb.NodeKind.Light]


def keys(*nodes, **kw) -> list:
    s = Scene(**kw)
    s.add(*nodes)
    return [n.Key().decode() if n.Key() else None for n in lamps(s)]


def test_a_surface_with_no_lamp_gets_the_default_ones_and_a_second_wire_the_same():
    s = Scene()
    s.add(Camera(), Group(surface()))
    assert len(lamps(s)) == 4 and s.to_wire() == s.to_wire()
    assert all(n.Key().decode().startswith(KEY) for n in lamps(s))
    assert not any(isinstance(n, Light) for n in s.root.children)  # the scene itself is as it was written


@pytest.mark.parametrize("lamp", [lambda: Light(key="mine"), lambda: Light(kind="environment", key="mine")])
def test_any_lamp_stated_is_the_only_light(lamp):
    assert keys(surface(), Group(lamp())) == ["mine"]


def test_no_lamp_where_light_falls_on_nothing_or_none_is_wanted():
    assert keys(Camera()) == []
    assert keys(surface(domain="display"), Group(surface(), domain="display")) == []
    assert keys(surface(), default_lights=False) == []
    assert keys(surface(), fill_light=0) == [KEY + name for name in ("key", "rim", "fill")]


def test_what_stands_where_only_the_engine_knows_is_left_out_with_all_it_holds():
    """A label at a solid stands so, and the scene stopped with an error of NumPy's."""
    def lit(name=None):
        s, ball, group = Scene(), surface(key="ball"), Group(Group(surface()))
        s.add(Camera(), ball)
        if name:
            setattr(group, name, (ball.read_world(12), 0, 0) if name == "translation" else ball.read_world(12))
            s.add(group)
        return [toward(n) for n in lamps(s)]

    assert lit("translation") == lit("angle") == lit()


def toward(n) -> tuple:
    held = [p for p in (n.Properties(i) for i in range(n.PropertiesLength())) if p.Id() == fb.PropertyId.Rotation]
    if not held:  # as it is unset: straight down
        return 0.0, 0.0, 1.0
    q, c = held[0], fb.Constant()
    c.Init(q.Value().Bytes, q.Value().Pos)
    x, y, z, w = c.ValuesAsNumpy()
    return 2 * (x * z + w * y), 2 * (y * z - w * x), w * w - x * x - y * y + z * z


def orbit(turn, tilt=1.1) -> tuple:
    """The rotation of a camera that stands `turn` from +X, `tilt` from the vertical, looking at the origin, +Z up."""
    y, z = tilt / 2, (turn + math.pi / 2) / 2
    return math.sin(y) * E.cos(z), math.sin(y) * E.sin(z), math.cos(y) * E.sin(z), math.cos(y) * E.cos(z)


def test_the_lamps_stand_round_the_first_camera():
    def seen(turn, tilt=1.1):
        c = Camera()
        c.rotation = orbit(turn, tilt)
        s = Scene()
        s.add(surface(), c)
        return [toward(n) for n in lamps(s)[:3]]

    a, b = seen(0.0), seen(0.7)
    for (ax, ay, az), (bx, by, bz) in zip(a, b):
        assert az == pytest.approx(bz) and az > 0  # from above
        turned = math.cos(0.7) * ax - math.sin(0.7) * ay, math.sin(0.7) * ax + math.cos(0.7) * ay
        assert turned == pytest.approx((bx, by))
    assert b[0][0] * math.sin(0.7) - b[0][1] * math.cos(0.7) > 0.3  # the key from the camera's left
    assert b[1][0] * math.sin(0.7) - b[1][1] * math.cos(0.7) < -0.5  # and the rim from its right
    c = math.cos(0.7) * math.sin(1.1), math.sin(0.7) * math.sin(1.1), math.cos(1.1)  # where the camera stands
    key, rim, fill = (sum(p * q for p, q in zip(lamp, c)) for lamp in b)
    assert fill > 0.94 and key < 0.2 and rim < 0  # beside the camera; and what is lit from the sides and behind
    assert seen(0.7, tilt=0.0)[0] == pytest.approx(b[0])  # straight down, with the picture's bottom at the same side


def test_a_camera_that_moves_counts_as_it_stands_at_the_start():
    def seen(rotation, *also, turned=0.0, **group):
        c, g = Camera(), Group()
        c.rotation = rotation
        for name, value in group.items():
            setattr(g, name, value)
        g.rotation = (0.0, 0.0, math.sin(turned / 2), math.cos(turned / 2))
        g.add(c)
        s = Scene()
        s.add(surface(), g, *also)
        return toward(lamps(s)[0])

    angle, other = Tracker(), Group()
    angle.value = 0.7, 0.0
    other.translation = 0.7, 0.0, 0.0
    want = seen(orbit(0.7))
    assert seen(orbit(0.7 + 0.3 * E.time())) == pytest.approx(want)
    assert seen(orbit(angle.read("value")), angle) == pytest.approx(want)
    assert seen(orbit(0.2), turned=0.5) == pytest.approx(want)  # and as the groups that hold it turn it
    assert seen(orbit(0.2), angle=0.5) == pytest.approx(want)
    x, y, z = seen(orbit(-0.7), scale=(1.0, -1.0, 1.0))  # mirrored across the plane of X and Z, so that it stands there
    assert (x, y, z) == pytest.approx(want)
    shake = 0.7 + 0.0 * E.time()
    for k in range(2000):
        shake = shake + 1e-9 * E.sin(k * E.time())
    assert seen(orbit(shake)) == pytest.approx(want)  # a long sum
    assert seen(orbit(other.read_world(12)), other) == pytest.approx(seen((0.0, 0.0, 0.0, 1.0)))  # not in what is authored


def wired(wire: bytes) -> list:
    c = fb.ScenePackage.GetRootAs(container.read(wire).ir).Composition()
    return [n for n in (c.Nodes(i) for i in range(c.NodesLength())) if n.KindType() == fb.NodeKind.Light]


@pytest.mark.parametrize("late, lamps", [("a lamp", 1), ("the surface", 4)])
def test_a_frame_alone_is_lit_as_the_whole_scene_is(late, lamps):
    def scene():
        s = Scene()
        first, then = s.beat(1), s.beat(1)
        s.timeline = s.seq(first, then)
        n = Light(key="mine") if late == "a lamp" else surface()
        n.visible = 0.0
        n.tween("visible", to=1.0, start=1.0, during=then)
        hidden = Group(*(Group() for _ in range(40)))  # enough to leave out of the first frame's wire
        hidden.visible = 0.0
        s.add(Camera(), n, hidden, *([surface()] if late == "a lamp" else []))
        return s

    whole, one = wired(scene().to_wire()), wired(scene().to_wire(at=0))
    assert len(whole) == lamps
    ours = [[(n.Key(), toward(n)) for n in of if n.Key().decode().startswith(KEY)] for of in (whole, one)]
    assert ours[0] == ours[1] and len(ours[0]) == (0 if late == "a lamp" else 4)
    assert len(scene().to_wire(at=0)) < len(scene().to_wire())


def test_a_card_that_light_falls_on_is_lit():
    def card(**kw):
        return Group(Path(*SQUARE), embedding="planar_in_world", **kw)

    assert len(keys(card(domain="scene"))) == 4
    assert keys(card()) == keys(card(domain="display")) == []


def held(n, prop) -> tuple:
    for p in (n.Properties(i) for i in range(n.PropertiesLength())):
        if p.Id() == prop:
            c = fb.Constant()
            c.Init(p.Value().Bytes, p.Value().Pos)
            return tuple(c.ValuesAsNumpy())
    return ()


def test_the_lamps_fit_what_the_camera_first_sees():
    """As large and as far off as that is, and as bright on it whatever its size; what it does not see counts for nothing."""
    def set_of(size, at=(0.0, 0.0, 0.0), *also):
        s, c = Scene(), Camera()
        c.rotation, c.translation = orbit(0.3), tuple(a + 8 * size * b for a, b in zip(at, (math.cos(0.3) * math.sin(1.1), math.sin(0.3) * math.sin(1.1), math.cos(1.1))))
        c.vertical_fov = 0.5
        thing = surface(u_range=(-size, size), v_range=(-size, size))
        thing.scale = (1.0, 1.0, 1 / size)
        thing.translation = at
        s.add(c, thing, *also)
        return [(held(n, fb.PropertyId.Translation), held(n, fb.PropertyId.Power)[0]) for n in lamps(s)[:3]]

    one, small, large = set_of(1.0), set_of(0.01), set_of(1000.0)
    for k, size in ((small, 0.01), (large, 1000.0)):
        for (at, power), (to, more) in zip(one, k, strict=True):
            assert to == pytest.approx(tuple(size * v for v in at)) and more == pytest.approx(size * size * power)
    for (at, power), (to, same) in zip(one, set_of(1.0, (50.0, -20.0, 3.0)), strict=True):
        assert to == pytest.approx((at[0] + 50, at[1] - 20, at[2] + 3)) and same == pytest.approx(power)
    behind = surface(u_range=(300, 400), v_range=(-1, 1))
    assert set_of(1.0, (0.0, 0.0, 0.0), behind) == one


def test_what_stands_by_the_box_of_another_is_lit_as_well():
    """Where it is only the engine knows: the lamps fit the rest."""
    s, one, beside = Scene(), surface(), Group(Group(surface()))
    beside.translation = one.read_box("points", 3), 0.0, 0.0
    s.add(one, beside)
    alone = Scene()
    alone.add(surface())
    assert [toward(n) for n in lamps(s)] == [toward(n) for n in lamps(alone)]


def test_the_key_alone_casts_shadows():
    s = Scene()
    s.add(Camera(), surface())
    casts = {}
    for n in lamps(s):
        light = fb.Light()
        light.Init(n.Kind().Bytes, n.Kind().Pos)
        casts[n.Key().decode()] = light.Kind() == fb.LightKind.Rectangle and light.CastsShadows()
    assert casts == {KEY + "key": True, KEY + "rim": False, KEY + "fill": False, KEY + "round": False}


def test_the_lamps_fit_the_whole_of_a_surface_that_create_uncovers():
    import palladion as P

    def lit(*shown):
        s = P.Scene()
        s.play(*shown)
        return [n for n in wired(s.to_wire()) if n.Key().decode().startswith("palladion.default_light")]

    def sheet():
        return P.ParametricSurface(lambda u, v: (u, v, u * v), u_range=(-2, 2), v_range=(-2, 2), resolution=(8, 8))

    def sizes(nodes):
        out = []
        for n in nodes:
            light = fb.Light()
            light.Init(n.Kind().Bytes, n.Kind().Pos)
            out.append(light.Width())
        return out

    assert sizes(lit(P.Create(sheet()))) == pytest.approx(sizes(lit(P.FadeIn(sheet()))))
