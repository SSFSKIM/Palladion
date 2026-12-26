"""Light and shadow over the floors and walls of a drawing: where they come to, against rays traced here."""

import math
from types import SimpleNamespace

import numpy as np
import pytest

import palladion as P
from palladion import light as module
from palladion.core.scene import SceneInvalid
from palladion.light import ground as space
from palladion.mobject.values import fold, is_expr
from palladion.rig.reads import as_it_begins

FLOOR, WALL = "#7a4a2a", "#8a7a6a"


@pytest.fixture
def made(monkeypatch):
    """The paint of each of some shapes as the package is written."""
    settle = module.settle

    def of(scene, *shapes) -> list:
        seen = []

        def also(*a) -> None:
            settle(*a)
            for paint in (h.node.fill_paint.node for h in shapes):  # before the scene is put back as the script left it
                seen.append(SimpleNamespace(form=paint.form, casters=paint.casters, shadow=paint.shadow, stands=paint.stands))

        monkeypatch.setattr(module, "settle", also)
        scene.to_wire()
        return seen
    return of


def pane(w: float = 2, h: float = 1, **kw) -> P.Rectangle:
    return P.Rectangle(width=w, height=h, fill_opacity=1, stroke_width=0, **kw)


def marks(form) -> np.ndarray:
    return np.array([as_it_begins(v) for v in form.components]).reshape(-1, 4)


def lies(form, x: float, y: float) -> np.ndarray:
    """What of a plane is drawn at a place, by the ray from the eye."""
    (*n, r), (ex, ey, k, _) = marks(form)
    at, way = np.array([x, y, 0.0]), np.array([-k * (x - ex), -k * (y - ey), 1.0])
    return at - way * (n @ at + r) / (n @ way)


def read(by, p: np.ndarray, lamp) -> tuple:
    """Where the picture of what stands in a sheet is read from a place, and how far the light came from there."""
    (*n, r), *rows, _ = marks(by.stands)
    v = np.array(lamp[:3], float) if lamp[3] == 0 else np.array(lamp[:3]) - p
    t = -(n @ p + r) / (n @ v)
    q = np.array(rows) @ [*(p + t * v), 1]
    return q[:2] / q[2], t * np.linalg.norm(v), t


def room(lamp, **said) -> tuple:
    floor, wall = pane(14, 3.2, color=FLOOR).move_to((0, -2.7, 0)), pane(14, 5.1, color=WALL).move_to((0, 1.45, 0))
    ground = P.Ground(-2.6, horizon=.9)
    P.VGroup(wall, floor).set_light(lamp, form={FLOOR: ground, WALL: ground.wall(-1.1)}, **said)
    return floor, wall, ground


def test_a_floor_and_a_wall_meet_where_they_are_drawn(made) -> None:
    lamp = P.Lamp(direction=(-.5, .6, .5))
    floor, wall, ground = room(lamp)
    scene = P.Scene()
    scene.add(floor, wall)
    a, b = made(scene, floor, wall)
    for x in (-6, 0, 2.5):
        on_floor, on_wall = (lies(q.form, *(np.array([x, -1.1]) - h.node.lit.place[4:])) + (*h.node.lit.place[4:], 0) for q, h in ((a, floor), (b, wall)))
        assert np.allclose(on_floor, on_wall, atol=1e-6) and np.allclose(on_floor, ground.drawn(x, -1.1)) and on_floor[1] == pytest.approx(-2.6)
    assert ground.drawn(3, -2.6) == pytest.approx((3, -2.6, 0)) and ground.drawn(3, -3.5)[2] > 0
    assert ground.level(1.1).drawn(0, -1.5)[1] == pytest.approx(-1.5)
    town = P.Ground(-2, tilt=30 * P.DEGREES)
    assert town.drawn(1, 0) == pytest.approx((1, 0, -2 / math.tan(math.radians(30)))) and town.wall(-1).drawn(1, .5)[2] > town.drawn(1, .5)[2]


