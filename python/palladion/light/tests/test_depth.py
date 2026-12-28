"""Light between drawings that stand apart in the world: which planes it goes by, what a lamp there is, and what is refused by name."""

from types import SimpleNamespace

import pytest

import palladion as P
from palladion import light as module
from palladion.core import Group
from palladion.core.scene import SceneInvalid
from palladion.light.depth import SINKS, OnPlane
from palladion.light.ground import CRISP
from palladion.light.lamp import SPREADS_THERE
from palladion.mobject.values import fold, is_expr
from palladion.rig.reads import as_it_begins


def pane(w: float = 2, h: float = 1, color="#7a5a48") -> P.Rectangle:
    return P.Rectangle(width=w, height=h, fill_color=color, fill_opacity=1, stroke_width=0)


def stage(lamp=None, **said) -> SimpleNamespace:
    """A floor laid under the camera, a wall that stands on it, two people, a bulb between them that a lamp burns at."""
    ground = P.Ground(below=1.6)
    floor = pane(16, 40).move_to((0, 20, 0)).lay_flat(below=1.6)
    wall = pane(16, 6).move_to((0, 3, 0)).stand_on(ground, at=(0, 14), foot=(0, 0))
    girl, boy = (pane(.5, 1.7).move_to((0, .85, 0)).stand_on(ground, at=at) for at in ((-1.2, 6), (1.2, 11)))
    bulb = pane(.1, .1).stand_on(ground, at=(0, 8.5), above=2.4)
    lamp = lamp or P.Lamp(bulb, **said)
    scene = P.Scene()
    scene.add(floor, wall, bulb, girl, boy)
    return SimpleNamespace(ground=ground, floor=floor, wall=wall, girl=girl, boy=boy, bulb=bulb, lamp=lamp, scene=scene)


def begins(v) -> float:
    return as_it_begins(v) if is_expr(v) else float(v)


def rows(form) -> list[tuple]:
    """The marks of a Form, four numbers each."""
    v = [fold(c) for c in form.components]
    return [tuple(v[k:k + 4]) for k in range(0, len(v), 4)]


@pytest.fixture
def made(monkeypatch):
    """What light some shapes have as the package is written, the forms by their marks and the layers that hold them."""
    settle = module.settle

    def layer(node):
        while node is not None and not node.world:
            node = node.parent
        return node

    def of(scene, *shapes, at=None, whose=()) -> list:  # and the layers of `whose`
        out = []

        def also(*a) -> None:
            settle(*a)
            for h in shapes:
                paint = h.node.fill_paint.node
                sheets = [(c.stands, layer(c.stands), rows(c.stands)) for c in paint.casters if c.stands is not None]
                lights = [c.lamp for c in paint.children if hasattr(c, "lamp")]
                out.append(SimpleNamespace(form=rows(paint.form), casters=paint.casters, sheets=sheets, shadow=paint.shadow,
                                           said=h.node.lit, lamps=[(layer(n), begins(n.base("translation")[2])) for n in lights]))

            for h in whose:
                out.append(layer(h.node))

        monkeypatch.setattr(module, "settle", also)
        try:
            scene.to_wire(at=at)
        finally:
            monkeypatch.setattr(module, "settle", settle)
        return out
    return of


def test_a_thing_throws_its_shadow_by_its_own_plane_whatever_it_falls_on(made) -> None:
    s = stage(reach=5)
    s.floor.set_light(s.lamp, casts=[s.girl, s.boy])
    s.wall.set_light(s.lamp, form=P.Flat(), casts=s.boy)
    s.scene.play(s.scene.camera.animate.travel(3), s.girl.animate.stand_on(s.ground, at=(2, 9)))
    floor, wall, girl, boy = made(s.scene, s.floor, s.wall, whose=(s.girl, s.boy))
    assert isinstance(floor.said.form, OnPlane) and floor.form[0] == (0, 0, 1, 0)  # level, with nothing said of a form
    assert wall.form[0][:3] == (0, 0, 1)
    assert {id(layer) for _, layer, _ in floor.sheets} == {id(girl), id(boy)}  # each in the layer of its own thing
    assert type(girl) is type(boy) is Group  # which holds it, though it is one shape: no picture can be of a layer
    of_boy = {id(form) for form, layer, _ in floor.sheets if layer is boy}
    assert of_boy == {id(form) for form, _, _ in wall.sheets}  # one of it, for the floor and the wall
    n, across, up, under, (much, crisp, gains, clear) = wall.sheets[0][2]
    sinks = SINKS * CRISP
    assert (n, across, under) == ((0, 0, 1, 0), (1, 0, 0, 0), (0, 0, 0, 1)) and (much, clear) == (1, 0)
    assert (up[0], up[2]) == (0, 0) and 1 - up[1] == pytest.approx(sinks) and up[3] > 0  # its foot goes into the ground, its head stays
    assert 0 < crisp <= CRISP * 1.7 and gains == SPREADS_THERE  # in the lengths of its layer
    assert not any(is_expr(v) for f in (floor, wall) for _, _, rows in f.sheets for row in rows for v in row)  # nothing follows the camera, or who walks


