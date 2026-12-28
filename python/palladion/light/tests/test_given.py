"""Light that drawn things give: which room it is that what is lit is in, what shines there and what stands in the way, and where each of it lies."""

import math
import warnings

import numpy as np
import pytest

import palladion as P
from palladion import light as module
from palladion.core import nodes as N
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr
from palladion.light.given import CLOSED, FACTOR, GAP, OFF, ROUND, drawn_so
from palladion.light.tests.test_ground import FLOOR, WALL, marks, pane, scene_of, value

RUG = "#a03a34"


@pytest.fixture
def given(monkeypatch):
    """The light that comes to each of some shapes from what is drawn, as the package is written."""
    settle = module.settle

    def of(scene, *shapes, at=None, look=lambda light: light) -> list:
        seen = []

        def also(*a) -> None:
            settle(*a)
            seen.extend(look(h.node.fill_paint.node.wide) for h in shapes)  # before the scene is put back as the script left it

        monkeypatch.setattr(module, "settle", also)
        scene.to_wire(at=at)
        monkeypatch.setattr(module, "settle", settle)
        return seen
    return of


def a_room(*lamps, casts=None, ground=None, **said) -> tuple:
    floor, wall = pane(14, 3.2, color=FLOOR).move_to((0, -2.7, 0)), pane(14, 5.1, color=WALL).move_to((0, 1.45, 0))
    rug = pane(3, .6, color=RUG).move_to((1, -2.6, 0))
    ground = ground or P.Ground(-2.6, horizon=.9)
    P.VGroup(wall, floor, rug).set_light(*lamps, form={FLOOR: ground, RUG: ground, WALL: ground.wall(-1.1)}, casts=casts, **said)
    return wall, floor, rug, ground


def number(light, k: int, at: dict = {}) -> float:  # noqa: B006
    return value(light.components[k], at)


def drawn_in(space: np.ndarray, by, place) -> np.ndarray:
    """Where the scene shows a place of a room's `space`, by the sheet of what stands there."""
    _, *rows, _ = marks(by.stands)
    q = np.array(rows) @ [*place, 1]
    return (space @ [q[0] / q[2], q[1] / q[2], 1])[:2]


def where(light) -> tuple:
    """A light with where its space lies in the scene."""
    return light, scene_of(light.parent)


def of_kind(light, kind: str) -> list:
    return [by for by in light.gives if by.kind == kind]


def test_a_room_has_one_light_for_all_that_is_in_it(given) -> None:
    sun = P.Lamp(direction=(-.5, .6, .5))
    girl = pane(.8, 2, color=P.BLUE).move_to((-2, -1.6, 0)).set_light(sun)
    wall, floor, rug, ground = a_room(sun, casts=girl)
    rug.set_light(gives=.3)
    scene = P.Scene()
    scene.add(wall, floor, rug, girl)
    (a, space), (b, _), (c, _), (d, _) = given(scene, wall, floor, rug, girl, look=where)
    assert a is b is c is d and a.closed == CLOSED and number(a, a.factor) == FACTOR == 4
    first, second = a.gives
    assert {first.kind, second.kind} == {"surface"} and first.nodes == (wall.node,) and set(second.nodes) == {floor.node, rug.node}  # one plane, one drawing
    assert {n: number(a, k) for n, k in zip(second.nodes, second.at)} == {floor.node: 1, rug.node: .3}
    by, = a.stoppers
    assert by.nodes == (girl.node,) and marks(by.stands)[-1] == pytest.approx((.9, 0, 0, 0))
    # Its space is the drawing's from the place that its eye looks straight at, and each sheet is drawn where it is seen.
    eye = ground.eye
    for on, sheet, q in ((ground.wall(-1.1), first, (2, 1)), (ground, second, (-3, -2.2)), (ground, second, (4, -3.4))):
        x, y, z = on.drawn(*q)
        here = (x - eye.x, y - eye.y, z)
        assert np.allclose(drawn_in(space, sheet, here), q, atol=1e-6) and marks(sheet.stands)[0] @ [*here, 1] == pytest.approx(0, abs=1e-9)
    assert marks(by.stands)[0] @ [0, 0, 0, 1] == pytest.approx(-ground.drawn(-2, -2.6)[2], abs=1e-9)


def test_who_else_a_lamp_of_the_room_lights_is_in_it_and_another_ground_is_another_room(given) -> None:
    sun, moon = P.Lamp(direction=(-.5, .6, .5)), P.Lamp(direction=(.5, .6, .5))
    wall, floor, rug, _ = a_room(sun)
    man, stranger = pane(.8, 2).set_light(sun), pane(.8, 2).shift(P.RIGHT).set_light(moon)
    field = pane(5, 1).move_to((0, -3, 0)).set_light(moon, form=P.Ground(-2.6, horizon=.9))
    alone = pane(1, 1).set_light(P.Lamp((0, 0)))
    scene = P.Scene()
    scene.add(wall, floor, rug, field, man, stranger, alone)
    a, b, c, d, e = given(scene, floor, man, stranger, field, alone)
    assert a is b and c is not a and c.closed == 0 and of_kind(c, "surface")[0].nodes == (field.node,)
    assert d is None and e is None  # a field gives itself nothing, and no ground is where that one is


def test_light_that_is_given_costs_nothing_where_it_is_none(given) -> None:
    sun = P.Lamp(direction=(-.5, .6, .5))
    wall, floor, rug, _ = a_room(sun, gives=0)
    scene = P.Scene()
    scene.add(wall, floor, rug)
    assert given(scene, wall, floor) == [None, None]
    much = P.ValueTracker(0)
    wall, floor, rug, _ = a_room(sun)
    for shape, gives in ((wall, 0), (floor, much.value), (rug, 0)):
        shape.set_light(gives=gives)
    scene = P.Scene()
    scene.add(wall, floor, rug)
    light, = given(scene, wall)
    by = of_kind(light, "surface")[1]
    k = by.at[by.nodes.index(floor.node)]
    assert isinstance(light.components[k], Expr) and number(light, k, {much.node: .7}) == pytest.approx(.7)


