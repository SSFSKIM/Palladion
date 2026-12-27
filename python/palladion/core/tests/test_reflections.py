"""What polished things mirror where nothing of the scene stands (core/reflections.py)."""

import math

import numpy as np
import pytest

import palladion as P
from palladion.core import default_light, lighting, reflections
from palladion.core import nodes as N
from palladion.ir import container
from palladion.ir import schema_fb as fb


def written(s: P.Scene) -> list:
    """The lights of the scene as its package holds them."""
    c = fb.ScenePackage.GetRootAs(container.read(s.to_wire()).ir).Composition()
    return [n for n in (c.Nodes(i) for i in range(c.NodesLength())) if n.KindType() == fb.NodeKind.Light]


def mirrored(s: P.Scene) -> list:
    """What it adds for polished things: the only light that has a picture and isn't seen."""
    out = []
    for n in written(s):
        light = fb.Light()
        light.Init(n.Kind().Bytes, n.Kind().Pos)
        if light.Unseen():
            assert (n.Key() or b"").decode().startswith(lighting.KEY)
            out.append(n)
    return out


def scene(*things, **words) -> P.Scene:
    s = P.Scene(**words)
    s.add(P.Sphere(radius=1, roughness=.1), *things)
    return s


def by_itself(*things) -> N.Light:
    """That light for a ball between the things, by the core's own nodes."""
    s = N.Group(P.Sphere(radius=1, roughness=.1).node, *things)
    light, = default_light.mirrored(lighting.preorder(s), default_light.SETS["day"], None)
    return light


def test_a_polished_thing_in_the_open_mirrors_a_room() -> None:
    assert len(mirrored(scene())) == 1
    light = by_itself()
    assert light.unseen and float(light.diffuse) == 0 and light.picture.dtype == np.float16
    up = np.asarray(light.picture, float).mean(axis=(1, 2))
    assert up[:20].mean() > 2 * up[-20:].mean() > 0, "the ceiling is light and the floor dark"


def test_nothing_that_mirrors_needs_none() -> None:
    s = P.Scene()
    s.add(P.Sphere(radius=1, roughness=.8))
    assert not mirrored(s)


def test_a_place_of_its_own_has_its_own_walls() -> None:
    from palladion.core import Surface

    p = np.array([(x, y, z) for x in (-5, 5) for y in (-5, 5) for z in (-2, 4)], np.float32)
    f = np.array([(0, 1, 3), (0, 3, 2), (4, 5, 7), (4, 7, 6), (0, 1, 5), (0, 5, 4), (2, 3, 7), (2, 7, 6)])
    assert not mirrored(scene(P.Mobject(Surface(positions=p, indices=f, double_sided=True))))
    assert mirrored(scene(P.Mobject(Surface(positions=p, indices=f[:2], double_sided=True)))), "one wall is no place"


def test_over_a_wide_ground_it_is_the_open() -> None:
    small, wide = (by_itself(P.Box(w, w, .1).move_to((0, 0, -1.05)).node).picture for w in (6, 80))
    assert np.abs(np.asarray(small, float) - np.asarray(wide, float)).max() > .1


def test_the_authors_word_wins_both_ways() -> None:
    assert not mirrored(scene(reflections=None))
    assert not mirrored(scene(P.Lamp(direction=(0, 0, 1)))), "who states a lamp states the light"
    assert mirrored(scene(P.Lamp(direction=(0, 0, 1)), reflections="room"))
    assert mirrored(scene(light=None, reflections="strips"))
    assert not mirrored(scene(sky="#88aacc"))
    street = np.zeros((32, 64, 3), np.float32) + .1
    street[8:10, 20:24] = 5
    both = written(scene(reflections=street))
    assert len(mirrored(scene(reflections=street))) == 1 and len(both) > 2, "the lamps are there beside it"
    with pytest.raises(ValueError, match="reflections='chapel'.*'room'"):
        scene(reflections="chapel")
    with pytest.raises(ValueError, match="it has one"):
        scene(sky="#88aacc", reflections="room")


def test_the_room_turns_with_the_lamps() -> None:
    order = lighting.preorder(N.Group(camera := N.Camera(), P.Sphere(roughness=.1).node))
    camera.rotation = math.sin(.7), 0, 0, math.cos(.7)
    what = default_light.SETS["day"]
    main, (room,) = default_light.lamps(order, what)[0], default_light.mirrored(order, what, None)
    x, y, z, w = (float(v) for v in main.rotation)
    stands = math.atan2(2 * (y * z - w * x), 2 * (x * z + w * y)) - math.radians(what.lamps[0].round)
    assert math.remainder(float(room.angle) + math.pi / 2 - stands, 2 * math.pi) == pytest.approx(0, abs=1e-5)


@pytest.mark.parametrize("name", reflections.SAID)
def test_each_picture_is_a_light_one_with_no_seam(name) -> None:
    from palladion.core.default_light import SETS

    p = np.asarray(reflections.drawn(name, SETS["day"].lamps[0], (.1, .2, .4)), float)
    assert np.isfinite(p).all() and p.min() >= 0 and p.max() < 5
    assert np.abs(p[:, 0] - p[:, -1]).max() < .05
    assert lighting.KEY in str(reflections.light(p.astype(np.float16), 0.0).key)
