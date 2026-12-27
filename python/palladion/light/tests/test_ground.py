"""Light and shadow over the floors and walls of a drawing: where they come to, against rays traced here."""

import math
from fractions import Fraction
from types import SimpleNamespace

import numpy as np
import pytest

import palladion as P
from palladion import light as module
from palladion.core.scene import SceneInvalid
from palladion.expr import Expr
from palladion.light import ground as space
from palladion.mobject.embed import _card_above
from palladion.mobject.frame import linear_of
from palladion.mobject.values import fold, is_expr
from palladion.rig.reads import _reader, as_it_begins

FLOOR, WALL = "#7a4a2a", "#8a7a6a"


@pytest.fixture
def made(monkeypatch):
    """The paint of each of some shapes as the package is written."""
    settle = module.settle

    def of(scene, *shapes, at=None, look=lambda: None) -> list:
        seen = []

        def also(*a) -> None:
            settle(*a)
            for paint in (h.node.fill_paint.node for h in shapes):  # before the scene is put back as the script left it
                seen.append(SimpleNamespace(form=paint.form, casters=paint.casters, shadow=paint.shadow, stands=paint.stands))
            look()

        monkeypatch.setattr(module, "settle", also)
        scene.to_wire(at=at)
        monkeypatch.setattr(module, "settle", settle)
        return seen
    return of


def seen_from(paint, by, shape, lamp, x: float, y: float, at: dict = {}) -> np.ndarray:  # noqa: B006
    """What drawn place of the scene has its shadow where the scene shows (x, y) of a floor: from the eye to the floor, on to a far lamp, and what of the
    sheet is met on the way is drawn where?"""
    m = scene_of(shape.node, at)
    size = abs(np.linalg.det(m[:2, :2])) ** .5
    own = np.linalg.solve(m, (x, y, 1))
    p = lies(paint.form, own[0], own[1], at)
    way = np.array([*np.linalg.solve(m[:2, :2], lamp[:2]), lamp[2] / size])
    q, _, t = read(by, p, (*way, 0), at)
    return (m @ [*q, 1])[:2] if t > -.05 else np.full(2, np.nan)  # where it stands


def pane(w: float = 2, h: float = 1, **kw) -> P.Rectangle:
    return P.Rectangle(width=w, height=h, fill_opacity=1, stroke_width=0, **kw)


def scene_of(node, at: dict = {}) -> np.ndarray:  # noqa: B006
    """What takes a node's own places (x, y, 1) to the scene's, or to those of its card in the world, with other numbers `at` for some values."""
    m = np.eye(3)
    while node is not None and node.type_name not in ("Scene", "InWorld"):
        L, t = linear_of(node), node.base("translation")
        m = np.array([[*(value(v, at) for v in (L[0, 0], L[0, 1], t[0]))], [*(value(v, at) for v in (L[1, 0], L[1, 1], t[1]))], [0, 0, 1]]) @ m
        node = node.parent
    return m


def value(v, at: dict = {}) -> float:  # noqa: B006
    """What something is with other numbers `at` for some values, by their nodes, and else as the film begins; places in the scene are worked out here."""
    if not isinstance(v, Expr):
        return float(v)

    class Here(_reader()):
        def _read(self, target, frame):
            if target.channel == "property" and target.node in at and target.component == 0:
                return np.float64(at[target.node])
            if target.channel in ("world", "points_box", "anchor_box"):
                assert target.frame is _card_above(target.node)  # the engine takes what is on two sheets each by its own
            if target.channel == "world":
                return np.float64(scene_of(target.node, at)[{0: (0, 0), 1: (1, 0), 4: (0, 1), 5: (1, 1), 12: (0, 2), 13: (1, 2)}[target.component]])
            if target.channel in ("points_box", "anchor_box"):
                p = np.array(target.node.points, float).reshape(-1, 2)
                p = np.column_stack([p, np.ones(len(p))]) @ scene_of(target.node, at).T
                return np.float64((p.min(0) if target.component < 3 else p.max(0))[target.component % 3])
            return super()._read(target, frame)

    return float(Here("a place", None).value(v, None))


def marks(form, at: dict = {}) -> np.ndarray:  # noqa: B006
    return np.array([value(v, at) for v in form.components]).reshape(-1, 4)


def lies(form, x: float, y: float, at: dict = {}) -> np.ndarray:  # noqa: B006
    """What of a plane is drawn at a place, by the ray from the eye."""
    (*n, r), (ex, ey, k, _) = marks(form, at)
    here, way = np.array([x, y, 0.0]), np.array([-k * (x - ex), -k * (y - ey), 1.0])
    return here - way * (n @ here + r) / (n @ way)