def test_how_closed_a_room_is_follows_from_its_walls_or_is_said(given) -> None:
    sun = P.Lamp(direction=(-.5, .6, .5))
    for ground, with_wall, closed in ((P.Ground(-2.6, horizon=.9), True, .5), (P.Ground(-2.6, horizon=.9, closed=.8), True, .8), (P.Ground(-2.6, horizon=.9, closed=.2), False, .2)):
        wall, floor, rug, _ = a_room(sun, P.Lamp(picture=(tv := pane(1, 1))), ground=ground)
        scene = P.Scene()
        scene.add(tv, floor, *([wall] if with_wall else []))
        assert given(scene, floor)[0].closed == closed
    with pytest.raises(ValueError, match="closed= goes from 0"):
        P.Ground(-2.6, horizon=.9, closed=2)
    with pytest.raises(NotImplementedError, match="how closed its room is"):
        P.Ground(-2.6, horizon=.9, closed=P.ValueTracker(1).value)


def test_a_copy_of_a_room_is_a_room_and_a_rug_laid_twice_is_in_the_same(given) -> None:
    sun = P.Lamp(direction=(-.5, .6, .5))
    girl = pane(.8, 2, color=P.BLUE).move_to((-2, -1.6, 0)).set_light(sun)
    wall, floor, rug, _ = a_room(sun, casts=girl)
    mat = rug.copy().shift(3 * P.LEFT)
    room = P.VGroup(wall, floor, rug, girl)
    other = room.copy()
    room.scale(.4).shift(3 * P.LEFT)
    mat.scale(.4, about_point=P.ORIGIN).shift(3 * P.LEFT)
    other.scale(.4).shift(3 * P.RIGHT)
    scene = P.Scene()
    scene.add(room, mat, other)
    (a, here), (b, _), (c, there), (d, _) = given(scene, floor, mat, other[1], other[3], look=where)
    assert a is b and c is d and a is not c
    assert set(a.gives[1].nodes) == {floor.node, rug.node, mat.node} and c.stoppers[0].nodes == (other[3].node,) and a.stoppers[0].nodes == (girl.node,)
    assert np.allclose([marks(by.stands) for by in c.gives], [marks(by.stands) for by in a.gives])  # each in a space of its own, which are alike
    assert np.allclose(here[:, 2], (-3, floor.get_top()[1] + .4 * 2, 1)) and np.allclose(there[:, 2] - here[:, 2], (6, 0, 0), atol=1e-6) and np.allclose((here[:2, :2], there[:2, :2]), .4 * np.eye(2))


def test_a_picture_shines_from_where_it_is_said_to_stand(given) -> None:
    ground = P.Ground(-2.6, horizon=.9)
    foot = P.Dot((2, -2, 0))
    screen = lambda: pane(1, 1).move_to((2, 0, 0))  # noqa: E731
    for lamp, z in ((P.Lamp(picture=screen(), away=ground.wall(-1.1)), ground.drawn(0, -1.1)[2]), (P.Lamp(picture=screen(), front=1.5, strength=3), 1.5), (P.Lamp(picture=screen()), 0),
                    (P.Lamp(picture=screen(), front=ground.under(foot)), ground.drawn(2, -2)[2]), (P.Lamp(picture=screen()).stand_on(ground.level(1)), ground.level(1).drawn(2, -.5)[2])):
        boy = pane(.8, 2).move_to((-1, -1.6, 0)).set_light(lamp)
        scene = P.Scene()
        scene.add(lamp.picture, boy)
        light, = given(scene, boy)
        by, = light.gives
        assert by.kind == "picture" and by.nodes == (lamp.picture.node,) and by.at == (1,) and number(light, 1) == 16 * lamp.strength.base and light.closed == 0
        plane = marks(by.stands)[0]
        assert plane == pytest.approx((0, 0, 1, -z - (GAP if lamp.away else 0))) and not light.stoppers


def before_the_wall(given, picture, ground, wall=None, moving=None, **said) -> list:
    """How far before a lit wall a picture shines, at each of some values."""
    lamp, wall = P.Lamp(picture=picture, **said), wall or ground.wall(-1.1)
    shape = pane(14, 5.1, color=WALL).move_to((0, 1.45, 0)).set_light(lamp, form=wall)
    scene = P.Scene()
    scene.add(shape, picture)
    light, = given(scene, shape)
    by, = of_kind(light, "picture")
    n, r = wall.plane.n, wall.plane.r
    rows = [marks(by.stands, {moving.node: v} if moving else {}) for v in ((0, .5) if moving else (0,))]
    assert all(np.allclose(row[0][:3], n) for row in rows)
    return [r - row[0][3] for row in rows]


def test_what_shines_hangs_a_little_before_its_wall(given) -> None:
    ground = P.Ground(-2.6, horizon=.9)
    at = ground.wall(-1.1)
    far = 1 + -ground.drawn(0, -1.1)[2] / 10  # how much larger what is drawn there is than it is drawn
    ring = lambda width: P.Circle(.8, stroke_width=width).move_to((2, 1.8, 0))  # noqa: E731
    assert before_the_wall(given, ring(2), ground, away=at) == pytest.approx([OFF * .02 * far], rel=.01)
    assert before_the_wall(given, pane(3, .03), ground, away=at) == pytest.approx([OFF * .03 / 1.01 * far], rel=1e-3)
    assert before_the_wall(given, pane(2.8, 1.8), ground, away=at) == pytest.approx([GAP])
    assert before_the_wall(given, pane(2, 1), ground, away=at, gap=.25) == pytest.approx([.25])
    assert before_the_wall(given, pane(2, 1), ground, away=at, gap=0) == pytest.approx([0])
    much = P.ValueTracker(0)
    assert before_the_wall(given, pane(2, 1), ground, away=at, gap=much.value, moving=much) == pytest.approx([0, .5])
    off = pane(2, 1).set_opacity(0)  # a screen that comes on later is no line
    assert before_the_wall(given, off, ground, away=at) == pytest.approx([GAP])
    assert drawn_so(P.Text("OPEN", font_size=96))[0] == pytest.approx(2 * drawn_so(P.Text("OPEN"))[0]) and .03 < drawn_so(P.Text("OPEN"))[0] < .1
    side = ground.wall((3, -1.1), 60 * P.DEGREES)
    assert before_the_wall(given, pane(3, 2), ground, wall=side, away=side) == pytest.approx([GAP])


