"""A 3D scene that states no lamp is lit; one that states any is left as it is. What holds for whichever set is the default, and
for each: the numbers are `default_light.SETS`' to say."""

from __future__ import annotations

import math

import numpy as np
import pytest

import palladion.expr as E
from palladion.core import Camera, Group, Light, Path, Scene, Surface, Tracker
from palladion.core.default_light import DEFAULT, SETS, _side, _views
from palladion.core.lighting import KEY, _facing, preorder
from palladion.core.rigs import Rig
from palladion.core.tests.test_compiling import SQUARE
from palladion.ir import container
from palladion.ir import schema_fb as fb


COUNT = 4  # the lights of the default set


@pytest.fixture(params=sorted(SETS))
def each(request, monkeypatch):
    """Each set in turn as the default."""
    monkeypatch.setattr("palladion.core.default_light.DEFAULT", request.param)
    return SETS[request.param]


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
    assert len(lamps(s)) == COUNT and s.to_wire() == s.to_wire()
    assert all(n.Key().decode().startswith(KEY) for n in lamps(s))
    assert not any(isinstance(n, Light) for n in s.root.children)  # the scene itself is as it was written


@pytest.mark.parametrize("lamp", [lambda: Light(key="mine"), lambda: Light(kind="environment", key="mine")])
def test_any_lamp_stated_is_the_only_light_beside_what_surfaces_send_on(lamp):
    assert keys(surface(), Group(lamp())) == ["mine", KEY + "sent"]
    assert keys(surface(), Group(lamp()), Light(kind="fill", key="round")) == ["mine", "round"]


def test_a_scene_with_a_figure_has_the_light_for_a_face_from_its_first_frame():
    def light_of(*things, light=None):
        s = scene_of(*things)
        s.light = light
        return [(n.Key(), toward(n), held(n, fb.PropertyId.Illuminance)) for n in lamps(s)]

    def figure(shown=1.0):
        g = Group(Rig(b"program", {}, [("hand", 3, (0,))]))
        g.visible = shown
        return g

    face = light_of(surface(), light="portrait")
    assert light_of(surface(), figure()) == light_of(surface(), figure(0.0)) == face != light_of(surface())
    assert light_of(surface(), figure(), light="day") == light_of(surface())


def test_no_lamp_where_light_falls_on_nothing_or_none_is_wanted():
    assert keys(Camera()) == []
    assert keys(surface(domain="display"), Group(surface(), domain="display")) == []
    assert keys(surface(), default_lights=False) == []
    assert keys(surface(), fill_light=0) == [*(KEY + far.name for far in SETS[DEFAULT].lamps), KEY + "sent"]  # of 0


@pytest.mark.parametrize("name", sorted(SETS))
def test_a_light_by_its_name_stands_beside_lamps_of_one_s_own(name):
    lamp_keys = [KEY + far.name for far in SETS[name].lamps]
    alone = keys(surface(), light=name)
    assert alone[:len(lamp_keys)] == lamp_keys and len(alone) > len(lamp_keys)
    assert keys(surface(), Light(key="mine"), light=name) == ["mine", *alone]
    for kind in ("sky", "environment", "fill"):  # which says what comes from all round
        says = [KEY + "sent"] if kind != "fill" else []  # how much surfaces send on; a fill says all that comes from all round itself
        assert keys(surface(), Light(kind=kind, key="mine"), light=name) == ["mine", *lamp_keys, *says]
    assert keys(Camera(), light=name) == [] == keys(surface(), light=name, default_lights=False)


def test_a_scene_says_its_light():
    import palladion as P

    def of(what=None, **kw):
        s = P.Scene(**kw)
        s.add(P.Mobject(what or ball(1.0)))
        return [n.Key().decode() for n in wired(s.to_wire())]

    assert of() == of(light=DEFAULT) != of(light="night")
    assert of(surface()) == of(light="clean")  # a function's surface alone is mathematics on a bare page
    assert of(light=None) == of(default_lights=False) == []
    with pytest.raises(ValueError, match='"?day"?.*evening.*pink horizon.*None'):
        P.Scene(light="noon")


def test_clean_mathematics_is_lit_evenly_unless_the_author_says_otherwise():
    def of(**kw):
        s = Scene(**kw)
        s.clean = True
        s.add(surface())
        return [toward(n) for n in lamps(s)]

    assert of() == of(light="clean") != of(light="day")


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