def read(by, p: np.ndarray, lamp, at: dict = {}) -> tuple:  # noqa: B006
    """Where the picture of what stands in a sheet is read from a place, and how far the light came from there."""
    (*n, r), *rows, _ = marks(by.stands, at)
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
        (low,), (high,), (his,) = a.casters, b.casters, c.casters
        assert low.picture is high.picture is his.picture and low.inverse and low.height > 0 and len(low.softer) >= 1
        on = ground.wall(-1.1)
        put = lambda shape, p: np.array(p) - (*shape.node.lit.place[4:], 0)  # noqa: E731
        lit = lambda shape: at if at[3] == 0 else (*put(shape, at[:3]), 1)  # noqa: E731
        for q in ((1, 1.2), (.4, -.9), (3, 2)):
            seen, way, t = read(high, put(wall, on.drawn(*q)), lit(wall))
            assert np.allclose(seen + wall.node.lit.place[4:], q, atol=1e-6) and t > 0
        p = np.array(ground.drawn(1.2, -1.6))  # a place of the floor sees the wall, or what it goes on as, by the lamp's ray
        n, r = on.plane.n, on.plane.r
        v = np.array(at[:3]) if at[3] == 0 else np.array(at[:3]) - p
        hit = p - v * (n @ p + r) / (n @ v)
        assert np.allclose(read(low, put(floor, p), lit(floor))[0] + floor.node.lit.place[4:], ground.eye.rows[:2] @ [*hit, 1] / (ground.eye.rows[2] @ [*hit, 1]), atol=1e-6)
        assert read(his, put(wall, (-1.0, 0, .3)), lit(wall))[2] > 0 and his.stands in (low.stands, high.stands)  # he is behind the window too, and the room keeps where that is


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
    on_wall, = (c for c in b.casters if c.picture is not None)
    assert on_wall.picture is by.picture and on_wall.softer == by.softer and on_wall.stands is not by.stands  # one drawing of her, seen from each
    limbs = [c for c in a.casters if c.picture is None]
    assert limbs and all(c.stands is not None and not c.lies for c in limbs) and a.shadow[0] == 0
    at = np.array((-.5, .6, .8)) / np.linalg.norm((-.5, .6, .8))
    for x, y in ((-.4, -2.35), (.2, -2.55)):  # where a ruler under them touches
        assert np.allclose(seen_from(a, by, floor, at, x, y), (x, y), atol=.03)
    assert np.allclose(seen_from(b, on_wall, wall, at, *shadow_of(ground.wall(-1.1), ground, ((-.4, -2.35), (.2, -2.55)), at, (0, .1))), (0, .1), atol=.03)


def shadow_of(on, ground, feet, lamp, place) -> tuple:
    """Where the shadow is drawn on a surface of a place of what stands upright by two feet on a ground, by rays."""
    (x0, _, z0), (x1, _, z1) = (ground.drawn(*p) for p in feet)
    n = np.cross((x1 - x0, 0, z1 - z0), (0, 1, 0))
    n = n / np.linalg.norm(n) * math.copysign(1, n[2])
    eye = np.array([ground.eye.x, ground.eye.y, 1 / ground.eye.k])
    way = np.array([*place, 0]) - eye
    at = eye + way * (n @ (np.array([x0, ground.space().foot[1], z0]) - eye)) / (n @ way)
    p = at - np.array(lamp) * (on.plane.n @ at + on.plane.r) / (on.plane.n @ lamp)
    return tuple(eye[:2] + (p - eye)[:2] * eye[2] / (eye[2] - p[2]))


def test_a_thing_stands_on_what_is_drawn_under_it(made) -> None:
    lamp = P.Lamp(direction=(-.5, 1, .8))
    ground = P.Ground(-3, horizon=1.5)
    table, floor, bottle = pane(4, 1, color=WALL).move_to((0, -1.2, 0)), pane(14, 4.4, color=FLOOR).move_to((0, -1.8, 0)), pane(.4, 1.2, color=P.GREEN).move_to((0, -.6, 0))
    P.VGroup(floor, table).set_light(lamp, form={FLOOR: ground, WALL: ground.level(1.2)}, casts=bottle.set(clear=.7))
    bottle.set_light(lamp)
    scene = P.Scene()
    scene.add(floor, table, bottle)
    a, b, c = made(scene, floor, table, bottle)
    (by,), (again,) = a.casters, b.casters
    assert by.picture is again.picture and not by.picture.tinted and not by.shadow and marks(by.stands)[-1][3] == marks(again.stands)[-1][3] == .7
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
    a, = made(scene, floor)
    by, = a.casters
    assert by.height == 0 and by.lamp is noon._lamp
    at = np.array((.2, .6, -.8)) / np.linalg.norm((.2, .6, -.8))
    hole = np.array(ground.wall(-1.1).drawn(-1, 1))
    hit = hole - at * (hole[1] + 2.6) / at[1]
    eye = np.array([0, .9, 10])
    assert np.allclose(seen_from(a, by, floor, at, *(eye[:2] + (hit - eye)[:2] * 10 / (10 - hit[2]))), (-1, 1), atol=1e-6)


def test_what_cannot_be_is_said() -> None:
    with pytest.raises(NotImplementedError, match="light doesn't fall on it yet"):
        pane().set_light(P.Lamp((0, 0)), form=P.Ground(below=1.6))
    with pytest.raises(NotImplementedError, match="light doesn't fall on it yet"):
        P.Lamp((0, 0), through=pane(), away=P.Ground(below=1.6))
    with pytest.raises(TypeError, match="is a number"):
        P.Lamp((0, 0), through=pane(), away=P.Flat(1))
    with pytest.raises(TypeError, match="or a wall of it"):
        pane().set_light(P.Lamp((0, 0)), form="ground")
    for wrong, error, match in ((1.2, ValueError, "from 0"), (-1, ValueError, "from 0"), ("clear", (TypeError, ValueError), "")):
        with pytest.raises(error, match=match):
            pane().set(clear=wrong)
    with pytest.raises(NotImplementedError, match="and animate that"):
        pane().animate.set(clear=.5)
    assert space.rests(np.array([(0, 0), (1, .2), (.5, 3)])).tolist() == [[0, 0], [1, .2]]