def test_it_hangs_so_however_it_came_to_the_wall_and_else_stands_where_it_does(given) -> None:
    ground, foot = P.Ground(-2.6, horizon=.9), P.Dot((0, -1.1, 0))
    z = ground.drawn(0, -1.1)[2]
    assert before_the_wall(given, pane(2, 1), ground, front=z) == pytest.approx([GAP])
    assert before_the_wall(given, pane(2, 1), ground, front=ground.under(foot)) == pytest.approx([GAP])
    assert before_the_wall(given, pane(2, 1), ground, front=z, gap=0) == pytest.approx([0])
    assert before_the_wall(given, pane(2, 1), ground, front=z + 1) == pytest.approx([1])
    assert before_the_wall(given, pane(2, 1), ground, front=z - 1) == pytest.approx([-1])  # behind it
    assert before_the_wall(given, pane(2, 1), ground, front=z + 1, gap=.3) == pytest.approx([1])
    comes = P.ValueTracker(0)
    assert before_the_wall(given, pane(2, 1), ground, front=z + .5 - comes.value, moving=comes) == pytest.approx([.5, GAP])
    lamp_shade = pane(1, 1).move_to((0, -.6, 0))
    lamp_shade.stand_on(ground)
    assert before_the_wall(given, lamp_shade, ground) == pytest.approx([GAP])


def test_a_copied_and_a_scaled_room_has_its_sign_as_far_before_its_wall(given) -> None:
    ground, sign = P.Ground(-2.6, horizon=.9), P.Circle(.8, stroke_width=2).move_to((2, 1.8, 0))
    neon = P.Lamp(picture=sign, away=ground.wall(-1.1))
    wall, floor, rug, _ = a_room(neon, ground=ground)
    room = P.VGroup(wall, floor, rug, sign, neon)
    other = room.copy().scale(.5).shift(8 * P.RIGHT)
    scene = P.Scene()
    scene.add(room, other)
    scene.play(room.animate.scale(.7))
    a, b = given(scene, wall, other[0])
    assert marks(of_kind(a, "picture")[0].stands)[0] == pytest.approx(marks(of_kind(b, "picture")[0].stands)[0], rel=1e-9)


def test_a_lamp_that_hangs_over_a_place_follows_it(given) -> None:
    ground, foot, screen, floor = P.Ground(-2.6, horizon=.9), P.Dot((0, -2, 0)), pane(1, 1), pane(10, 2, color=FLOOR).move_to((0, -3, 0))
    y = P.ValueTracker(-2)
    foot.always.move_to((0, y.value, 0))
    floor.set_light(P.Lamp(picture=screen, front=ground.under(foot)), form=ground)
    scene = P.Scene()
    scene.add(screen, foot, floor)
    light, = given(scene, floor)
    by, = of_kind(light, "picture")
    for v in (-2, -1.4):
        assert -marks(by.stands, {y.node: v})[0][3] == pytest.approx(ground.drawn(0, v)[2])


def test_a_picture_is_followed_as_it_is_drawn(given) -> None:
    red, blue, green = pane(1, 1, color=P.RED), pane(1, 1, color=P.BLUE), pane(1, 1, color=P.GREEN)
    screen = P.VGroup(red, blue)
    boy = pane(.8, 2).shift(2 * P.LEFT)
    boy.set_light(P.Lamp(picture=screen))
    scene = P.Scene()
    scene.add(red, boy)
    scene.play(P.FadeIn(blue), P.FadeOut(red))
    scene.play(P.ReplacementTransform(blue, green))
    screen.add(late := pane(.2, .2))
    scene.play(P.FadeIn(late))
    light, = given(scene, boy)
    nodes = light.gives[0].nodes
    assert {red.node, blue.node, green.node, late.node} <= set(nodes)


def test_what_is_never_on_the_scene_shines_unseen(given) -> None:
    fire = P.VGroup(pane(1, 1, color=P.RED), pane(.5, .5, color=P.YELLOW))
    boy = pane(.8, 2).shift(2 * P.LEFT).set_light(P.Lamp(picture=fire))
    scene = P.Scene()
    scene.add(boy)
    hidden, = given(scene, boy, look=lambda light: {n.parent.type_name for n in light.gives[0].nodes} | {n.parent.group_part for n in light.gives[0].nodes})
    assert hidden == {"Unseen", N.fb.Part.Source} and fire[0].node.parent is None  # and the script has it as it was
    scene.add(fire[0])
    light, = given(scene, boy)
    assert light.gives[0].nodes == (fire[0].node,)  # of what is seen, what is there