def test_a_window_lies_on_the_wall_as_it_is_drawn_and_goes_over_the_floor(made) -> None:
    panes = pane(1.5, 3).shift(.2 * P.UP + P.RIGHT)
    for lamp, at in ((P.Lamp(direction=(-.5, .6, .5), through=panes.copy()), None), (P.Lamp((-3, 3), front=2, through=panes.copy()), (-3, 3, 2, 1))):
        at = at or (*(np.array((-.5, .6, .5)) / np.linalg.norm((-.5, .6, .5))), 0)
        floor, wall, ground = room(lamp)
        man = pane(.8, 3, color=P.BLUE).move_to((-1, -1.1, 0)).set_light(lamp)
        scene = P.Scene()
        scene.add(wall, floor, man)
        a, b, c = made(scene, floor, wall, man)
        by, = {id(c): c for p in (a, b, c) for c in p.casters}.values()  # one for all of them
        assert by.inverse and by.height > 0 and len(by.softer) >= 1
        on = ground.wall(-1.1)
        for q in ((1, 1.2), (.4, -.9), (3, 2)):
            seen, way, t = read(by, np.array(on.drawn(*q)), at)
            assert np.allclose(seen, q, atol=1e-6) and t > 0
        low = np.array(ground.drawn(1.2, -1.6))  # a place of the floor sees the wall, or what it goes on as, by the lamp's ray
        n, r = on.plane.n, on.plane.r
        v = np.array(at[:3]) if at[3] == 0 else np.array(at[:3]) - low
        hit = low - v * (n @ low + r) / (n @ v)
        assert np.allclose(read(by, low, at)[0], on.ground.eye.rows[:2] @ [*hit, 1] / (on.ground.eye.rows[2] @ [*hit, 1]), atol=1e-6)
        assert read(by, np.array((-1.0, 0, .3)), at)[2] > 0  # he is behind the window too


def test_a_shadow_begins_at_both_feet_and_goes_up_the_wall(made) -> None:
    lamp = P.Lamp(direction=(-.5, .6, .8))
    left, right = pane(.2, 1.5).move_to((-.3, -1.6, 0)), pane(.2, 1.6).move_to((.3, -1.75, 0))
    girl = P.VGroup(left, right, P.Circle(.6, fill_opacity=1).move_to((0, -.4, 0)))
    floor, wall, ground = room(lamp, casts=girl)
    scene = P.Scene()
    scene.add(wall, floor, girl)
    a, b = made(scene, floor, wall)
    by, = (c for c in a.casters if c.picture is not None)
    assert by.shadow and by.lamp is lamp._lamp and by.node.type_name == "Outline" and len(by.softer) == 6 and by.picture.tinted
    assert [c.stands is by.stands for c in b.casters if c.picture is not None] == [True]
    limbs = [c for c in a.casters if c.picture is None]
    assert limbs and all(c.stands is not None and not c.lies for c in limbs) and a.shadow[0] == 0
    at = (*(np.array((-.5, .6, .8)) / np.linalg.norm((-.5, .6, .8))), 0)
    for foot in ((-.4, -2.35), (.2, -2.55)):  # where a ruler under them touches
        seen, way, _ = read(by, np.array(ground.drawn(*foot)), at)
        assert np.allclose(seen, foot, atol=.03) and way < .05
    head = np.array(module.ground.Plane(marks(by.stands)[0][:3], marks(by.stands)[0][3]).drawn(ground.eye, 0, .1))
    on = ground.wall(-1.1).plane
    hit = head - np.array(at[:3]) * (on.n @ head + on.r) / (on.n @ at[:3])
    if hit[1] > -2.6:
        assert np.allclose(read(by, hit, at)[0], (0, .1), atol=1e-6)


def test_a_thing_stands_on_what_is_drawn_under_it(made) -> None:
    lamp = P.Lamp(direction=(-.5, 1, .8))
    ground = P.Ground(-3, horizon=1.5)
    table, floor, bottle = pane(4, 1, color=WALL).move_to((0, -1.2, 0)), pane(14, 4.4, color=FLOOR).move_to((0, -1.8, 0)), pane(.4, 1.2, color=P.GREEN).move_to((0, -.6, 0))
    P.VGroup(floor, table).set_light(lamp, form={FLOOR: ground, WALL: ground.level(1.2)}, casts=P.Glass(bottle, .7))
    bottle.set_light(lamp)
    scene = P.Scene()
    scene.add(floor, table, bottle)
    a, b, c = made(scene, floor, table, bottle)
    (by,), (again,) = a.casters, b.casters
    assert by is again and not by.picture.tinted and not by.shadow and marks(by.stands)[-1][3] == .7
    z = ground.level(1.2).drawn(0, -1.2)[2]
    assert -marks(by.stands)[0] @ (0, 0, 0, 1) == pytest.approx(z) and marks(c.stands)[0][3] == pytest.approx(-z) and z < 0