def test_a_light_that_wanders_is_hung_by_where_it_came_from_and_a_lamp_that_shines_to_all_sides_has_no_direction() -> None:
    sun = P.Lamp(direction=(.5, .5, -1))
    sun.direction.set_value((-.5, .5, -1))
    sun.begins()
    assert [as_it_begins(v) for v in sun._lamp.base("translation")] == pytest.approx(np.array((-.5, .5, -1)) / math.sqrt(1.5))
    with pytest.raises(AttributeError, match="has no direction"):
        P.Lamp((0, 0)).direction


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
    assert is_expr(fold(by.stands.components[3])) and np.linalg.norm(marks(by.stands)[0][:3]) == pytest.approx(1)  # by the places of both
    still = P.VGroup(left.copy())
    floor, wall, ground = room(lamp, casts=still)
    scene = P.Scene()
    scene.add(wall, floor, still)
    a, = made(scene, floor)
    by, = (c for c in a.casters if c.picture is not None)
    assert [fold(v) for v in by.stands.components[:3]] == pytest.approx([0, 0, 1]) and not is_expr(fold(by.stands.components[3]))


def test_a_painters_ground_and_a_distance_do_not_go_together_yet() -> None:
    girl = pane(1, 2).move_to((0, -1.6, 0))
    floor, wall, ground = room(P.Lamp(direction=(-.5, .6, .8)), casts=girl)
    scene = P.Scene()
    scene.add(wall, floor, girl.at_distance(12))
    with pytest.raises(SceneInvalid, match="light doesn't go between the two yet"):
        scene.to_wire()


def upright(lamp, *others) -> tuple:
    """A room with somebody in it whose feet are drawn at two depths."""
    left, right = pane(.2, 1.5).move_to((-.3, -1.6, 0)), pane(.2, 1.6).move_to((.3, -1.75, 0))
    girl = P.VGroup(left, right, pane(.8, 1.4).move_to((0, -.4, 0)))
    floor, wall, ground = room(lamp, casts=[girl, *others])
    girl.set_light(lamp)
    return floor, wall, ground, girl


FEET, SUN = ((-.4, -2.35), (.2, -2.55)), (-.5, .6, .8)
AT = np.array(SUN) / np.linalg.norm(SUN)


def picture(paint):
    return next(c for c in paint.casters if c.picture is not None)


def test_a_room_keeps_its_shadows_where_it_goes(made) -> None:
    lamp, t = P.Lamp(direction=SUN), P.ValueTracker(0)
    floor, wall, ground, girl = upright(lamp)
    scene = P.Scene()
    scene.add(P.Layer(wall, floor, girl).scale(1 + t.value, about_point=(0, 0, 0)).shift(2 * t.value * P.RIGHT))
    a, b, c = made(scene, floor, wall, girl[2])
    head = (0, .1)
    x, y = shadow_of(ground, ground, FEET, AT, head)
    u, v = shadow_of(ground.wall(-1.1), ground, FEET, AT, head)
    for k in (0, .5):
        to = lambda p: np.array(p) * (1 + k) + (2 * k, 0)  # noqa: E731, B023
        at = {t.node: k}
        assert np.allclose(seen_from(a, picture(a), floor, AT, *to((x, y)), at), to(head), atol=.03)  # she is turned a little less than her feet are
        assert np.allclose(seen_from(b, picture(b), wall, AT, *to((u, v)), at), to(head), atol=.03)
        (*n, r), eye = marks(c.stands, at)
        z = np.mean([ground.drawn(*p)[2] for p in FEET])  # where she herself is lit, in the floor's own coordinates, or the wall's
        assert n == [0, 0, 1] and r == pytest.approx(-z) and eye[2] == pytest.approx(.1)


def test_a_copy_of_a_room_has_its_own(made) -> None:
    lamp = P.Lamp(direction=SUN)
    floor, wall, ground, girl = upright(lamp)
    twin = P.VGroup(wall, floor, girl).copy().scale(.5, about_point=(0, 0, 0)).shift(5 * P.RIGHT)
    scene = P.Scene()
    scene.add(wall, floor, girl, twin)
    a, b = made(scene, floor, twin[1])
    head = (0, .1)
    x, y = shadow_of(ground, ground, FEET, AT, head)
    first = seen_from(a, picture(a), floor, AT, x, y)
    assert np.allclose(first, head, atol=.03)
    assert np.allclose(seen_from(b, picture(b), twin[1], AT, x / 2 + 5, y / 2), first / 2 + (5, 0), atol=1e-6)
    ids = lambda node: {id(n) for m in node.get_family() if m.node is not None for n in (m.node, *m.node.children)}  # noqa: E731
    assert {id(c.node) for c in b.casters if c.picture is None} <= ids(twin[2]) and not {id(c.node) for c in a.casters} & ids(twin[2])