def test_a_sky_has_ways_with_their_colours(given) -> None:
    girl = pane(.8, 2)
    scene = P.Scene()
    scene.add(girl)
    ways = lambda light: np.array([[number(light, k + j) for j in range(6)] for k in light.gives[0].at])  # noqa: E731
    lin = lambda c: ((c + .055) / 1.055) ** 2.4  # noqa: E731
    girl.set_light(P.Lamp(sky=("#ffffff", "#808080"), strength=.5))
    got = ways(given(scene, girl)[0])
    assert len(got) == ROUND + 2 and np.allclose(got[0], (0, 1, 0, .5, .5, .5)) and np.allclose(got[-1], (0, -1, 0, *[.25 * lin(128 / 255)] * 3))
    assert np.allclose(got[1:-1, 1], 0) and np.allclose(np.linalg.norm(got[1:-1, :3], axis=1), 1) and np.allclose(got[1:-1, 3:], .5 * lin(128 / 255))
    girl.set_light(P.Lamp(sky="#ffffff"))
    assert np.allclose(ways(given(scene, girl)[0])[:, 3:], [[1] * 3] * (ROUND + 1) + [[.5] * 3])
    dusk = P.Lamp(sky=[(P.UP, "#0000ff"), (P.LEFT, "#ff0000"), (P.RIGHT, "#00ff00")])
    girl.set_light(dusk)
    got = ways(given(scene, girl)[0])
    assert np.allclose(got[:3], [(0, 1, 0, 0, 0, 1), (-1, 0, 0, 1, 0, 0), (1, 0, 0, 0, 1, 0)]) and np.allclose(got[3], (0, -1, 0, .25, .25, 0), atol=1e-4)
    girl.set_light(P.Lamp(sky=[(P.UP, "#0000ff"), (P.DOWN, "#ff0000")]))
    assert len(ways(given(scene, girl)[0])) == 2  # what comes from below is said
    dusk.rotate(90 * P.DEGREES)
    girl.set_light(dusk)
    assert np.allclose(ways(given(scene, girl)[0])[:3, :3], [(-1, 0, 0), (0, -1, 0), (0, 1, 0)], atol=1e-9)


def test_a_sky_stays_where_it_is_as_a_room_turns(given) -> None:
    dusk, floor = P.Lamp(sky=[(P.UP, "#0000ff"), (P.LEFT, "#ff0000")]), pane(10, 2, color=FLOOR).move_to((0, -3, 0))
    floor.set_light(dusk, form=P.Ground(-2.6, horizon=.9))
    floor.rotate(math.pi / 2)
    scene = P.Scene()
    scene.add(floor)
    light, = given(scene, floor)
    k = of_kind(light, "sky")[0].at[0]
    assert np.allclose([number(light, k + j) for j in range(3)], (1, 0, 0), atol=1e-9)  # what is above lies to its right


def test_what_some_of_a_room_are_lit_by_beside_it_has_a_light_of_its_own(given) -> None:
    sun, dusk = P.Lamp(direction=(-.5, .6, .5)), P.Lamp(sky="#8090a0")
    wall, floor, rug, _ = a_room(sun)
    girl, man = pane(.8, 2).set_light(sun, dusk), pane(.8, 2).shift(P.RIGHT).set_light(dusk, sun)
    scene = P.Scene()
    scene.add(wall, floor, rug, girl, man)
    a, b, c = given(scene, floor, girl, man)
    assert b is c is not a and len(of_kind(b, "sky")) == 1 and not of_kind(a, "sky") and a.gives[0].stands is b.gives[0].stands and a.closed == b.closed


def test_a_lamp_that_is_a_picture_or_a_sky_is_faded_copied_and_animated(given) -> None:
    screen, day = pane(1, 1), P.Lamp(sky=("#c9d6e6", "#8f9aa6"))
    tv = P.Lamp(picture=screen, strength=2)
    boy = pane(.8, 2).shift(2 * P.LEFT).set_light(tv, day)
    both = P.VGroup(screen, tv, boy)
    other = both.copy().shift(P.UP)
    scene = P.Scene()
    scene.add(both, other)
    a, b = given(scene, boy, other[2])
    assert other[1].picture is other[0] and other[1] is not tv and a.gives[0].nodes == (screen.node,) and b.gives[0].nodes == (other[0].node,)
    assert tv.copy().picture is screen
    scene.play(tv.animate.set(strength=4, front=1), P.FadeOut(other[1]), day.animate.set(sky=("#000000", "#ffffff")), run_time=1)
    scene.play(day.animate.set(strength=0))
    scene.to_wire()
    assert tv.strength.base == 2 and day.sky[0] is not None


def test_it_stands_in_the_way_as_far_as_it_is_clear_and_shadows_are_said(given) -> None:
    sun, dark = P.Lamp(direction=(-.5, .6, .5)), P.ValueTracker(.6)
    bottle = P.VGroup(pane(.4, 1), pane(.2, .3).shift(.8 * P.UP)).move_to((0, -2, 0))
    bottle[0].set(clear=.8)
    wall, floor, rug, _ = a_room(sun, casts=bottle, shadow=dark.value)
    scene = P.Scene()
    scene.add(wall, floor, rug, bottle)
    light, = given(scene, wall)
    got = {by.nodes[0]: marks(by.stands, {dark.node: .4})[-1] for by in light.stoppers}
    assert got[bottle[0].node][[0, 3]] == pytest.approx((.4, .8)) and got[bottle[1].node][[0, 3]] == pytest.approx((.4, 0))
    bottle = pane(.4, 1).move_to((0, -2, 0))
    wall, floor, rug, _ = a_room(sun, casts=bottle, shadow=0)
    scene = P.Scene()
    scene.add(wall, floor, rug, bottle)
    assert not given(scene, wall)[0].stoppers


def test_who_was_copied_together_is_together(given) -> None:
    red, blue, boy = pane(1, 1), pane(1, 1, color=P.BLUE), pane(.8, 2).shift(2 * P.LEFT)
    tv = P.Lamp(picture=P.VGroup(red, blue), strength=2)
    boy.set_light(tv)
    both = P.VGroup(red, blue, tv, boy)
    other = both.copy().shift(5 * P.RIGHT)
    scene = P.Scene()
    scene.add(both, other)
    a, b = given(scene, boy, other[3])
    assert a.gives[0].nodes == (red.node, blue.node) and b.gives[0].nodes == (other[0].node, other[1].node)
    for first in (True, False):  # it may not be in the film
        wall, floor, rug, _ = a_room(P.Lamp(sky="#445566"))
        room = P.VGroup(wall, floor, rug, rug.copy().shift(P.LEFT))
        more = room.copy().shift(10 * P.RIGHT)
        those = (room, more, more.copy().shift(10 * P.RIGHT))[0 if first else 1:]
        scene = P.Scene()
        scene.add(*those)
        lights = given(scene, *(shape for one in those for shape in one))
        rooms = [lights[k:k + 4] for k in range(0, len(lights), 4)]
        assert all(light is four[0] for four in rooms for light in four) and len({id(four[0]) for four in rooms}) == len(those)
        assert [sum(len(by.nodes) for by in of_kind(four[0], "surface")) for four in rooms] == [4] * len(those)