def test_the_lamps_stand_round_the_camera_wherever_it_stands(each):
    def seen(turn, tilt=1.1):
        c = Camera()
        c.rotation = orbit(turn, tilt)
        s = Scene()
        s.add(surface(), c)
        return [toward(n) for n in lamps(s)[:len(each.lamps)]]

    a, b = seen(0.0), seen(0.7)
    for (ax, ay, az), (bx, by, bz), far in zip(a, b, each.lamps, strict=True):
        assert az == pytest.approx(bz) and (far.of_camera or az == pytest.approx(math.sin(math.radians(far.up))))
        turned = math.cos(0.7) * ax - math.sin(0.7) * ay, math.sin(0.7) * ax + math.cos(0.7) * ay
        assert turned == pytest.approx((bx, by))
    for (x, y, _), far in zip(b, each.lamps, strict=True):  # to the camera's right, seen from what it looks at
        assert -x * math.sin(0.7) + y * math.cos(0.7) == pytest.approx(math.hypot(x, y) * math.sin(math.radians(far.round)))
    assert seen(0.7, tilt=0.0)[0] == pytest.approx(b[0])  # straight down, with the picture's bottom at the same side


def side(scene) -> float:
    """Where the main lamp stands, in degrees round the vertical from where it does for a camera on the side of +X."""
    x, y, _ = toward(lamps(scene)[0])
    return (math.degrees(math.atan2(y, x)) - SETS[DEFAULT].lamps[0].round + 180) % 360 - 180


def shot(*stays, turning=False):
    """A scene whose camera stands on each side, in degrees, for so many seconds; or goes evenly from one to the next."""
    s, c, angle = Scene(), Camera(), Tracker()
    angle.value = math.radians(stays[0][0]), 0.0
    c.rotation = orbit(angle.read("value"))
    beats = [s.beat(seconds) for _, seconds in stays]
    s.timeline = s.seq(*beats)
    for (to, _), beat in zip(stays[1:] if turning else stays, beats):
        angle.tween("value", to=(math.radians(to), 0.0), during=beat, **({} if turning else {"start": (math.radians(to), 0.0)}))
    s.add(surface(), c, angle)
    return s


def test_the_lamps_stand_round_the_middle_of_a_moving_camera_s_places():
    assert side(shot((0, 1))) == pytest.approx(0)
    assert side(shot((0, 8), (90, 1), turning=True)) == pytest.approx(45)  # nearly all of it on the way
    assert side(shot((0, 3), (120, 1))) == pytest.approx(15)  # a cut to another side for a while turns little
    assert side(shot((0, 1), (120, 1), (0, 3), (120, 1))) == pytest.approx(30)
    assert side(shot((0, 4), (180, 4))) == pytest.approx(0)  # opposite sides, and a full turn, have no middle
    assert side(shot((30, 8), (390, .1), turning=True)) == pytest.approx(30)
    assert side(shot((0, 8), (10, 1), turning=True)) == side(shot((0, 8), (14, 1), turning=True)) == pytest.approx(0)  # in steps


def test_the_camera_s_path_is_that_of_its_clips():
    s, c, angle, other = Scene(), Camera(), Tracker(), Tracker()
    c.rotation = orbit(angle.read("value") + other.read("value"))
    first, then = s.beat(4), s.beat(4)
    s.timeline = s.seq(first, then)
    angle.tween("value", to=(math.radians(60), 0.0), during=first, rate=lambda p: p * p)
    angle.progress("value", lambda p, now, _: (now + math.radians(80) * p, 0.0), during=then)
    other.follow("value", lambda t: (math.radians(1) * t, 0.0), during=then)
    s.add(surface(), c, angle, other)
    sides = [math.degrees(_side(turn)[0]) for turn, *_ in _views(preorder(s.root), s._when())]
    assert [sides[k] for k in (0, 8, 16, 24)] == pytest.approx([0, 15, 60, 102])


@pytest.mark.parametrize("length", [2, 300])
def test_a_camera_that_steps_by_itself_counts_where_it_is_known(length):
    s, c, angle = Scene(), Camera(), Tracker()
    c.rotation = orbit(angle.read("value"))
    s.timeline = s.seq(first := s.beat(length), then := s.beat(length))
    angle.tween("value", to=(math.radians(60), 0.0), during=first)
    angle.step("value", lambda s: (s.value[0] + 1.0, 0.0), during=then)
    s.add(surface(), c, angle)
    assert side(s) == pytest.approx(30)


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


@pytest.mark.parametrize("late, lamps", [("a lamp", 2), ("the surface", COUNT)])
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
    assert ours[0] == ours[1] and len(ours[0]) == (1 if late == "a lamp" else COUNT)
    assert len(scene().to_wire(at=0)) < len(scene().to_wire())


def test_a_card_that_light_falls_on_is_lit():
    def flat(**kw):
        return Group(Path(*SQUARE), embedding="planar_in_world", **kw)

    assert len(keys(flat(domain="scene"))) == COUNT
    assert keys(flat()) == keys(flat(domain="display")) == []


def held(n, prop) -> tuple:
    for p in (n.Properties(i) for i in range(n.PropertiesLength())):
        if p.Id() == prop:
            c = fb.Constant()
            c.Init(p.Value().Bytes, p.Value().Pos)
            return tuple(c.ValuesAsNumpy())
    return ()