def test_who_goes_up_the_picture_takes_along_where_she_stands(made) -> None:
    lamp, t = P.Lamp(direction=SUN), P.ValueTracker(0)
    floor, wall, ground, girl = upright(lamp)
    shoe = P.Dot((-.3, -2.35, 0), fill_opacity=0)
    girl.add(shoe).stand_on(ground, foot=shoe)
    copy = girl.copy()
    girl.shift(t.value * P.UP)
    copy.shift(2 * P.RIGHT + .3 * P.UP)
    floor.set_light(lamp, form=ground, casts=[girl, copy])
    scene = P.Scene()
    scene.add(wall, floor, girl, copy)
    a, = made(scene, floor)
    hers, its = [c for c in a.casters if c.picture is not None]
    for k in (0, .8):
        assert np.allclose(seen_from(a, hers, floor, AT, -.3, -2.35 + k, {t.node: k}), (-.3, -2.35 + k), atol=1e-6)
    assert np.allclose(seen_from(a, its, floor, AT, 1.7, -2.05), (1.7, -2.05), atol=1e-6)  # by its own shoe


def test_what_comes_and_goes_throws_a_shadow_while_it_is_there(made) -> None:
    lamp, deep, much = P.Lamp(direction=SUN), P.ValueTracker(-2.3), P.ValueTracker(.5)  # which nothing else brings
    bottle = pane(.3, 1, color=P.GREEN).move_to((2, -1.8, 0)).set(clear=much.value)
    floor, wall, ground, girl = upright(lamp, bottle)
    bottle.stand_on(ground, foot=(2, deep.value))
    absent = pane(1, 1)
    wall.set_light(lamp, form=ground.wall(-1.1), casts=[girl, bottle, absent])
    scene = P.Scene()
    scene.add(wall, floor, bottle)
    scene.wait(1)
    scene.play(P.FadeIn(girl), run_time=1)
    scene.play(P.FadeOut(girl), run_time=1)
    scene.wait(1)
    a, b = made(scene, floor, wall)
    assert len([c for c in a.casters if c.picture is not None]) == len([c for c in b.casters if c.picture is not None]) == 2
    hers = {id(m.node) for m in girl.get_family() if m.node is not None}
    for at, there in ((Fraction(1, 2), False), (Fraction(3, 2), True), (Fraction(7, 2), None)):  # at last her feet are kept for their place, off
        a, b = made(scene, floor, wall, at=at)
        for paint in (a, b):
            assert there is None or any(id(c.node) in hers for c in paint.casters) == there
            assert sum(c.picture is not None and not c.shadow for c in paint.casters) == 1


def test_who_stays_when_the_floor_has_gone_stands_where_it_was(made) -> None:
    lamp = P.Lamp((0, 2), front=1)
    floor, wall, ground, girl = upright(lamp)
    scene = P.Scene()
    scene.add(floor, girl)
    scene.play(P.FadeOut(floor), run_time=1)
    scene.wait(1)
    for at in (None, Fraction(3, 2)):
        c, = made(scene, girl[0], at=at)
        assert marks(c.stands)[0][3] == pytest.approx(-np.mean([ground.drawn(*p)[2] for p in FEET]))


def test_a_group_with_a_line_in_it_is_lit(made) -> None:
    ground, girl = P.Ground(-2.6, horizon=.9), pane(.8, 1.4).move_to((0, -1.4, 0))
    floor = pane(14, 3.2, color=FLOOR).move_to((0, -2.7, 0))
    boards = P.VGroup(floor, P.Line((-6, -2, 0), (6, -2, 0), stroke_width=2, color=FLOOR))
    boards.set_light(P.Lamp(direction=SUN), form=ground, casts=girl)
    scene = P.Scene()
    scene.add(boards, girl)
    a, = made(scene, floor)
    assert picture(a)


def test_who_is_lit_by_a_window_that_the_floor_is_not_lit_by(made) -> None:
    sun, ground = P.Lamp(direction=SUN), P.Ground(-2.6, horizon=.9)
    noon = P.Lamp(direction=(.2, .6, -.8), through=pane(1, 1).move_to((-1, 1, 0)), away=ground.wall(-1.1))
    man, floor = pane(.8, 1).move_to((-1, -1.6, 0)), pane(14, 3.2, color=FLOOR).move_to((0, -2.7, 0))
    floor.set_light(sun, form=ground, casts=man)
    man.set_light(noon)
    scene = P.Scene()
    scene.add(floor, man)
    a, b = made(scene, floor, man)
    by, = b.casters
    assert by.lamp is noon._lamp and marks(b.stands)[0][3] == pytest.approx(-ground.drawn(-1, -2.1)[2])
    at = np.array(ground.wall(-1.1).drawn(-1, 1))
    assert np.allclose(read(by, at - (0, .1, -.1), (0, .1, -.1, 0))[0], (-1, 1), atol=1e-6)