def test_who_stands_on_a_ground_is_in_its_room(given) -> None:
    day = P.Lamp(sky="#445566")
    first, second = (pane(14, 3.2, color=FLOOR).move_to((0, -2.7, 0)).set_light(day, form=P.Ground(-2.6, horizon=.9, closed=c)) for c in (.1, .8))
    girl = pane(.8, 2).move_to((-2, -1.6, 0))
    girl.stand_on(second.node.lit.form.surface.ground)
    girl.set_light(day)
    scene = P.Scene()
    scene.add(first, second, girl)
    assert [light.closed for light in given(scene, first, second, girl)] == [.1, .8, .8]


def test_ways_of_a_sky_that_move_bring_none_with_them(given) -> None:
    day, girl = P.Lamp(sky=[(P.UP, "#fff"), (P.DOWN, "#f00")]), pane()
    girl.set_light(day)
    scene = P.Scene()
    scene.add(girl)
    scene.play(day.animate.set(sky=[(P.UP, "#000"), (P.DOWN, "#f00")]))
    light, = given(scene, girl)
    assert len(of_kind(light, "sky")[0].at) == 2


def test_what_a_thing_turns_into_stands_in_the_way_as_it_did(given) -> None:
    man, tree = pane(.5, 1).move_to((-2, -2.1, 0)), pane(.3, 2).move_to((-2, -1.6, 0))
    wall, floor, rug, _ = a_room(P.Lamp(sky="#445566"), casts=man)
    scene = P.Scene()
    scene.add(wall, floor, rug, man)
    scene.play(P.ReplacementTransform(man, tree))
    scene.wait()
    light, = given(scene, floor)
    assert [set(by.nodes) for by in light.stoppers] == [{man.node, tree.node}]


def test_a_frame_written_alone_names_what_the_film_does(given) -> None:
    sun, screen = P.Lamp(direction=(-.5, .6, .5)), pane(1, 1).shift(P.UP)
    girl = pane(.8, 2, color=P.BLUE).move_to((-2, -1.6, 0)).set_light(sun)
    wall, floor, rug, _ = a_room(sun, P.Lamp(picture=screen), casts=girl)
    scene = P.Scene()
    scene.add(floor)
    scene.wait(1)
    scene.play(P.FadeIn(wall), P.FadeIn(girl), P.FadeIn(screen))
    of = lambda light: ([(by.kind, by.nodes, by.at) for by in light.gives], [by.nodes for by in light.stoppers], light.closed)  # noqa: E731
    film, = given(scene, floor, look=of)
    alone, = given(scene, floor, at=0, look=of)
    assert film == alone and len(film[0]) == 3 and film[1] == [(girl.node,)]


def test_a_palette_and_a_share_take_it_as_they_take_a_lamp(given) -> None:
    girl, mouth = pane(1, 1), pane(.3, .1)
    P.VGroup(girl, mouth).set_light(P.Lamp(sky="#ffffff"), palette=P.Palette("#204060", "#406080", "#80a0c0", "#ffffff"))
    mouth.set_light(share=.4)
    scene = P.Scene()
    scene.add(girl, mouth)
    paints = []
    given(scene, girl, look=lambda _: paints.extend((n.fill_paint.node.base("fill_color"), n.fill_paint.node.base("shade"), n.fill_paint.node.base("gain")) for n in (girl.node, mouth.node)))
    (color, shade, gain), (_, _, less) = paints
    lin = lambda c: ((c + .055) / 1.055) ** 2.4  # noqa: E731
    assert np.allclose(color[:3], [v / 255 for v in (0x80, 0xa0, 0xc0)]) and lin(shade[0]) * lin(0x80 / 255) == pytest.approx(lin(0x20 / 255), rel=1e-6)
    assert less == .4 and gain in (0, 1)


@pytest.mark.parametrize("words, why", [
    (dict(picture=1), "a picture of something drawn"), (dict(picture="screen", size=(2, 1)), "not built yet"), (dict(picture="screen", color=P.RED), "the picture's colours"),
    (dict(picture="screen", reach=2), "how large it is drawn"), (dict(picture="screen", away=2), "front= says"), (dict(picture="screen", through="pane"), "casts="),
    (dict(picture="screen", direction=(0, 1, 0)), "one of the four"), (dict(sky="#fff", front=1), "stands nowhere"), (dict(sky="#fff", soft=.1), "no border"),
    (dict(sky="#fff", power=3), "strength="), (dict(sky="#fff", gap=.1), "before its wall"), (dict(at=(0, 0), gap=.1), "before its wall"), (dict(picture="screen", gap=-1), "gap|before its wall"), (dict(sky=("#fff", "#eee", "#ddd")), "a pair"), (dict(sky=[(P.ORIGIN, "#fff")]), "not \\(0, 0, 0\\)")])
def test_words_that_are_not_of_it_are_refused(words, why) -> None:
    words = {k: pane() if v in ("screen", "pane") and isinstance(v, str) else v for k, v in words.items()}
    with pytest.raises((TypeError, ValueError), match=why):
        P.Lamp(**words)


