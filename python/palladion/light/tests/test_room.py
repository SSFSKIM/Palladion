"""A lamp that is added to a drawn world: which lamps those are and where they stand, who is lit by which and as what, and what is refused by name."""

from types import SimpleNamespace

import pytest

import palladion as P
from palladion import expr as X
from palladion.core.scene import SceneInvalid
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.light.room import BULB, FILL


def pane(w: float = 2, h: float = 1, color="#7a5a48") -> P.Rectangle:
    return P.Rectangle(width=w, height=h, fill_color=color, fill_opacity=1, stroke_width=0)


def stage(**scene) -> SimpleNamespace:
    """A floor under the camera, a wall and two people on it, a bulb between them, and a title over it all."""
    floor = pane(16, 40).move_to((0, 20, 0)).lay_flat(below=1.6)
    wall = pane(16, 6).stand_on(floor, at=(0, 14))
    girl, boy = (P.VGroup(pane(.5, 1.7), pane(.3, .3).shift(P.UP)).stand_on(floor, at=at) for at in ((-1.2, 6), (1.2, 11)))
    bulb = pane(.1, .1).stand_on(floor, at=(0, 8.5), above=2.4)
    title = pane(3, .4).to_edge(P.UP)
    out = P.Scene(**scene)
    out.add(floor, wall, bulb, girl, boy, title)
    return SimpleNamespace(scene=out, floor=floor, wall=wall, girl=girl, boy=boy, bulb=bulb, title=title)


class Read:
    """What a package has of the light of a world."""

    def __init__(self, scene: P.Scene) -> None:
        scene.wait(1)
        self.comp = fb.ScenePackage.GetRootAs(container.read(scene.to_wire()).ir).Composition()
        self.light = self.comp.WorldLight()
        self.lamps = [] if self.light is None else [self.comp.Nodes(self.light.Lamps(k)) for k in range(self.light.LampsLength())]
        self.shadows = None if self.light is None or self.light.ShadowsIsNone() else [bool(self.light.Shadows(k)) for k in range(self.light.ShadowsLength())]

    def kinds(self) -> list:
        out = []
        for n in self.lamps:
            lamp = fb.FormLamp()
            lamp.Init(n.Kind().Bytes, n.Kind().Pos)
            out.append({fb.FormLampKind.Near: "near", fb.FormLampKind.Far: "far"}[lamp.Kind()])
        return out

    def said(self) -> list[tuple]:
        """What is said of light, in the order of the nodes: how a layer or something in it is lit."""
        out = []
        for i in range(self.comp.NodesLength()):
            if (lit := self.comp.Nodes(i).Lit()) is not None:
                out.append("unlit" if lit.Unlit() else (tuple(lit.Lamps(k) for k in range(lit.LampsLength())), "body" if lit.Body() else "wall"))
        return out

    def value(self, node, prop, by=0.0):
        for k in range(node.PropertiesLength()):
            if (p := node.Properties(k)).Id() == prop:
                if p.ValueType() != fb.Value.Constant:
                    return ("by a tracker",)
                c = fb.Constant()
                c.Init(p.Value().Bytes, p.Value().Pos)
                return tuple(c.Values(j) for j in range(c.ValuesLength()))
        return by


def test_a_lamp_that_is_added_lights_all_that_stands_in_the_world_and_no_title() -> None:
    s = stage()
    s.wall.set(form=P.Flat())
    s.scene.add(P.Lamp(s.bulb), P.Lamp(direction=(-.5, .5, .5)))
    has = Read(s.scene)
    assert has.kinds() == ["near", "far"] and has.shadows is None  # none said: all throw them
    # A floor is a wall by itself, a card is one where that is said, and the title has no word of light.
    assert sorted(has.said()) == sorted([((0, 1), "wall")] * 2 + [((0, 1), "body")] * 3)


def test_a_film_without_such_a_lamp_has_no_word_of_it() -> None:
    s = stage()
    s.boy.set_light(P.Lamp(s.bulb))
    has = Read(s.scene)
    assert has.light is None and has.said() == []


def test_a_lamp_in_the_group_that_it_is_given_to_lights_that_alone() -> None:
    s, lamp = stage(), P.Lamp((1, 1))
    room = P.VGroup(pane(3, 2), lamp)
    room[0].set_light(lamp)
    s.scene.add(room.at_distance(7))
    assert Read(s.scene).light is None
    s, lamp = stage(), P.Lamp((1, 1)).at_distance(9)
    s.boy[0].set_light(lamp)
    s.scene.add(lamp)
    assert Read(s.scene).kinds() == ["near"]