def test_each_floor_says_how_much_its_shadows_take(made) -> None:
    lamp, ground = P.Lamp(direction=SUN), P.Ground(-2.6, horizon=.9)
    glass, frame, cork = pane(.5, .5, color=P.GREEN).move_to((0, -1.6, 0)), pane(.7, 1.2).move_to((0, -1.7, 0)), pane(.2, .2, color=P.RED).move_to((0, -1, 0))
    house = P.VGroup(frame, glass.set(clear=.8), cork.set(clear=.3))
    floor, wall = pane(14, 3.2).move_to((0, -2.7, 0)), pane(14, 5.1).move_to((0, 1.45, 0))
    floor.set_light(lamp, form=ground, casts=house, shadow=.9)
    wall.set_light(lamp, form=ground.wall(-1.1), casts=house, shadow=.4)
    scene = P.Scene()
    scene.add(wall, floor, house)
    a, b = made(scene, floor, wall)
    for paint, much in ((a, .9), (b, .4)):
        dark, *clear = [c for c in paint.casters if c.picture is not None]
        assert dark.shadow and dark.picture.tinted and marks(dark.stands)[-1][[0, 3]].tolist() == [1, 0]
        assert sorted(marks(c.stands)[-1][[0, 3]].tolist() for c in clear) == [[much, .3], [much, .8]] and not any(c.shadow or c.picture.tinted for c in clear)
        assert {id(c.node) for c in paint.casters if c.picture is None} == {id(frame.node)}  # what is clear has no limbs
        assert all(np.allclose(marks(c.stands)[:-1], marks(dark.stands)[:-1]) for c in clear)  # all in one sheet
    assert house.copy()[1].clear == .8 and house.clear == .8 and frame.clear == 0


def test_a_lamp_over_a_town_is_as_much_nearer_as_it_is_higher(made) -> None:
    town, t = P.Ground(-2, tilt=30 * P.DEGREES), P.ValueTracker(0)
    bulb, foot = P.Dot((1, 2, 0)), P.Dot((1, .5, 0))
    land, house = pane(14, 8), pane(1, 1).move_to((0, 2, 0))
    lamp = P.Lamp(bulb, front=town.under(foot), reach=3)
    land.set_light(lamp, form=town, casts=house)
    house.set_light(lamp)
    room = P.Layer(land, house, bulb, foot).scale(1 + t.value, about_point=(0, 0, 0)).shift(t.value * P.UP)
    scene = P.Scene()
    scene.add(room)
    where = []
    a, b = made(scene, land, house, look=lambda: where.append((lamp._lamp.base("translation"), lamp.front.node.base("value"), lamp._lamp.base("reach"))))
    up, over = town.up[1], town.up[2]
    p = np.array(town.drawn(1, .5)) + np.array([0, up, over]) * 1.5 / up  # so far up the post as is drawn 1.5 long
    assert p[1] == pytest.approx(2)
    (at, (front, _), reach), = where
    for k in (0, 1.5):
        own = {t.node: k, lamp.front.node: value(front, {t.node: k})}
        m = scene_of(lamp.node, own)
        x, y, _ = m @ [value(at[0], own), value(at[1], own), 1]
        assert np.array((x, y - k, value(at[2], own))) / (1 + k) == pytest.approx(p) and value(reach, own) == pytest.approx(3 * (1 + k))  # and goes with the town
    z = town.drawn(0, 1.5)[2]
    (*_, r), eye = marks(b.stands)
    assert r == pytest.approx(-z) and eye[2] == 0 and z < -1  # she stands as far back though her eye is no nearer to it


def test_a_shadow_of_no_strength_leaves_who_throws_it_in_their_place(made) -> None:
    lamp = P.Lamp((0, 2), front=1)
    floor, wall, ground, girl = upright(lamp)
    floor.set_light(lamp, form=ground, casts=girl, shadow=0)
    wall.set_light(lamp, form=ground.wall(-1.1), casts=girl, shadow=0)
    scene = P.Scene()
    scene.add(wall, floor, girl)
    a, c = made(scene, floor, girl[0])
    assert not a.casters and marks(c.stands)[0][3] == pytest.approx(-np.mean([ground.drawn(*p)[2] for p in FEET]))


def test_a_drawing_rests_where_its_outline_does(made) -> None:
    lamp, ground = P.Lamp(direction=SUN), P.Ground(-4, horizon=.9)
    floor = pane(14, 6).move_to((0, -4, 0))
    round_ = P.CubicBezier((-1, -2, 0), (-1, -4, 0), (1, -4, 0), (1, -2, 0), fill_opacity=1, stroke_width=0)  # whose curve goes down to -3.5
    floor.set_light(lamp, form=ground, casts=round_)
    scene = P.Scene()
    scene.add(floor, round_)
    a, = made(scene, floor)
    assert np.allclose(seen_from(a, picture(a), floor, AT, 0, -3.5), (0, -3.5), atol=1e-3)


def test_a_table_is_there_where_its_outlines_lie_over_each_other(made) -> None:
    ground, lamp = P.Ground(-3, horizon=1.5), P.Lamp(direction=(-.5, 1, .8))
    a, b = pane(3, 1).move_to((-1, -1.2, 0)), pane(3, 1).move_to((1, -1.2, 0))
    table = P.VMobject(fill_opacity=1, stroke_width=0, color=WALL)
    table.set_points(np.vstack([a.get_all_points(), b.get_all_points()]))
    floor, bottle = pane(14, 4.4, color=FLOOR).move_to((0, -1.8, 0)), pane(.4, 1.2).move_to((0, -.6, 0))
    P.VGroup(floor, table).set_light(lamp, form={FLOOR: ground, WALL: ground.level(1.2)}, casts=bottle)
    scene = P.Scene()
    scene.add(floor, table, bottle)
    p, _ = made(scene, floor, table)
    assert -marks(picture(p).stands)[0][3] == pytest.approx(ground.level(1.2).drawn(0, -1.2)[2])