def test_a_picture_is_of_what_is_drawn_and_stands_in_one_place(given) -> None:
    ground = P.Ground(-2.6, horizon=.9)
    with pytest.raises(ValueError, match="not of a solid"):
        P.Lamp(picture=P.Sphere())
    with pytest.raises(ValueError, match="said once"):
        P.Lamp(picture=pane(), front=2, away=ground.wall(-1.1))
    in_wall, before = P.Lamp(picture=pane(), away=ground.wall(-1.1)), P.Lamp(picture=pane(), front=2)
    for wrong in (lambda: in_wall.set(front=1), lambda: in_wall.stand_on(ground), lambda: before.stand_on(ground)):
        with pytest.raises(ValueError, match="said once"):
            wrong()
    screen, girl = pane(), pane()
    girl.set_light(tv := P.Lamp(picture=screen))
    tv.stand_on(ground)
    scene = P.Scene()
    scene.add(screen, girl)
    scene.play(tv.animate.set(front=2))
    with pytest.raises(SceneInvalid, match="said once"):
        scene.to_wire()
    girl = pane().set_light(P.Lamp(picture=P.VGroup()))
    scene = P.Scene()
    scene.add(girl)
    with pytest.warns(UserWarning, match="nothing is drawn of"):
        assert given(scene, girl) == [None]


def test_what_it_was_made_as_it_stays() -> None:
    sun, day, tv = P.Lamp(direction=(0, 1, 1)), P.Lamp(sky=("#fff", "#eee")), P.Lamp(picture=pane())
    for lamp, words, why in ((sun, dict(sky="#fff"), "a sky is"), (day, dict(sky="#fff"), "in the form it was made in"), (tv, dict(sky="#fff"), "made as"), (day, dict(front=2), "nowhere"),
                             (tv, dict(reach=2), "strength=")):
        with pytest.raises(ValueError, match=why):
            lamp.set(**words)
    with pytest.raises(NotImplementedError, match="where it is made"):
        tv.picture = pane()
    with pytest.raises(ValueError, match="stand on nothing"):
        day.stand_on(P.Ground(-2, horizon=1))
    with pytest.raises(ValueError, match="lights solids"):
        day.mirror_in(pane())
    tv.gap = .2
    assert tv.gap is not None and day.gap is None and sun.gap is None
    assert day.picture is None and tv.sky is None and sun.sky is None and tv.reach is None


def test_what_gives_no_light_is_told(given) -> None:
    sun, girl = P.Lamp(direction=(-.5, .6, .5)), pane()
    girl.set_light(sun, gives=.5)
    scene = P.Scene()
    scene.add(girl)
    with pytest.warns(UserWarning, match="lit on no ground"):
        scene.to_wire()
    with pytest.raises(NotImplementedError, match="light is on shapes"):
        P.Text("a").set_light(gives=.5)
    with warnings.catch_warnings():
        warnings.simplefilter("error")
        P.Scene().to_wire()


def test_solids_are_not_lit_by_one() -> None:
    scene = P.Scene()
    scene.add(P.Sphere(), P.Lamp(sky="#fff"))
    with pytest.raises(SceneInvalid, match="a sky lights drawings alone"):
        scene.to_wire()


def test_a_copy_that_leaves_after_the_first_frame_takes_who_stands_there(given) -> None:
    ground, sky = P.Ground(-2.6, horizon=.9), P.Lamp(sky="#445566")
    floor = pane(8, 3).move_to((0, -2.7, 0)).set_light(sky, form=ground)
    girl = pane(.8, 2).move_to((-2, -1.6, 0)).stand_on(ground).set_light(sky)
    room = P.VGroup(floor, girl)
    other = room.copy()
    scene = P.Scene()
    scene.add(room, other)
    scene.play(other.animate.shift(5 * P.RIGHT))
    a, b, c, d = given(scene, floor, girl, other[0], other[1])
    assert a is b and c is d and a is not c


@pytest.mark.parametrize("reverse", [False, True])
def test_a_picture_lamp_needs_one_place_to_stand(reverse) -> None:
    ground = P.Ground(-2.6, horizon=.9)
    a, b = pane().stand_on(ground), pane().stand_on(ground.level(1))
    picture = P.VGroup(b, a) if reverse else P.VGroup(a, b)
    girl = pane().set_light(P.Lamp(picture=picture))
    scene = P.Scene()
    scene.add(picture, girl)
    with pytest.raises(SceneInvalid, match="picture=.*stand_on"):
        scene.to_wire()


def test_the_first_of_two_sky_colours_can_be_an_rgb_triple(given) -> None:
    girl = pane().set_light(P.Lamp(sky=((.2, .4, .8), "#ff9900")))
    scene = P.Scene()
    scene.add(girl)
    light, = given(scene, girl)
    sky, = of_kind(light, "sky")
    assert len(sky.at) == ROUND + 2
    assert [number(light, sky.at[0] + k) for k in range(3, 6)] == pytest.approx([((c + .055) / 1.055) ** 2.4 for c in (.2, .4, .8)])
    girl.set_light(P.Lamp(sky=[(P.UP, "#ff9900")]))
    light, = given(scene, girl)
    assert len(of_kind(light, "sky")[0].at) != ROUND + 2


def test_a_picture_on_a_wall_cannot_animate_a_second_front() -> None:
    lamp = P.Lamp(picture=pane(), away=P.Ground(-2.6, horizon=.9).wall(-1.1))
    with pytest.raises(ValueError, match="said once"):
        lamp.front.animate.set_value(1)


def test_a_room_that_is_drawn_at_a_distance_has_its_own_light(given) -> None:
    sun = P.Lamp(direction=(-.5, .6, .5))
    wall, floor, rug, ground = a_room(sun)
    girl, far = pane(.8, 2).set_light(sun), pane(.8, 2).set_light(sun)
    near, scene = P.VGroup(wall, floor, rug, girl).at_distance(10), P.Scene()
    scene.add(near, far.at_distance(14))
    a, b, c = given(scene, wall, girl, far)
    assert a is b and a is not None and c is None  # nothing goes from one layer to another, though the same sun lights both
    (one, _, _, _), (two, other, _, _) = a_room(sun, ground=ground), a_room(sun, ground=ground)
    scene = P.Scene()
    scene.add(one.at_distance(10), P.VGroup(two, other).at_distance(12))
    x, y, z = given(scene, one, two, other)
    assert [by.nodes for by in x.gives] == [(one.node,)] and y is z and {by.nodes for by in y.gives} == {(two.node,), (other.node,)}