def test_who_a_lamp_is_for_and_who_not() -> None:
    s = stage()
    s.scene.add(P.Lamp(s.bulb, only=[s.girl, s.wall]), P.Lamp(direction=(0, 1, 1), exclude=s.girl[1], casts_shadows=False), P.Lamp((0, 0)).at_distance(9))
    has = Read(s.scene)
    assert has.shadows == [True, False, True]
    said = has.said()
    assert said.count(((0, 1, 2), "body")) == 2 and ((0, 2), "body") in said  # the wall and she; her head
    assert ((1, 2), "wall") in said and said.count(((1, 2), "body")) == 3  # the floor; he, the bulb, and the group that she is


def test_what_keeps_its_own_light_and_what_shines() -> None:
    s = stage()
    s.boy.set_light(P.Lamp((3, 2)))
    s.bulb.set(unlit=True)
    s.girl[1].set(unlit=True)
    s.scene.add(P.Lamp(s.bulb))
    assert Read(s.scene).said().count("unlit") >= 3


def test_how_much_light_there_is_without_a_lamp_and_how_large_a_lamp_is() -> None:
    of = lambda has: has.value(has.comp.Nodes(has.light.Fill()), fb.PropertyId.LightGain, (1,))[0]  # noqa: E731
    size = lambda has: has.value(has.lamps[0], fb.PropertyId.LightSoftness, (0,))[0]  # noqa: E731
    s = stage()
    s.scene.add(P.Lamp(s.bulb))
    has = Read(s.scene)
    assert of(has) == pytest.approx(FILL) and size(has) == pytest.approx(.05)
    s = stage(fill_light=.7)
    s.scene.add(P.Lamp((0, 0)).at_distance(9))
    has = Read(s.scene)
    assert of(has) == pytest.approx(.7) and size(has) == pytest.approx(BULB)
    s = stage()
    s.scene.add(P.Lamp(s.bulb, radius=.4))
    assert size(Read(s.scene)) == "by a tracker"


@pytest.mark.parametrize(("lamp", "match"), [
    (lambda s: P.Lamp((0, 0)), "at_distance|stand_on"),
    (lambda s: P.Lamp(sky="#26304e"), "fill_light"),
    (lambda s: P.Lamp(picture=pane()), "picture lights the drawings it is given to"),
    (lambda s: P.Lamp((0, 0, 3), size=(1, 1)), "a panel lights solids"),
])
def test_what_cannot_light_a_world_says_what_can(lamp, match) -> None:
    s = stage()
    s.scene.add(lamp(s))
    with pytest.raises(SceneInvalid, match=match):
        s.scene.wait(1)
        s.scene.to_wire()


@pytest.mark.parametrize("word", ["only", "exclude", "casts_shadows", "radius"])
def test_words_of_a_lamp_that_lights_a_scene_are_refused_of_one_that_is_given(word) -> None:
    s = stage()
    s.boy.set_light(P.Lamp(s.bulb, **{word: {"casts_shadows": False, "radius": .1}.get(word, s.girl)}))
    s.scene.wait(1)
    with pytest.raises(SceneInvalid, match=f"{word}="):
        s.scene.to_wire()


def test_a_lamp_is_in_the_plane_of_what_it_burns_at_whatever_moves_that() -> None:
    s = stage()
    s.bulb.stretch(1 + .1 * X.sin(P.time()), 1)
    s.scene.add(P.Lamp(s.bulb), P.Lamp(s.girl, front=.3))
    has = Read(s.scene)
    at = [has.value(n, fb.PropertyId.Translation, (0, 0, 0)) for n in has.lamps]
    assert at[0][2] == 0 and at[1] == ("by a tracker",)


def test_how_large_a_lamp_is_is_a_number_that_moves() -> None:
    lamp = P.Lamp((0, 0), radius=.2)
    assert lamp.radius.base == .2 and P.Lamp((0, 0)).radius is None
    lamp.radius = .3
    assert lamp.radius.base == .3
    with pytest.raises(ValueError, match="said once"):
        P.Lamp((0, 0), radius=.2, soft=.1)
    with pytest.raises(ValueError, match="angular_size="):
        P.Lamp(direction=(1, 0, 0)).radius = .2


def test_more_lamps_than_a_world_has_room_for() -> None:
    s = stage()
    s.scene.add(*(P.Lamp((k * .1, 0)).at_distance(9) for k in range(33)))
    s.scene.wait(1)
    with pytest.raises(SceneInvalid, match="32 at most"):
        s.scene.to_wire()