def test_where_a_drawing_was_said_to_stand_holds(made) -> None:
    ground, lamp = P.Ground(-3, horizon=1.5), P.Lamp(direction=(-.5, 1, .8))
    table, floor, bottle = pane(4, 1, color=WALL).move_to((0, -1.2, 0)), pane(14, 4.4, color=FLOOR).move_to((0, -1.8, 0)), pane(.4, 1.2).move_to((0, -.6, 0))
    P.VGroup(floor, table).set_light(lamp, form={FLOOR: ground, WALL: ground.level(1.2)}, casts=bottle)
    bottle.stand_on(ground)  # behind the table
    alone = pane(.4, 1.2).move_to((3, -.6, 0)).stand_on(ground.level(.5)).set_light(lamp)  # which throws no shadow
    scene = P.Scene()
    scene.add(floor, table, bottle, alone)
    a, b = made(scene, floor, alone)
    assert -marks(picture(a).stands)[0][3] == pytest.approx(ground.drawn(0, -1.2)[2])
    assert -marks(b.stands)[0][3] == pytest.approx(ground.level(.5).drawn(3, -1.2)[2])


def test_a_window_that_goes_with_the_room_lights_it_alike(made) -> None:
    t, panes = P.ValueTracker(0), pane(1.5, 1).move_to((1, 1.2, 0))
    moon = P.Lamp(direction=(-.5, .6, .5), through=panes)
    floor, wall, ground = room(moon)
    first = P.VGroup(wall, floor)
    twin = first.copy().shift(2 * P.RIGHT)
    P.VGroup(first, moon.through).shift(t.value * P.UP)
    scene = P.Scene()
    scene.add(first, twin)
    lamp = np.array((-.5, .6, .5)) / np.linalg.norm((-.5, .6, .5))
    a, b, c = made(scene, wall, floor, twin[0])
    q = np.array((1.2, .9))
    n, r_ = ground.wall(-1.1).plane.n, ground.wall(-1.1).plane.r
    for k in (0, .7):
        at = {t.node: k}
        assert np.allclose(seen_from(a, picture(a), wall, lamp, *(q + (0, k)), at), q + (0, k), atol=1e-6)
        x, y = np.array((1.2, -1.6))  # a place of the floor sees through the wall what is drawn there
        p = np.array(ground.drawn(x, y))
        hit = p - lamp * (n @ p + r_) / (n @ lamp)
        drawn = ground.eye.rows @ [*hit, 1]
        assert np.allclose(seen_from(b, picture(b), floor, lamp, x, y + k, at), drawn[:2] / drawn[2] + (0, k), atol=1e-6)
    assert picture(c).lamp is moon._lamp and np.allclose(seen_from(c, picture(c), twin[0], lamp, 1.2, 1), (1.2, 1), atol=1e-6)  # by the eye of its own room


def test_what_a_lamp_of_the_ground_shines_through_stands_before_it(made) -> None:
    ground = P.Ground(-2.6, horizon=.9)
    lamp = P.Lamp((2, 1.5), front=ground.under((2, -1.6)), reach=3, behind=pane(.4, .4).move_to((1, -1.9, 0)))
    floor, man = pane(14, 3.2, color=FLOOR).move_to((0, -2.7, 0)), pane(.6, 1).move_to((-1, -1.5, 0)).set_light(lamp)
    scene = P.Scene()
    scene.add(man)
    alone, = made(scene, man)
    floor.set_light(lamp, form=ground)
    scene.add(floor)
    a, b = made(scene, floor, man)
    z = ground.drawn(2, -1.6)[2]
    lit, m = np.array(ground.eye.at(2, 1.5, z)), scene_of(floor.node)
    own = np.linalg.solve(m, (.9, -1.9, 1))
    p = lies(a.form, own[0], own[1])
    q, _, t = read(picture(a), p, (*(np.linalg.solve(m, (*lit[:2], 1))[:2]), lit[2], 1))
    assert t > 0 and np.allclose((m @ [*q, 1])[:2], (.9, -1.9), atol=1e-6)
    assert picture(alone).lamp is lamp._lamp and picture(b).stands is picture(a).stands


def test_a_shadow_that_begins_sharp_can_get_soft(made) -> None:
    for goes in (False, True):
        lamp = P.Lamp(direction=(-.5, .6, .8), soft=0)
        girl = pane(.5, 1.5).move_to((0, -1.6, 0))
        floor, wall, ground = room(lamp, casts=girl)
        scene = P.Scene()
        scene.add(wall, floor, girl)
        if goes:
            scene.play(lamp.soft.animate.set_value(.04))
        a, _ = made(scene, floor, wall)
        by, = (c for c in a.casters if c.picture is not None)
        assert len(by.softer) == (6 if goes else 0) and (a.shadow[3] > 0) is goes