def in_the_world() -> tuple:
    ground = P.Ground(below=1.6)
    floor, boy, tv = pane(16, 40).move_to((0, 20, 0)).lay_on(ground), pane(.5, 1.7).stand_on(ground, at=(1, 11)), pane(1, .6).stand_on(ground, at=(0, 9))
    scene = P.Scene()
    scene.add(floor, boy, tv)
    return scene, ground, floor, boy, tv


def test_wide_light_goes_through_one_picture_and_not_through_the_world(given) -> None:
    sun, day = P.Lamp(direction=(.3, .8, .4)), P.Lamp(sky="#456")
    for lit, why in ((lambda floor, boy, tv: floor.set_light(sun, day), "lies on a plane of the world, and a sky"),
                     (lambda floor, boy, tv: floor.set_light(P.Lamp(picture=tv)), "lies on a plane of the world, and what a picture"),
                     (lambda floor, boy, tv: boy.set_light(P.Lamp(picture=tv)), "at another distance"),
                     (lambda floor, boy, tv: boy.set_light(day, casts=tv), "lit by a sky or a picture alone")):
        scene, _, *them = in_the_world()
        lit(*them)
        with pytest.raises(SceneInvalid, match=why):
            scene.to_wire()
    scene, ground, _, boy, _ = in_the_world()
    boy.set_light(day, sun)
    both = P.VGroup(own := pane(.5, .5), man := pane(.5, 1.7).shift(P.RIGHT)).stand_on(ground, at=(2, 9))
    man.set_light(P.Lamp(picture=own))
    scene.add(both)
    a, b = given(scene, boy, man)
    assert of_kind(a, "sky") and of_kind(b, "picture")[0].nodes == (own.node,)


def test_a_floor_of_the_world_gives_no_light_yet_and_says_so() -> None:
    scene, _, floor, *_ = in_the_world()
    floor.set_light(P.Lamp(direction=(.3, .8, .4)), casts=None).set_light(gives=.5)
    with pytest.warns(UserWarning, match="lies in the world, and gives no light"):
        scene.to_wire()


def test_a_lamp_that_is_a_picture_stands_where_that_does() -> None:
    ground, screen = P.Ground(below=1.6), pane()
    lamp = P.Lamp(picture=screen).stand_on(ground, at=(1, 9), above=.5)
    assert screen.__dict__.get("_on_plane") is not None and lamp.__dict__.get("_on_plane") is None
    for wrong, why in ((lambda: lamp.at_distance(9), "give the drawing its distance"), (lambda: P.Lamp(sky="#fff").at_distance(9), "stands nowhere"),
                       (lambda: P.Lamp((0, 0)).stand_on(P.Ground(-2, horizon=1)), "front=ground.under"), (lambda: P.Lamp(sky="#fff").stand_on(ground), "stand on nothing")):
        with pytest.raises(ValueError, match=why):
            wrong()


def test_what_changes_as_one_shape_is_lit_by_its_room_and_lights_it(given, monkeypatch) -> None:
    from palladion.timeline import as_one_picture

    sun = P.Lamp(direction=(-.5, .6, .5))
    wall, floor, rug, ground = a_room(sun)
    other = pane(2, .5, color=RUG).move_to((2, -2.4, 0)).set_light(sun, form=ground)
    vase, bowl = pane(.6, 1.6, color=P.BLUE).move_to((-2, -2, 0)).set_light(sun), pane(1.2, .6, color=P.BLUE).move_to((-1, -2.2, 0)).set_light(sun)
    scene, copies, copied = P.Scene(), [], as_one_picture.light_on_copies

    def also(them, originals) -> None:
        originals = list(originals)
        copied(them, originals)
        copies.extend(them[id(a)] for a in originals if a.__dict__.get("lit") is not None)

    monkeypatch.setattr(as_one_picture, "light_on_copies", also)
    scene.add(wall, floor, rug, vase)
    scene.play(P.Transform(rug, other, as_one=True), P.Transform(vase, bowl, as_one=True))
    settle, seen = module.settle, []
    monkeypatch.setattr(module, "settle", lambda *a: (settle(*a), seen.extend((n.fill_paint.node.wide, n) for n in copies), None)[-1])
    scene.to_wire()
    light, = {id(wide): wide for wide, _ in seen}.values()  # one room, and none is without its light
    floors = next(by for by in light.gives if floor.node in by.nodes).nodes
    drawn = [n for n in copies if n.lit.form is not None and n in floors]
    assert len(copies) == 6 and rug.node in floors and len(drawn) == 1  # what lands on the floor gives by itself, and the picture that is bent by whom it is drawn under


@pytest.fixture
def stages(monkeypatch):
    """What changes as one shape draws meanwhile and after, of what is lit: each copy with whether it is in a picture alone, and its light, as the package is written."""
    from palladion.light.given import _is_source
    from palladion.timeline import as_one_picture

    copies, copied, settle = [], as_one_picture.light_on_copies, module.settle

    def also(them, originals) -> None:
        originals = list(originals)
        copied(them, originals)
        copies.extend(them[id(a)] for a in originals if a.__dict__.get("lit") is not None)

    def of(scene, look=lambda n, light: (n, light)) -> list:
        seen = []
        monkeypatch.setattr(module, "settle", lambda *a: (settle(*a), seen.extend((_is_source(n), *look(n, n.fill_paint.node.wide)) for n in copies), None)[-1])
        scene.to_wire()
        return seen

    monkeypatch.setattr(as_one_picture, "light_on_copies", also)
    return of