def test_a_lamp_hangs_over_a_place_and_a_window_stands_in_the_wall(made) -> None:
    ground = P.Ground(-2.6, horizon=.9)
    bulb, foot = P.Dot((2, 1.5, 0)), P.Dot((2, -1.6, 0))
    lamp = P.Lamp(bulb, front=ground.under(foot), reach=3)
    window = pane(1, 1).move_to((-1, 1, 0))
    noon = P.Lamp(direction=(.2, .6, -.8), through=window, away=ground.wall(-1.1))
    floor = pane(14, 3.2, color=FLOOR).move_to((0, -2.7, 0))
    floor.set_light(lamp, noon, form=ground)
    scene = P.Scene()
    scene.add(floor, bulb, foot)
    seen = []
    a, = made(scene, floor)
    x, _, z = ground.drawn(2, -1.6)
    p = ground.eye.at(2, 1.5, z)
    assert p[0] == pytest.approx(x)
    by, = a.casters
    assert by.height == 0 and by.lamp is noon._lamp and not seen
    at = (*(np.array((.2, .6, -.8)) / np.linalg.norm((.2, .6, -.8))), 0)
    hole = np.array(ground.wall(-1.1).drawn(-1, 1))
    hit = hole - np.array(at[:3]) * (hole[1] + 2.6) / at[1]
    assert np.allclose(read(by, hit, at)[0], (-1, 1), atol=1e-6)


def test_what_cannot_be_is_said() -> None:
    for wrong, match in ((lambda: P.Ground(-2), "say one of the two"), (lambda: P.Ground(-2, horizon=-3), "looks from above"), (lambda: P.Ground(-2, horizon=1, eye=0), "before the picture"),
                         (lambda: P.Ground(-2, tilt=2), "up to 90"), (lambda: P.Ground(-2, horizon=1).wall(1.5), "below the horizon"), (lambda: P.Ground(-2, horizon=1).level(3), "from its edge")):
        with pytest.raises(ValueError, match=match):
            wrong()
    with pytest.raises(NotImplementedError, match="doesn't change yet"):
        P.Ground(P.ValueTracker(1).value, horizon=2)
    with pytest.raises(NotImplementedError, match="on a ground alone"):
        pane().set_light(P.Lamp((0, 0)), casts=P.Glass(pane()))
    assert space.Thing(None, np.array([(0, 0), (1, .2), (.5, 3)])).rests().tolist() == [[0, 0], [1, .2]]


def test_the_sun_goes_round_and_not_through_the_middle() -> None:
    sun = P.Lamp(direction=(.5, .5, -1))
    sun.direction.set_value((-.5, .5, -1))  # past behind us, the short way
    turn, high = (float(v) for v in sun.direction.node.base("value"))
    assert abs(turn) > math.pi and high == pytest.approx(math.asin(.5 / math.sqrt(1.5)))
    assert [as_it_begins(v) for v in sun._lamp.base("translation")] == pytest.approx(np.array((-.5, .5, -1)) / math.sqrt(1.5))
    with pytest.raises(AttributeError, match="has no direction"):
        P.Lamp((0, 0)).direction
    with pytest.raises(AttributeError, match="follows values already"):
        P.Lamp(direction=(P.ValueTracker(1).value, 0, 1)).direction


def test_a_shadow_goes_with_the_feet_of_who_walks_past(made) -> None:
    lamp = P.Lamp(direction=(-.5, .6, .8))
    left, right = pane(.2, 1.5).move_to((-.3, -1.6, 0)), pane(.2, 1.6).move_to((.3, -1.75, 0))
    girl = P.VGroup(left, right)
    floor, wall, ground = room(lamp, casts=girl)
    scene = P.Scene()
    scene.add(wall, floor, girl)
    scene.play(girl.animate.shift(2 * P.RIGHT))
    a, = made(scene, floor)
    by, = (c for c in a.casters if c.picture is not None)
    n, r = by.stands.components[:3], by.stands.components[3]
    assert is_expr(fold(r)) and np.linalg.norm([as_it_begins(v) for v in n]) == pytest.approx(1)  # by the places of both
    still = P.VGroup(left.copy())
    floor, wall, ground = room(lamp, casts=still)
    scene = P.Scene()
    scene.add(wall, floor, still)
    a, = made(scene, floor)
    by, = (c for c in a.casters if c.picture is not None)
    assert [fold(v) for v in by.stands.components[:3]] == [0, 0, 1] and not is_expr(fold(by.stands.components[3]))


def test_a_painters_ground_and_a_distance_do_not_go_together_yet() -> None:
    girl = pane(1, 2).move_to((0, -1.6, 0))
    floor, wall, ground = room(P.Lamp(direction=(-.5, .6, .8)), casts=girl)
    scene = P.Scene()
    scene.add(wall, floor, girl.at_distance(12))
    with pytest.raises(SceneInvalid, match="light doesn't go between the two yet"):
        scene.to_wire()