def test_a_lamp_far_away_has_a_window_and_leaves_before_it(made) -> None:
    lamp = P.Lamp(direction=(.3, 1, .5), through=pane(3, 3).move_to((0, -2, 0)), behind=pane(.4, .4).move_to((1, -1.9, 0)))
    floor, wall, ground = room(lamp)
    scene = P.Scene()
    scene.add(wall, floor)
    a, = made(scene, floor)
    at = np.array((.3, 1, .5)) / np.linalg.norm((.3, 1, .5))
    panes, leaves = a.casters
    assert panes.inverse and not leaves.inverse and np.allclose(seen_from(a, leaves, floor, at, 1, -1.9), (1, -1.9), atol=1e-6)


def test_a_room_that_grows_out_of_nothing(made) -> None:
    lamp, t = P.Lamp(direction=SUN), P.ValueTracker(0)
    floor, wall, ground, girl = upright(lamp)
    girl.stand_on(ground, foot=girl[1])
    foot = girl[1].get_center()[:2].astype(float)
    scene = P.Scene()
    scene.add(P.Layer(wall, floor, girl).scale(t.value, about_point=(0, 0, 0)))
    scene.play(t.animate.set_value(1))
    a, b = made(scene, floor, girl[0])
    at = {t.node: 1}
    assert np.allclose(seen_from(a, picture(a), floor, AT, *foot, at), foot, atol=1e-6) and marks(b.stands, at)[0][3] == pytest.approx(-ground.drawn(*foot)[2])
    assert marks(picture(a).stands, at)[-1][1] == pytest.approx(space.CRISP * 2.85)  # as crisp as she is large then
    floor, wall, ground, girl = upright(lamp)
    scene = P.Scene()
    scene.add(wall, floor, P.Layer(girl).scale(t.value, about_point=(0, -2.5, 0)))
    a, = made(scene, floor)
    assert np.allclose(seen_from(a, picture(a), floor, AT, -.4, -2.35, at), (-.4, -2.35), atol=.03)


def test_a_window_whose_colours_come_later_gives_them_to_a_floor(made) -> None:
    window = pane(2, 2, color=P.WHITE).move_to((0, -2, 0))
    lamp = P.Lamp(direction=(.3, 1, .5), through=window)
    floor, wall, ground = room(lamp)
    scene = P.Scene()
    scene.add(wall, floor)
    looks = []
    look = lambda: looks.append([(p.tinted, p.mix) for c in floor.node.fill_paint.node.casters for p in (c.picture, *c.softer)])  # noqa: E731
    made(scene, floor, look=look)
    scene.play(window.animate.set_fill(P.RED))
    made(scene, floor, look=look)
    assert [set(some) for some in looks] == [{(True, module.MIXES["srgb"])}, {(False, module.MIXES["linear"])}]


def test_a_table_that_was_moved_away_carries_nothing(made) -> None:
    ground, lamp = P.Ground(-3, horizon=1.5), P.Lamp(direction=(-.5, 1, .8))
    table, floor, bottle = pane(4, 1, color=WALL).move_to((0, -1.2, 0)), pane(14, 4.4, color=FLOOR).move_to((0, -1.8, 0)), pane(.4, 1.2).move_to((0, -.6, 0))
    P.VGroup(floor, table).set_light(lamp, form={FLOOR: ground, WALL: ground.level(1.2)}, casts=bottle)
    first = P.VGroup(floor, table, bottle)
    twin = first.copy().shift(9 * P.RIGHT)
    twin[1].shift(5 * P.RIGHT)
    scene = P.Scene()
    scene.add(*first, *twin)
    a, b, c, d = made(scene, floor, table, twin[0], twin[1])
    on = {id(p): -marks(picture(p).stands)[0][3] for p in (a, b, c, d)}
    assert on[id(a)] == pytest.approx(ground.level(1.2).drawn(0, -1.2)[2]) and on[id(b)] == pytest.approx(on[id(a)])
    assert on[id(c)] == pytest.approx(ground.drawn(0, -1.2)[2]) and on[id(d)] == pytest.approx(on[id(c)])


def test_a_copy_goes_by_its_own_values(made) -> None:
    lamp, depth = P.Lamp(direction=SUN), P.ValueTracker(-2.3)
    ground = P.Ground(-2.6, horizon=.9)
    girl = P.VGroup(pane(.8, 1.4).move_to((0, -1.6, 0)), pane(.3, .3).move_to((0, -.7, 0)))
    girl.add(depth).stand_on(ground, foot=(0, depth.value))
    twin = girl.copy()
    stood = [m.node.__dict__["stood"] for m in twin.get_family() if m.node is not None]
    assert len(set(map(id, stood))) == 1 and stood[0] is not girl[0].node.__dict__["stood"]  # one for all of it
    floor = pane(14, 3.2).move_to((0, -2.7, 0)).set_light(lamp, form=ground, casts=[girl, twin])
    scene = P.Scene()
    scene.add(floor, girl, twin)
    a, = made(scene, floor)
    hers, its = [c for c in a.casters if c.picture is not None]
    at = {twin.trackers[0].node: -2.0}
    for by, y in ((hers, -2.3), (its, -2.0)):
        assert np.allclose(seen_from(a, by, floor, AT, 0, y, at), (0, y), atol=1e-6)