def ball(radius, at=(0.0, 0.0, 0.0), **kw):
    u, v = np.meshgrid(np.linspace(0, 2 * np.pi, 33), np.linspace(0, np.pi, 17))
    points = radius * np.stack([np.sin(v) * np.cos(u), np.sin(v) * np.sin(u), np.cos(v)], axis=-1).reshape(-1, 3) + at
    k = np.arange(17 * 33).reshape(17, 33)
    a, b, c, d = (q.ravel() for q in (k[:-1, :-1], k[:-1, 1:], k[1:, :-1], k[1:, 1:]))
    return Surface(positions=points, indices=np.concatenate([np.stack([a, c, b], 1), np.stack([b, c, d], 1)]), double_sided=True, **kw)


def card(corners, **kw):
    return Surface(positions=np.array(corners, float), indices=np.array([[0, 1, 2], [0, 2, 3]]), double_sided=True, **kw)


def scene_of(*nodes, turn=0.3, far=6.0):
    s, c = Scene(), Camera()
    c.rotation, c.vertical_fov = orbit(turn), 0.6
    c.translation = tuple(far * v for v in (math.cos(turn) * math.sin(1.1), math.sin(turn) * math.sin(1.1), math.cos(1.1)))
    s.add(c, *nodes)
    return s


def lets_in(scene) -> dict:
    """By lamp, the keys of what throws none of its shadow."""
    got = {n.key.removeprefix(KEY): {m.key for m in n.casts_not} for n in scene._lamps_to_write()}
    return {k: v for k, v in got.items() if v}


def light(n):
    out = fb.Light()
    out.Init(n.Kind().Bytes, n.Kind().Pos)
    return out


def test_no_size_and_no_place_changes_the_lamps(each):
    """Far away, they are the same for a grain and for a world, and for one with a sky painted round it."""
    want = [(toward(n), held(n, fb.PropertyId.Illuminance)) for n in lamps(scene_of(ball(1.0)))]
    for what in ([ball(0.01)], [ball(900.0)], [ball(1.0, (50.0, -20.0, 3.0))], [ball(1.0), ball(1500.0, key="sky")]):
        assert [(toward(n), held(n, fb.PropertyId.Illuminance)) for n in lamps(scene_of(*what))] == want


def test_what_closes_a_scene_in_does_not_shut_its_lamps_out(each):
    casting = {far.name for far in each.lamps if far.casts}
    assert lets_in(scene_of(ball(1.0), ball(1500.0, key="sky"))) == {name: {"sky"} for name in casting}
    s = scene_of(ball(1.0, key="thing"), *room(4.0), far=3.5)  # the camera is in the room
    got = lets_in(s)
    assert set(got) == casting and all("thing" not in v and v <= set("xXyYzZ") for v in got.values())
    wire = {n.Key().decode().removeprefix(KEY): light(n).Casts() for n in lamps(s)}
    assert all(wire[name].ButLength() for name in casting)


def room(r):
    """Six walls."""
    out = []
    for k, name in enumerate("xyz"):
        for sign in (-1, 1):
            corners = [[0.0] * 3 for _ in range(4)]
            for i, (a, b) in enumerate(((-r, -r), (r, -r), (r, r), (-r, r))):
                corners[i][k], corners[i][(k + 1) % 3], corners[i][(k + 2) % 3] = sign * r, a, b
            out.append(card(corners, key=name.upper() if sign > 0 else name))
    return out


def test_what_stands_in_the_light_keeps_its_shadow(each):
    floor = card([(-5, -5, -1), (5, -5, -1), (5, 5, -1), (-5, 5, -1)], key="floor")
    parasol = card([(-1, -1, 2), (1, -1, 2), (1, 1, 2), (-1, 1, 2)], key="parasol")
    crowd = [ball(0.3, (x, y, -0.7), key=f"{x} {y}") for x in range(-4, 5) for y in range(-4, 5)]
    assert lets_in(scene_of(floor, parasol, *crowd, far=16.0)) == {}
    still = ball(1500.0, key="sky", casts_shadows=False)  # it says so itself
    assert lets_in(scene_of(ball(1.0), still)) == {}


def test_a_room_lets_a_lamp_in_whole_and_its_furniture_keeps_its_shadow(each):
    """No wall that the light comes through leaves an edge of shadow in the room, however little of it that is."""
    table = card([(-3, -3, -1), (3, -3, -1), (3, 3, -1), (-3, 3, -1)], key="table")
    walls = room(4.0)
    got = lets_in(scene_of(ball(1.0, key="thing"), table, *walls, far=3.5))
    for far in each.lamps:
        if far.casts:
            lamp = next(n for n in lamps(scene_of(ball(1.0))) if n.Key().decode() == KEY + far.name)
            # a wall lies towards the lamp where the way to it leaves the room there
            meets = {"xyz"[k].upper() if v > 0 else "xyz"[k] for k, v in enumerate(toward(lamp)) if abs(v) > .2}
            assert meets <= got[far.name] and "table" not in got[far.name] and "thing" not in got[far.name]