def test_parts_that_change_as_one_shape_give_their_own_shares(stages) -> None:
    sun = P.Lamp(direction=(-.5, .6, .5))
    wall, floor, _, ground = a_room(sun)
    parts = [pane(1, .5, color=RUG).move_to((x, -2.4, 0)).set_light(sun, form=ground, gives=gives) for x, gives in ((0, .7), (1, 0))]
    line = pane(.2, .2, color="#ffffff").move_to((.5, -2.4, 0))  # first in the order, and no surface
    mat = pane(2, .5, color=RUG).move_to((3, -2.6, 0)).set_light(sun, form=ground, gives=.2)
    scene = P.Scene()
    scene.add(wall, floor, rug := P.VGroup(line, *parts))
    scene.play(P.Transform(rug, mat, as_one=True))
    seen = stages(scene)
    light, = {id(light): light for *_, light in seen}.values()
    by = next(by for by in light.gives if floor.node in by.nodes)
    much = {id(n): number(light, k) for n, k in (*zip(by.nodes, by.at), *zip(by.within, by.within_at))}
    assert sorted(much[id(n)] for inside, n, _ in seen if inside) == [0, .2, .7] and {id(n) for n in by.within} == {id(n) for inside, n, _ in seen if inside}
    painted = [n for n in by.nodes if n.fill_paint is not None and n.fill_paint.node.KIND == N.SoftPicture.KIND]
    assert len(painted) == 2 and all(much[id(n)] == 0 for n in painted)  # one of what goes and one of what comes
    assert [much[id(n)] for inside, n, _ in seen if not inside] == [.2]


def test_what_becomes_the_first_surface_on_its_ground_has_a_room(stages) -> None:
    ground, sun, day = P.Ground(-2.6, horizon=.9), P.Lamp(direction=(-.5, .6, .5)), P.Lamp(sky="#8090ff")
    blot = pane(2, 1, color=P.BLUE).move_to((0, 1, 0))
    rug = pane(6, 1, color=RUG).move_to((0, -2.6, 0)).set_light(sun, day, form=ground)
    girl = pane(.5, 1.6, color=P.GREEN).move_to((0, -1.4, 0)).set_light(sun)
    scene = P.Scene()
    scene.add(blot, girl)
    scene.play(P.Transform(blot, rug, as_one=True))
    seen = stages(scene)
    assert sorted(inside for inside, *_ in seen) == [False, True] and seen[0][2] is seen[1][2] is not None
    light = seen[0][2]
    assert len(of_kind(light, "sky")) == 1 and girl.node.lit is not None
    by, = of_kind(light, "surface")
    landed = next(n for inside, n, _ in seen if not inside)
    assert landed in by.nodes and by.within == tuple(n for inside, n, _ in seen if inside)


def test_light_of_what_changes_as_one_shape_stays_in_its_layer(stages) -> None:
    from palladion.light import depth

    sun = P.Lamp(direction=(-.5, .6, .5))
    wall, floor, rug, ground = a_room(sun)
    near, far = P.VGroup(wall, floor, rug).at_distance(8), pane(3, .6, color=RUG).move_to((1, -2.6, 0))
    mat = far.copy().set_light(sun, form=ground)
    other = P.VGroup(far).at_distance(14)
    scene = P.Scene()
    scene.add(other, near)
    scene.play(P.Transform(far, mat, as_one=True))
    seen = stages(scene, lambda n, light: (n, light, depth._layer(n), light and {id(depth._layer(m)) for by in light.gives for m in by.nodes}))
    assert seen
    for _, _, light, layer, its in seen:
        assert light is None or its == {id(layer)}


def test_a_figure_that_goes_from_pose_to_pose_has_the_light_of_its_room_in_every_part(given, monkeypatch) -> None:
    from palladion.morph.as_one import stage
    from palladion.timeline import as_one_picture

    sun = P.Lamp(direction=(-.5, .6, .5))
    wall, floor, rug, ground = a_room(sun)

    def man(raised: float, x: float):
        arm = pane(.2, 1, color=P.BLUE).move_to((.5, -.4, 0)).rotate(raised, about_point=(.5, .1, 0))
        return P.VGroup(pane(.25, 1, color=P.GRAY).move_to((-.2, -1.6, 0)), pane(.25, 1, color=P.GRAY).move_to((.2, -1.6, 0)), pane(.9, 1.4, color=P.RED).move_to((0, -.5, 0)),
                        P.Circle(.35, color=P.YELLOW, fill_opacity=1, stroke_width=0).move_to((0, .5, 0)), arm).shift((x, 0, 0)).set_light(sun).stand_on(ground)

    a, b = man(.2, -2), man(2.2, -1)
    scene, copies, copied, ways, between = P.Scene(), [], as_one_picture.light_on_copies, [], stage.between

    def also(them, originals) -> None:
        originals = list(originals)
        copied(them, originals)
        copies.extend(them[id(n)] for n in originals if n.__dict__.get("lit") is not None)

    monkeypatch.setattr(as_one_picture, "light_on_copies", also)
    monkeypatch.setattr(stage, "between", lambda *a: ways.append(between(*a)) or ways[-1])
    scene.add(wall, floor, rug, a)
    scene.play(P.Transform(a, b, as_one=True))
    settle, seen = module.settle, []
    monkeypatch.setattr(module, "settle", lambda *a: (settle(*a), seen.extend((n.fill_paint and n.fill_paint.node.wide, n) for n in copies), None)[-1])
    scene.to_wire()
    assert isinstance(ways[0], stage.Figure) and len(ways[0].got.pairs) == 5
    there = [wide for wide, n in seen if wide is not None]
    assert len({id(wide) for wide in there}) == 1 and len(there) >= 15  # five parts of either pose, and what it lands as
    turns = [source.base("angle") for (of, *_), source in ways[0].sources.items() if of == 0]
    assert sum(module.is_expr(v) for v in turns) >= 1