def test_a_lamp_over_a_place_that_a_value_says_has_a_copy_with_its_own(made) -> None:
    ground, depth, bulb = P.Ground(-2.6, horizon=.9), P.ValueTracker(-1.6), P.Dot((1, 1, 0))
    lamp, floor = P.Lamp(bulb, front=ground.under((1, depth.value))), pane(14, 3.2).move_to((0, -2.7, 0))
    first = P.VGroup(floor.set_light(lamp, form=ground), bulb, lamp)
    first.add(depth)
    twin = first.copy()
    scene, fronts = P.Scene(), []
    scene.add(first, twin)
    made(scene, floor, look=lambda: fronts.extend(m.front.node.base("value")[0] for m in (lamp, twin[2])))
    at = {depth.node: -1.6, twin.trackers[0].node: -2.0}
    assert [value(v, at) for v in fronts] == pytest.approx([ground.drawn(1, -1.6)[2], ground.drawn(1, -2.0)[2]])


def test_a_room_that_begins_small_is_as_soft_when_it_is_large(made) -> None:
    got, t = [], P.ValueTracker(.01)
    for size in (1, t.value):
        lamp = P.Lamp(direction=SUN, through=pane(3, 3).move_to((0, -1.5, 0)))
        floor, wall, ground, girl = upright(lamp)
        whole = P.VGroup(P.Layer(wall, floor, girl), lamp.through).scale(size, about_point=(0, 0, 0))
        scene = P.Scene()
        scene.add(whole[0])
        a, = made(scene, floor)
        got.append([(value(c.picture.base("blur_sigma")[0], {t.node: 1}), marks(c.stands)[-1][1]) for c in a.casters if c.picture is not None])
    assert np.allclose(*got, rtol=.02) and len(got[0]) == 2


@pytest.mark.parametrize("how", ["upright", "aside", "turning", "lit there", "lit aside"])
def test_a_room_on_a_card_in_the_world_is_lit_as_it_is_drawn(made, how) -> None:
    """Whatever the card does in the scene, all that lies on it lies by its place on the card: as in the flat drawing."""
    def of(card: bool) -> tuple:
        t, far, ground = P.ValueTracker(0), P.Lamp(direction=SUN), P.Ground(-2.6, horizon=.9)
        bulb, under = P.Dot((2, 1.5, 0)), P.Dot((2, -1.6, 0))
        near = P.Lamp(bulb, front=ground.under(under), reach=3)
        window = pane(1, 1).move_to((-1, 1, 0))
        beam = P.Lamp(direction=(.2, .6, -.8), through=window, away=ground.wall(-1.1))
        left, right = pane(.2, 1.5).move_to((-.3, -1.6, 0)), pane(.2, 1.6).move_to((.3, -1.75, 0))
        girl = P.VGroup(left, right, pane(.8, 1.4).move_to((0, -.4, 0)))
        girl.shift(t.value * P.RIGHT)  # she walks past
        shoe = pane(.3, .1).move_to((-3, -2.4, 0)).shift(t.value * P.RIGHT)
        cat = P.VGroup(pane(.6, .5).move_to((-3, -2.1, 0)).shift(t.value * P.RIGHT), shoe).stand_on(ground, foot=shoe)
        floor, wall = pane(14, 3.2, color=FLOOR).move_to((0, -2.7, 0)), pane(14, 5.1, color=WALL).move_to((0, 1.45, 0))
        room = P.VGroup(wall, floor)
        whole = P.VGroup(room, girl, cat, bulb, under)
        held = P.InWorld(whole) if card else P.VGroup(whole)
        lit = lambda: (room.set_light(far, beam, near, form={FLOOR: ground, WALL: ground.wall(-1.1)}, casts=[girl, cat]), girl.set_light(far))  # noqa: E731
        if not how.startswith("lit"):
            lit()
        if card and how in ("upright", "lit there"):
            held.rotate(P.PI / 2, axis=P.RIGHT).shift((3, 4, 5))
        elif card and how.endswith("aside"):
            held.scale(2).shift((3, 4, 0))
        elif card:
            held.rotate(P.PI / 2 + t.value, axis=P.RIGHT)
        if how.startswith("lit"):
            lit()
        scene = P.Scene(camera=P.Camera()) if card else P.Scene()
        scene.add(held)
        out, hung = [], []
        for paint in made(scene, floor, wall, girl[2], look=lambda: hung.append(np.array([value(v) for v in (*near._lamp.translation, near._lamp.reach)]))):
            forms = [paint.form, paint.stands, *(c.stands for c in paint.casters)]
            for k in (0, .7):
                out += [marks(form, {t.node: k}) if form is not None else None for form in forms]
            out += [np.array([value(v, {t.node: k}) for v in p.blur_sigma]) for c in paint.casters if c.picture is not None for p in (c.picture, *c.softer) for k in (0, .7)]
            out.append(np.array([value(v) for v in paint.shadow or ()]))
        return [*out, hung[0]]

    flat, there = of(False), of(True)
    assert len(flat) == len(there) > 40
    for k, (a, b) in enumerate(zip(flat, there)):
        assert (a is None) == (b is None) and (a is None or np.allclose(a, b, atol=1e-5)), (k, a, b)
