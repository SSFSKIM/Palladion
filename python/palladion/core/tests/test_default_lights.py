"""A 3D scene that states no lamp is lit; one that states any is left as it is."""

from __future__ import annotations

import math

import pytest

import palladion.expr as E
from palladion.core import Camera, Group, Light, Scene, Surface, Tracker
from palladion.core.lighting import KEY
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


def toward(n) -> tuple:
    q = next(p for p in (n.Properties(i) for i in range(n.PropertiesLength())) if p.Id() == fb.PropertyId.Rotation)
    c = fb.Constant()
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
    assert b[0][0] * math.sin(0.7) - b[0][1] * math.cos(0.7) > 0.5  # the key from the camera's left
    c = math.cos(0.7) * math.sin(1.1), math.sin(0.7) * math.sin(1.1), math.cos(1.1)  # where the camera stands
    key, rim, fill = (sum(p * q for p, q in zip(lamp, c)) for lamp in b)
    assert fill > 0.95 and rim < -0.7  # beside the camera, a little above it; and well behind
    assert seen(0.7, tilt=0.0)[0] == pytest.approx(b[0])  # straight down, with the picture's bottom at the same side


def test_a_camera_that_moves_counts_as_it_stands_at_the_start():
    def seen(rotation, *also, turned=0.0):
        c, g = Camera(), Group()
        c.rotation = rotation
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
    assert seen(orbit(other.read_world(12)), other) == pytest.approx(seen((0.0, 0.0, 0.0, 1.0)))  # not in what is authored


def test_a_frame_alone_is_lit_as_the_whole_scene_is():
    def one(*nodes) -> int:
        s = Scene()
        s.timeline = s.beat(1)
        off = Group(*(surface() for _ in range(40)))
        off.visible = 0.0
        s.add(surface(), Camera(), off, *nodes)
        c = fb.ScenePackage.GetRootAs(container.read(s.to_wire(at=0)).ir).Composition()
        assert c.NodesLength() < 20  # what is not shown is left out
        return sum(c.Nodes(i).KindType() == fb.NodeKind.Light for i in range(c.NodesLength()))

    lamp = Light()
    lamp.visible = 0.0
    assert one() == 4 and one(lamp) == 1  # one that is off is stated all the same