def test_what_lies_flat_throws_its_shadow_from_where_it_is(made) -> None:
    s = stage()
    table = pane(2, 1).move_to((1, 8, 0)).lay_on(s.ground.level(.8))
    s.scene.add(table)
    s.floor.set_light(s.lamp, casts=table)
    floor, there = made(s.scene, s.floor, whose=[table])
    assert floor.sheets and all(layer is there and rows[2] == (0, 1, 0, 0) for _, layer, rows in floor.sheets)


def test_a_lamp_that_burns_at_something_of_the_world_is_there(made) -> None:
    for said, front in ({}, 0), ({"front": .3}, .3):
        s = stage(**said)
        s.floor.set_light(s.lamp)
        floor, bulb = made(s.scene, s.floor, whose=[s.bulb])
        (own, before), = floor.lamps[:1]
        assert own is not bulb and own.world is bulb.world and own.base("distance") == bulb.base("distance")
        assert before == pytest.approx(front * 20 / 8.5)  # in the lengths of what is seen so far away, and not before it, as the lamp of a flat picture is


def test_a_lamp_that_is_not_drawn_stands_in_the_world_without_being_added(made) -> None:
    for place in (lambda lamp, s: lamp.stand_on(s.ground, at=(1, 10), above=3), lambda lamp, s: lamp.at_distance(10), lambda lamp, s: lamp.stand_on(P.Ground(below=1.7), at=(1, 10), above=3)):
        s = stage(P.Lamp((0, 0)))
        place(s.lamp, s)
        s.floor.set_light(s.lamp, casts=s.boy)
        floor, = made(s.scene, s.floor)
        (own, before), = floor.lamps[:1]
        assert own is not None and before == 0 and floor.sheets


def test_a_lamp_between_two_distances_is_between_them(made) -> None:
    """Without a ground and without shadows: before it, it lights a back, and behind it a front."""
    bulb, near, far = pane(.1, .1).at_distance(10), pane(1, 2).at_distance(8), pane(8, 5).at_distance(12)
    lamp, scene = P.Lamp(bulb), P.Scene()
    near.set_light(lamp)
    far.set_light(lamp, form=P.Flat())
    scene.add(far, bulb, near)
    wall, at = made(scene, far, whose=[bulb])
    (own, before), = wall.lamps[:1]
    assert own.world is at.world and before == 0


def test_a_flame_whose_outline_moves_burns_where_it_is(made) -> None:
    tall = P.ValueTracker(1.0)
    flame = pane(.1, .1).stretch(tall.value, 1, about_edge=P.DOWN).at_distance(10)
    wall, scene = pane(8, 5).at_distance(12), P.Scene()
    assert module._middle(P.Lamp(flame)) is None  # its outline follows a value
    wall.set_light(P.Lamp(flame), form=P.Flat())
    scene.add(wall, flame)
    scene.play(tall.animate.set_value(2))
    lit, at = made(scene, wall, whose=[flame])
    (own, before), = lit.lamps[:1]
    assert own.world is at.world and before == 0


def test_what_is_flat_still_throws_its_shadow_on_what_has_a_distance(made) -> None:
    wall, girl, scene = pane(8, 5).at_distance(14), pane(1, 2), P.Scene()
    wall.set_light(P.Lamp((1, 1)), form=P.Flat(-1.5), casts=girl)
    scene.add(wall, girl)
    assert made(scene, wall)[0].casters


def test_the_softness_that_is_said_of_a_lamp_is_kept(made) -> None:
    s = stage(soft=.05)
    s.floor.set_light(s.lamp, casts=s.boy)
    floor, = made(s.scene, s.floor)
    gains = floor.sheets[0][2][4][2]
    assert is_expr(gains) or gains == pytest.approx(.05)
    assert floor.shadow[3] == pytest.approx(module._RAMP * .05)


def test_a_frame_alone_takes_the_numbers_of_the_film(made) -> None:
    def film():
        s = stage(reach=5)
        s.floor.set_light(s.lamp, casts=[s.girl, s.boy])
        s.wall.set_light(s.lamp, form=P.Flat(), casts=s.boy)
        s.scene.play(s.scene.camera.animate.travel(3), s.girl.animate.stand_on(s.ground, at=(2, 9)), run_time=2)
        return s
    a, b = film(), film()
    whole, alone = made(a.scene, a.floor, a.wall), made(b.scene, b.floor, b.wall, at=1.5)
    for x, y in zip(whole, alone):
        assert x.form == y.form and x.shadow == y.shadow and [r for _, _, r in x.sheets] == [r for _, _, r in y.sheets]