def test_a_mesh_of_very_many_triangles_counts_as_one_of_few(monkeypatch):
    def things():
        return ball(1.0, key="thing"), *room(4.0), ball(900.0, key="sky")

    want = lets_in(scene_of(*things()))
    monkeypatch.setattr("palladion.core.default_light.DENSE", 400)  # the balls', not the walls'
    assert lets_in(scene_of(*things())) == want and any("sky" in v for v in want.values())


def test_a_frame_whose_wire_leaves_out_what_shuts_the_light_out_is_written():
    s = scene_of(ball(1.0))
    late = Group(ball(1500.0, key="sky"), *(Group() for _ in range(40)))
    s.timeline = s.seq(s.beat(1), then := s.beat(1))
    late.visible = 0.0
    late.tween("visible", to=1.0, start=1.0, during=then)
    s.add(late)
    assert [toward(n) for n in lamps(s)] == [toward(n) for n in wired(s.to_wire(at=0))]


def test_which_lamps_cast_shadows_and_what_fills_them(each):
    casts, kinds = {}, []
    for n in lamps(scene_of(ball(1.0))):
        t = light(n)
        kinds.append(t.Kind())
        if t.Kind() == fb.LightKind.Directional:
            casts[n.Key().decode().removeprefix(KEY)] = t.CastsShadows(), (t.Width(), t.Height()) if t.Width() else t.AngularSize()
    assert casts == {far.name: (far.casts, pytest.approx(far.wide)) for far in each.lamps}
    assert each.lamps[0].casts and set(kinds) - {fb.LightKind.Directional} <= {fb.LightKind.Fill, fb.LightKind.Sky}


def of_own(scene, lamp) -> tuple[bool, set]:
    """Whether the author's own `lamp` throws shadows as the scene writes it, and the keys of what throws none of them."""
    said = next(light(n) for n in lamps(scene) if n.Key() and n.Key().decode() == lamp.key)
    return said.CastsShadows(), {n.key for n in lamp.casts_not}


def test_a_lamp_that_says_nothing_throws_shadows_and_walls_let_it_in():
    def lamp(**kw):
        out = Light(key="own", **kw)
        out.rotation = _facing(np.array([.6, 0.0, .8]))
        return out
    sun, bare, said = lamp(), lamp(), lamp(casts_shadows=True)
    table = lambda: card([(-1, -1, 2), (1, -1, 2), (1, 1, 2), (-1, 1, 2)], key="table")
    casts, through = of_own(scene_of(ball(1.0, key="thing"), table(), *room(4.0), sun, far=3.5), sun)
    assert casts and through == {"X", "Z"}
    assert of_own(scene_of(ball(1.0, key="thing"), table(), bare), bare) == (True, set())
    assert of_own(scene_of(ball(1.0, key="thing"), *room(4.0), said, far=3.5), said) == (True, set())  # what an author says is left as it is


def test_a_lamp_that_says_nothing_shines_out_of_what_it_stands_in():
    floor = lambda: card([(-3, -3, -1), (3, -3, -1), (3, 3, -1), (-3, 3, -1)], key="floor")
    globe = lambda: ball(.2, (0, 0, 2.0), key="globe")
    shelter = card([(-6, -6, 1.5), (6, -6, 1.5), (6, 6, 1.5), (-6, 6, 1.5)], key="shelter")
    for beside, far, want in ([globe()], 6.0, {"globe"}), (room(4.0), 3.5, set()), ([globe(), shelter], 2.0, {"globe", "shelter"}):  # it is in the room as well
        bulb = Light(kind="ball", radius=.05, key="own")
        bulb.translation, bulb.power = (0.0, 0.0, 2.0), 100.0
        assert of_own(scene_of(ball(.5, key="thing"), floor(), *beside, bulb, far=far), bulb) == (True, want)


@pytest.mark.parametrize("clean, white, casts", [(False, 1.0, True), (True, 1.0, False), (False, 1.4, False)])
def test_a_lamp_that_says_nothing_throws_none_where_the_author_works_the_light_out(clean, white, casts):
    silent, said = Light(key="own"), Light(key="own", casts_shadows=True)
    for lamp, want in (silent, casts), (said, True):
        thing = ball(1.0)
        thing.base_color = (white, white, white)
        s = scene_of(thing, lamp)
        s.clean = clean
        assert of_own(s, lamp)[0] is want
    silent.casts_shadows = True  # said later
    assert not silent.silent