def test_a_floor_painted_as_it_is_seen_lies_on_its_plane(made) -> None:
    scene, sun = P.Scene(), P.Lamp(direction=(.35, .4, -1))
    floor = P.Polygon((-7, -4, 0), (7, -4, 0), (7, -.4, 0), (-7, -.4, 0), fill_opacity=1, stroke_width=0).at_distance(below=1.6)
    girl = pane(1, 3).move_to((0, -1.7, 0)).stand_on(floor)
    floor.set_light(sun, casts=girl)
    scene.add(floor, girl)
    scene.play(scene.camera.animate.travel(2))
    paint, = made(scene, floor)
    (a, b, c, d), (x, y, k, _) = paint.form
    # Its eye is over the middle of the frame, as far before the card as that is from the camera: what is drawn at the horizon is seen along the plane, for ever.
    assert (x, y) == pytest.approx((0, 0)) and k > 0
    assert a == pytest.approx(0) and b > 0 and d + c / k > 0
    assert c == pytest.approx(0, abs=1e-9)
    scene, moved = P.Scene(), floor.copy()
    moved.set_light(sun)
    scene.add(moved)
    with pytest.raises(SceneInvalid, match="its light goes by where it was drawn"):
        inner = P.VGroup(P.Square(1, fill_opacity=1), P.Polygon((-7, -4, 0), (7, -4, 0), (7, -.4, 0), (-7, -.4, 0), fill_opacity=1)).at_distance(below=1.6)
        inner[0].set_light(sun)
        scene = P.Scene()
        scene.add(inner)
        scene.play(inner[0].animate.shift(P.RIGHT))
        scene.to_wire()


def test_what_stands_beside_one_another_only_is_lit_as_it_was(made) -> None:
    """Drawings at distances, without a ground: a lamp in the group of one, a wall with its marks and a shadow within the group."""
    lamp, girl, wall = P.Lamp((1, 1)), pane(1, 2), pane(8, 5)
    wall.set_light(lamp, form=P.Flat(-1.5), casts=girl)
    girl.set_light(lamp)
    room, scene = P.VGroup(wall, girl, lamp).at_distance(12), P.Scene()
    scene.add(room)
    paint, = made(scene, wall)
    assert paint.said.stuff is not module._LAID and all(c.stands is None for c in paint.casters) and paint.casters
    assert paint.lamps[0][1] == 1.5


def test_a_wall_in_the_world_is_even_unless_its_stuff_says_otherwise(made) -> None:
    s = stage()
    s.wall.set_light(s.lamp, form=P.Flat())
    assert made(s.scene, s.wall)[0].said.grain == 0
    s = stage()
    s.wall.set_light(s.lamp, form=P.Flat(), stuff="cloth")
    assert made(s.scene, s.wall)[0].said.grain != 0


def test_what_cannot_be_is_said_at_its_line() -> None:
    def refused(match: str, does, lamp=None) -> None:
        s = stage(lamp)
        does(s)
        with pytest.raises(SceneInvalid, match=match) as e:
            s.scene.to_wire()
        assert "test_depth.py" in str(e.value)

    sun = P.Lamp(direction=(.3, .5, .8))

    def flat(s) -> None:
        cat = pane()
        s.scene.add(cat)
        s.floor.set_light(s.lamp, casts=cat)

    refused("is flat while", flat)
    refused("has no place there", lambda s: s.floor.set_light(s.lamp), P.Lamp((0, 0)))
    refused("doesn't lie on it", lambda s: s.boy.set_light(s.lamp, form=P.Ground(below=1.6)))
    refused("lies on another plane", lambda s: s.floor.set_light(s.lamp, form=P.Ground(below=3)))
    refused("cut the opening into the wall", lambda s: s.floor.set_light(s.lamp), P.Lamp(direction=(.3, .5, .8), through=pane()))

    refused("cut the opening into the wall", lambda s: s.wall.set_light(s.lamp, form=P.Flat()), P.Lamp(direction=(.3, .5, .8), through=pane()))

    def road(s, below) -> P.Mobject:
        out = P.Polygon((-7, -4, 0), (7, -4, 0), (7, -.4, 0), (-7, -.4, 0), fill_opacity=1, stroke_width=0).at_distance(below=below)
        s.scene.add(out)
        return out

    def follows(s) -> None:
        way, one = P.ValueTracker(0), road(s, 1.6)
        one.always.shift((way.value, 0, 0))
        one.set_light(s.lamp)
        s.scene.play(way.animate.set_value(1))

    def slides(s) -> None:
        one = road(s, .6)
        s.floor.set_light(s.lamp, casts=one)
        s.scene.play(one.animate.shift(.1 * P.UP))

    def leaves(s) -> None:
        one = road(s, 1.6)
        one.set_light(s.lamp)
        s.scene.wait()
        one.at_distance(None)
        s.scene.wait()

    refused("its light goes by where it was drawn", follows)
    s = stage()  # what throws its shadow may move in its plane: the light goes by where the picture has it
    slides(s)
    assert s.scene.to_wire()
    refused("doesn't stay in the world", leaves)

    def room_and_lamp(s) -> None:
        room = pane(8, 4).move_to((0, -2, 0))
        room.set_light(s.lamp, form=P.Ground(-3, horizon=1))
        s.scene.add(room.at_distance(9))

    refused("its lamp burns in another layer", room_and_lamp)

    def painted(s) -> None:
        room = pane(8, 4).move_to((0, -2, 0))
        room.set_light(sun, form=P.Ground(-3, horizon=1), casts=s.girl)
        s.scene.add(room.at_distance(9))

    refused("light doesn't go between the two", painted)
