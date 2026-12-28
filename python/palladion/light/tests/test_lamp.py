"""`P.Lamp` as light on solids: which lamp it is by its words, where it stands and shines, how strong it is, against what the
package gives at each frame and a sum of the panel's light worked out here; and that drawings alone are lit as ever."""

from __future__ import annotations

import inspect
import math
import re
from fractions import Fraction
from pathlib import Path

import numpy as np
import pytest

import palladion as P
from palladion import core
from palladion.animation.tests.conftest import pld_ir  # noqa: F401
from palladion.animation.tests.golden import Evaluated
from palladion.core import default_light, lighting
from palladion.core import nodes as N
from palladion.core.scene import SceneInvalid
from palladion.ir import container
from palladion.ir import schema_fb as fb
from palladion.ir.diagnostics import DiagnosticError
from palladion.rate import linear

RECTANGLE, SUN, FILL, BALL = fb.LightKind.Rectangle, fb.LightKind.Directional, fb.LightKind.Fill, fb.LightKind.Ball
ONE, WHITE = (lambda main: (main.lux, main.color))(default_light.SETS[default_light.DEFAULT].lamps[0])  # what a scene without a word has


def here() -> int:
    return inspect.currentframe().f_back.f_lineno


def f64(v) -> float:
    return np.frombuffer(bytes.fromhex(v[4:]), ">f8")[0].item() if v.startswith("f64:") else float.fromhex(v)


def package(wire: bytes):
    return fb.ScenePackage.GetRootAs(container.read(wire).ir, 0).Composition()


def kinds(scene, **at) -> list:
    comp = package(scene.to_wire(**at))
    return [comp.Nodes(i).KindType() for i in range(comp.NodesLength())]


class Light:
    """A light of the package at a frame, as the engine evaluates it."""

    def __init__(self, node: dict, now: dict):
        what, p = node["kind"]["value"], now["properties"]
        self.node, self.kind, self.on, self.casts = node, what["kind"], now["visible"], what["casts_shadows"]
        w = np.array([float.fromhex(v) for v in now["world"]]).reshape(4, 4).T
        self.at, self.M = w[:3, 3], w[:3, :3]
        self.across, self.up, back = (c / (np.linalg.norm(c) or 1) for c in self.M.T)
        self.way = -back
        self.size = np.array([f64(what["width"]), f64(what["height"])]) * np.linalg.norm(self.M[:, :2], axis=0) if self.kind == RECTANGLE else None
        self.angular_size = f64(what["angular_size"])
        self.color = np.array([float.fromhex(v) for v in p["light_color"]])
        self.radius, self.angle, self.soft = (float.fromhex(p[k][0]) for k in ("lamp_radius", "cone_angle", "cone_softness"))
        self.power, self.illuminance, self.specular, self.diffuse = (float.fromhex(p[k][0]) for k in ("power", "illuminance", "light_specular", "light_diffuse"))

    def lux(self, at, facing=None) -> float:
        """What a surface at `at` gets that faces the lamp, or faces `facing`: a sum over the panel's face."""
        if not self.on:
            return 0.0
        if self.kind == SUN:
            return self.illuminance * (1.0 if facing is None else max(0.0, -float(self.way @ facing)))
        if self.kind == BALL:
            to = self.at - np.asarray(at, float)
            far = np.linalg.norm(to)
            off = math.acos(min(1.0, float(-to @ self.way) / far)) if self.angle < 6.28 else 0.0
            assert off <= self.angle / 2 * (1 - self.soft) + 1e-6, "in the cone's soft rim, or out of it"
            return self.power / (4 * math.pi * far ** 2) * (1.0 if facing is None else max(0.0, float(to @ facing) / far))
        n, at = 400, np.asarray(at, float)
        u = (np.arange(n) + .5) / n - .5
        x, y = np.meshgrid(u * self.size[0], u * self.size[1])
        p = self.at + x[..., None] * self.across + y[..., None] * self.up
        to = p - at
        r = np.linalg.norm(to, axis=-1)
        facing = (self.at - at) / np.linalg.norm(self.at - at) if facing is None else np.asarray(facing, float)
        luminance = self.power / (math.pi * self.size.prod())
        cos = np.maximum(to @ facing / r, 0) * np.maximum(-(to @ -self.way) / r * -1, 0)
        return float(luminance * (cos / r ** 2).mean() * self.size.prod())


class Film:
    def __init__(self, pld_ir, scene, tmp_path):  # noqa: F811
        self.ev = Evaluated(pld_ir.exe if hasattr(pld_ir, "exe") else pld_ir, scene, tmp_path)

    def lights(self, frame: int = 0, kind=(RECTANGLE, SUN, BALL)) -> list[Light]:
        kind = kind if isinstance(kind, tuple) else (kind,)
        return [Light(n, self.ev.frames[frame][str(n["id"])]) for n in self.ev.nodes
                if n["kind"]["type"] == "Light" and n["kind"]["value"]["kind"] in kind]

    def light(self, frame: int = 0) -> Light:
        one, = self.lights(frame)
        return one


@pytest.fixture
def film(pld_ir, tmp_path):  # noqa: F811
    return lambda scene: Film(pld_ir, scene, tmp_path)


def scene_of(*things, fps: int = 4) -> P.Scene:
    s = P.Scene(fps=fps)
    s.add(*things)
    return s


def close(a, b, by: float = 1e-6) -> None:
    np.testing.assert_allclose(a, b, atol=by)


# -- which lamp it is ------------------------------------------------------------------------------------------------------
def test_what_a_lamp_is_follows_from_its_words(film) -> None:
    f = film(scene_of(P.Box(), P.Lamp((-3, -4, 5), size=(2, 1), aim=(0, 0, 0)), P.Lamp(direction=(-.8, -.5, .6))))
    panel, sun = f.lights()
    assert (panel.kind, sun.kind) == (RECTANGLE, SUN)
    close(panel.at, (-3, -4, 5)), close(panel.size, (2, 1))
    close(panel.way, np.array((3, 4, -5)) / math.sqrt(50)), close(panel.across[2], 0)
    close(sun.way, np.array((.8, .5, -.6)) / math.sqrt(1.25)), close(sun.angular_size, N.SUN_SIZE)
    close(sun.illuminance, ONE), close(panel.color, WHITE), close(sun.color, WHITE)


@pytest.mark.parametrize("words, match", [
    (dict(at=(0, 0, 3), direction=(1, 0, 0)), "say one of the two"),
    (dict(), "say one of the two"),
    (dict(size=(2, 1)), "place"),
    (dict(direction=(1, 0, 0), size=(2, 1)), "angular_size="),
    (dict(direction=(1, 0, 0), aim=(0, 0, 0)), "size="),
    (dict(direction=(1, 0, 0), front=1), "front="),
    (dict(direction=(1, 0, 0), reach=1), "reach="),
    (dict(direction=(1, 0, 0), power=100), "illuminance="),
    (dict(direction=(0, 0, 0)), "not .0, 0, 0."),
    (dict(at=(0, 0, 3), size=(2, 1), front=1), "how far a panel is"),
    (dict(at=(0, 0, 3), size=(2, 1), reach=1), "reach="),
    (dict(at=(0, 0, 3), size=(2, 1), angular_size=.1), "size="),
    (dict(at=(0, 0, 3), size=(2, 0)), "size="),
    (dict(at=(0, 0, 3), aim=(0, 0, 0)), "size="),
    (dict(at=(0, 0, 3), angular_size=.1), "direction="),
    (dict(at=(0, 0, 3), power=100), "size="),
    (dict(at=(0, 0, 3), casts_shadows=True), "size="),
    (dict(at=(0, 0, 3), size=(2, 1), illuminance=1, power=100), "one of"),
    (dict(at=(0, 0, 3), size=(2, 1), strength=-1), "from 0"),
    (dict(direction=(1, 0, 0), angular_size=30), "radians"),
    (dict(at=(0, 0, 3), size=(2, 1), through=P.Square(fill_opacity=1)), "through=.*without a size="),
    (dict(at=(0, 0, 3), size=(2, 1), behind=P.Square(fill_opacity=1)), "behind=.*without a size="),
    (dict(at=(0, 0, 3), size=(2, 1), away=1), "away="),
    (dict(at=(0, 0, 3), size=(2, 1), soft=.1), "size= says"),
    (dict(radius=.1), "stands at a place"), (dict(angle=1), "stands at a place"),
    (dict(direction=(1, 0, 0), radius=.1), "angular_size="), (dict(direction=(1, 0, 0), angle=1), "held to a cone"),
    (dict(at=(0, 0, 3), radius=.1, size=(2, 1)), "is a panel"), (dict(at=(0, 0, 3), angle=1, size=(2, 1)), "is a panel"),
    (dict(at=(0, 0, 3), radius=.1, front=1), "third number"), (dict(at=(0, 0, 3), radius=.1, reach=1), "reach="),
    (dict(at=(0, 0, 3), radius=.1, angular_size=1), "radius="), (dict(at=(0, 0, 3), radius=.1, soft=.1), "say angle= too"),
    (dict(at=(0, 0, 3), radius=-.1), "from 0"), (dict(at=(0, 0, 3), angle=30), "in radians"), (dict(at=(0, 0, 3), angle=0), "in radians"),
    (dict(at=(0, 0, 3), angle=1, soft=2), "from 0 to 1"), (dict(at=(0, 0, 3), radius=.1, stands_in=(0, 0, 3)), "its bulb or its shade"),
    (dict(at=(0, 0, 3), size=(2, 1), stands_in=None), "small ball"), (dict(at=(0, 0, 3), stands_in=None), "small ball"),
])
def test_words_that_contradict_each_other_are_refused_at_the_line(words, match) -> None:
    with pytest.raises(ValueError, match=match):
        P.Lamp(**words)


def test_words_that_no_lamp_has_are_refused_by_name() -> None:
    for word in ("picture", "spread"):
        with pytest.raises(TypeError, match=f"unexpected keyword argument '{word}'"):
            P.Lamp((0, 0, 3), size=(2, 1), **{word: .1})


def test_a_word_of_another_lamp_is_refused_where_it_is_set() -> None:
    sun, panel, candle = P.Lamp(direction=(1, 0, 0)), P.Lamp((0, 0, 3), size=(2, 1)), P.Lamp((0, 0))
    for lamp, name, value, match in ((sun, "aim", (0, 0, 0), "direction"), (sun, "size", (1, 1), "angular_size"), (sun, "front", 1, "at a place"),
                                     (panel, "direction", (1, 0, 0), "aim_at"), (panel, "front", 1, "how far"), (panel, "angular_size", .1, "size"),
                                     (candle, "aim", (0, 0, 0), "size="), (candle, "size", (1, 1), "size="), (candle, "power", 5, "size="),
                                     (sun, "power", 5, "illuminance"), (panel, "radius", .1, "size="), (sun, "angle", 1, "cone"),
                                     (candle, "radius", .1, "say radius= where"), (P.Lamp((0, 0, 3), radius=.1), "size", 1, "is a panel")):
        with pytest.raises((ValueError, NotImplementedError), match=match):
            setattr(lamp, name, value)
    with pytest.raises((ValueError, NotImplementedError), match="direction"):
        sun.aim_at((0, 0, 0))


# -- a small ball of light -------------------------------------------------------------------------------------------------
def test_a_ball_and_a_cone_are_what_their_words_say(film) -> None:
    f = film(scene_of(P.Box(), P.Lamp((-3, -4, 5), radius=.1), P.Lamp((0, 0, 4), angle=.5, aim=(3, 0, 0)), P.Lamp((0, 0, 4), radius=.2, angle=1, soft=.6)))
    ball, spot, soft = f.lights()
    assert {x.kind for x in (ball, spot, soft)} == {BALL}
    close((ball.radius, ball.angle), (.1, 2 * math.pi)), close(ball.at, (-3, -4, 5)), close(ball.color, WHITE)
    close((spot.radius, spot.angle, spot.soft), (.05, .5, .2)), close(spot.way, (.6, 0, -.8))
    close((soft.radius, soft.angle, soft.soft), (.2, 1, .6))
    for lamp in (ball, spot, soft):
        assert lamp.casts


@pytest.mark.parametrize("words", [dict(radius=.05), dict(radius=.4), dict(angle=.3), dict(angle=1.5, soft=1), dict(radius=.1, angle=.8)])
def test_a_ball_gives_what_it_is_aimed_at_as_much_as_a_panel_does(film, words) -> None:
    f = film(scene_of(P.Box(.01, .01, .01), P.Lamp((-3, -4, 5), aim=(1, 0, 0), **words)))
    lamp = f.light()
    close(lamp.power / (4 * math.pi * 57), ONE, 1e-4)  # and so a cone of any width
    f = film(scene_of(P.Box(), P.Lamp((0, 0, 5), aim=(0, 0, 1), power=700, **words), P.Lamp((0, 0, 5), aim=(0, 0, 1), illuminance=9, **words)))
    close([x.power for x in f.lights()], (700, 9 * 4 * math.pi * 16), 1e-2)


def test_a_ball_amid_what_is_seen_is_not_measured_at_no_distance(film) -> None:
    s = scene_of(P.Box(4, 4, .1), P.Lamp((0, 0, 0), radius=.05))
    lamp = film(s).light()
    assert lamp.power > 4 * math.pi * ONE
    s = scene_of(P.Box(4, 4, .1), P.Lamp((0, 0, 0), angle=1))
    with pytest.raises(SceneInvalid, match="place it before that"):
        s.to_wire()


def test_a_balls_numbers_are_its_own_and_move(film) -> None:
    lamp = P.Lamp((0, 0, 5), radius=.1, angle=1, aim=(0, 0, 0))
    assert lamp.angle.base == 1 and lamp.soft.base == .2 and lamp.size is None and P.Lamp((0, 0, 5), size=1).radius is None
    lamp.radius, lamp.angle = .2, .5
    s = scene_of(P.Box(.1, .1, .1), lamp)
    s.play(lamp.animate(rate_func=linear, run_time=1).set(radius=.4, angle=1.5, soft=.6))
    s.play(lamp.angle.animate(rate_func=linear, run_time=1).set_value(.5))
    f = film(s)
    for frame, want in (0, (.2, .5, .2)), (2, (.3, 1, .4)), (4, (.4, 1.5, .6)), (6, (.4, 1, .6)):
        x = f.light(frame)
        close((x.radius, x.angle, x.soft), want, 1e-5), close(x.power, f.light().power, 1e-3)


def test_a_ball_grows_with_what_holds_it_and_is_the_size_it_says(film) -> None:
    lamp = P.Lamp((0, 0, 5), radius=.1, aim=(0, 0, 0))
    lamp.scale(3)
    s = scene_of(P.Box(.1, .1, .1), lamp)
    s.wait(.5)
    lamp.radius = .2
    s.wait(.5)
    f = film(s)
    close(f.light(0).radius, .3), close(f.light(3).radius, .2)
    group = P.Group(P.Box(.1, .1, .1), P.Lamp((0, 0, 1), radius=.1, aim=(0, 0, 0)))
    group.scale(2, about_point=(0, 0, 0))
    close(film(scene_of(group)).light().radius, .2)


def stands(scene):
    """The key of what each lamp of a package stands in."""
    c = package(scene.to_wire())
    out = []
    for n in map(c.Nodes, range(c.NodesLength())):
        if n.KindType() == fb.NodeKind.Light:
            t = fb.Light()
            t.Init(n.Kind().Bytes, n.Kind().Pos)
            if t.Kind() == BALL:
                out.append(None if t.StandsIn() == 0xFFFFFFFF else c.Nodes(t.StandsIn()).Key())
    return out


def test_a_ball_stands_in_what_it_is_placed_at_and_follows_it(film) -> None:
    bulb, shade = P.Sphere(radius=.1, key="bulb").move_to((0, 0, 2)), P.Box(.4, .4, .4, key="shade").move_to((0, 0, 2))
    lamp = P.Lamp(bulb, radius=.03)
    assert lamp.stands_in is bulb
    s = scene_of(P.Box(), bulb, shade, lamp)
    assert stands(s) == [b"bulb"]
    s.play(bulb.animate(run_time=1).shift((1, 0, 0)))
    f = film(s)
    close(f.light(0).at, (0, 0, 2)), close(f.light(4).at, (1, 0, 2))

    def made(shown=True, **words):
        bulb, shade = P.Sphere(radius=.1, key="bulb"), P.Box(.4, .4, .4, key="shade")
        words = {k: shade if v == "shade" else v for k, v in words.items()}
        return scene_of(P.Box(), *[bulb] * shown, shade, P.Lamp(bulb, radius=.03, aim=(0, 0, -2), **words))

    assert stands(made(stands_in="shade")) == [b"shade"] and stands(made(stands_in=None)) == [None] and stands(made(casts_shadows=False)) == [None]
    assert stands(made(shown=False)) == [None]  # placed at what is not in the scene, it stands in nothing that is
    with pytest.raises(DiagnosticError, match="what a lamp stands in"):
        made(stands_in=P.Box()).to_wire()


def test_a_copied_ball_stands_in_the_copy() -> None:
    bulb = P.Sphere(radius=.1)
    set_ = P.Group(bulb, P.Lamp(bulb, radius=.03))
    other = set_.copy().shift((2, 0, 0))
    assert other[1].stands_in is other[0] and set_[1].stands_in is bulb


def test_a_ball_lights_a_drawing_too(film) -> None:
    fox = P.Square(fill_opacity=1)
    lamp = P.Lamp((2, 1, 3), radius=.1, power=500)
    fox.set_light(lamp)
    scene_of(fox).to_wire()


# -- how strong it is ------------------------------------------------------------------------------------------------------
@pytest.mark.parametrize("size, at", [((2, 1), (-3, -4, 5)), ((8, 6), (0, -1, 2)), (.3, (0, 0, 9))])
def test_one_is_four_lux_on_what_it_is_aimed_at(film, size, at) -> None:
    f = film(scene_of(P.Box(.01, .01, .01), P.Lamp(at, size=size, aim=(1, 0, 0))))
    close(f.light().lux((1, 0, 0)), ONE, 2e-2)


def test_unaimed_it_shines_at_the_middle_of_what_the_camera_first_sees(film) -> None:
    left, right = P.Box().move_to((-3, 0, 0)), P.Box().move_to((3, 0, 2))
    s = scene_of(left, right, P.Lamp((0, -6, 6), size=(2, 1)))
    s.play(right.animate(run_time=1).shift((0, 0, 3)))
    f = film(s)
    middle = np.array((0, 0, 1))
    for frame in (0, 3):
        light = f.light(frame)
        close(light.way, (middle - light.at) / np.linalg.norm(middle - light.at)), close(light.lux(middle), ONE, 2e-2)


def test_said_in_units(film) -> None:
    f = film(scene_of(P.Box(), P.Lamp((0, -6, 6), size=(2, 1), power=800), P.Lamp((4, -6, 6), size=(2, 1), aim=(0, 0, 1), illuminance=10),
                      P.Lamp(direction=(0, 0, 1), illuminance=30)))
    a, b, sun = f.lights()
    close(a.power, 800), close(b.lux((0, 0, 1)), 10, 2e-2), close(sun.illuminance, 30)


def test_its_strength_is_a_share_of_what_it_is_made_in(film) -> None:
    kinds = dict(power=800), dict(illuminance=10), {}
    lamps = [P.Lamp((k, -6, 6), size=(2, 1), aim=(0, 0, 0), strength=.5, **made) for k, made in enumerate(kinds)]
    sun, later = P.Lamp(direction=(0, 0, 1), illuminance=30), P.Lamp(direction=(0, 0, 1), strength=.5)
    assert all(x.strength.base == .5 for x in (*lamps, later)) and sun.strength.base == 1 and sun.illuminance.base == 30
    later.illuminance = 20  # its strength stays
    lamps[0].set(power=600, strength=.25)
    slow = lamps[1].copy()
    slow.strength = P.stops({0: 0, 1: 1})
    s = scene_of(P.Box(), *lamps, sun, later, slow)
    s.play(*(x.animate(rate_func=linear).set(strength=0) for x in (*lamps, sun)))
    sun.strength = 2
    s.play(lamps[0].animate(rate_func=linear).set(power=1200, strength=1))
    s.wait(.25)
    for lamp, unit in ((lamps[2], "power"), (lamps[0], "illuminance")):
        for told in (lamp, lamp.animate):
            with pytest.raises(NotImplementedError, match="film holds that.*strength="):
                told.set(**{unit: 5})
    f = film(s)
    shines = lambda frame: [x.illuminance if x.kind == SUN else x.power if k == 0 else x.lux((0, 0, 0)) for k, x in enumerate(f.lights(frame))]  # noqa: E731
    close(shines(0), (150, 5, ONE / 2, 30, 10, 0), 2e-2), close(shines(2), (75, 2.5, ONE / 4, 15, 10, 5), 2e-2)
    close(shines(4), (0, 0, 0, 60, 10, 10), 5e-2), close(shines(8), (1200, 0, 0, 60, 10, 10), 5e-2)


def test_drawings_alone_know_the_units_too(film) -> None:
    """A lux is the same share of a well exposed picture on a drawing as on a solid."""
    lamps = P.Lamp(direction=(1, 0, 1), illuminance=8, strength=.5), P.Lamp((0, 0, 4), size=(1, 1), aim=(0, 0, 0), illuminance=8)
    f = film(scene_of(*(P.Circle(1, color=P.RED, fill_opacity=1).set_light(x) for x in lamps)))
    forms = [str(n["id"]) for n in f.ev.nodes if n["kind"]["type"] == "FormLamp"]
    close(sorted(float.fromhex(f.ev.frames[0][k]["properties"]["light_gain"][0]) for k in forms), (4 / ONE, 8 / ONE))


def test_it_is_a_power_from_then_on(film) -> None:
    lamp = P.Lamp((0, 0, 4), size=(1, 1), aim=(0, 0, 0))
    s = scene_of(P.Box(.01, .01, .01), lamp)
    s.play(lamp.animate(rate_func=linear).shift((0, 0, 4)))
    s.play(lamp.animate(rate_func=linear).set(strength=.5))
    f = film(s)
    first = f.light(0)
    close(first.lux((0, 0, 0)), ONE, 2e-2)
    close(f.light(3).power, first.power), close(f.light(3).at, (0, 0, 7))
    assert f.light(3).lux((0, 0, 0)) < ONE * .4
    close(f.light(6).power, first.power * .75), close(f.light(7).power, first.power * .625)


def test_one_lamp_says_nothing_of_another(film) -> None:
    """Each is measured by itself."""
    key = lambda: P.Lamp((-3, -4, 5), size=(2, 1), aim=(0, 0, 0))  # noqa: E731
    alone = film(scene_of(P.Box(), key())).light()
    both = film(scene_of(P.Box(), key(), P.Lamp((3, -4, 5), size=(2, 1), aim=(0, 0, 0), strength=3))).lights()
    close(both[0].power, alone.power), close(both[1].lux((0, 0, 0)), 3 * ONE, 6e-2)


# -- its numbers are its own -----------------------------------------------------------------------------------------------
def test_a_window_far_away_has_a_width_and_a_height(film) -> None:
    f = film(scene_of(P.Box(), P.Lamp(direction=(0, 0, 1), angular_size=(17 * P.DEGREES, 25 * P.DEGREES))))
    far, = f.lights(0)
    close((f64(far.node["kind"]["value"]["width"]), f64(far.node["kind"]["value"]["height"])), np.radians((17, 25)))
    with pytest.raises(ValueError, match="window far away"):
        P.Lamp(direction=(0, 0, 1), angular_size=(.3, 0))


def test_every_number_is_said_in_each_way(film) -> None:
    from palladion import expr as X

    lamp = P.Lamp((0, 0, 4), size=(1, 1), aim=(0, 0, 0))
    lamp.set(strength=2, size=(2, 1), aim=(1, 0, 0))
    lamp.strength = 3
    sun = P.Lamp(direction=(0, 0, 1), angular_size=.02)
    sun.direction, sun.angular_size = (0, 1, 1), .05
    sun.set(strength=.5 + .25 * X.sin(np.pi / 2 * X.time()))
    s = scene_of(P.Box(), lamp, sun)
    s.play(lamp.animate(rate_func=linear).set(size=(4, 3), strength=1, aim=(0, 0, 1)), sun.animate(rate_func=linear).set(direction=(1, 0, 0)))
    lamp.size = 2
    lamp.set(aim=(0, 0, 0))
    s.wait(.5)
    f = film(s)
    panel, far = f.lights(0)
    close(panel.lux((1, 0, 0)), 3 * ONE, 6e-2), close(panel.size, (2, 1)), close(far.angular_size, .05)
    close(far.way, np.array((0, -1, -1)) / math.sqrt(2)), close(far.illuminance, ONE / 2)
    mid, far = f.lights(2)
    close(mid.size, (3, 2)), close(mid.power, panel.power * 2 / 3), close(mid.way, np.array((.5, 0, .5 - 4)) / math.hypot(.5, 3.5))
    close(far.illuminance, ONE * (.5 + .25 * math.sin(np.pi / 4))), close(far.way, -np.array((.5, .5, .5)) / math.sqrt(.75))
    last = f.lights(5)[0]
    close(last.size, (2, 2)), close(last.way, (0, 0, -1)), close(last.power, panel.power / 3)


def test_its_strength_is_a_tracker_as_well(film) -> None:
    lamp = P.Lamp((0, 0, 4), size=(1, 1), aim=(0, 0, 0))
    lamp.strength += 1
    s = scene_of(P.Box(), lamp)
    s.play(lamp.strength.animate(rate_func=linear).set_value(4))
    lamp.strength += 2
    lamp.strength *= 2
    s.wait(.5)
    f = film(s)
    close([f.light(k).lux((0, 0, 0)) for k in (0, 2, 5)], (2 * ONE, 3 * ONE, 12 * ONE), .3)


def test_what_a_lamp_says_is_read_back() -> None:
    lamp = P.Lamp((-3, -4, 5), size=(2, 1), aim=(1, 2, 3), casts_shadows=False)
    close(lamp.get_center(), (-3, -4, 5))
    s = scene_of(P.Box(), lamp)
    assert lamp.strength.base == 1 and lamp.power is None and lamp.illuminance is None and lamp.casts_shadows is False
    s.play(lamp.animate.shift((0, 0, 2)).set(strength=3))
    close(lamp.get_center(), (-3, -4, 7))
    assert P.Lamp(direction=(1, 0, 0)).casts_shadows is True and P.Lamp((0, 0)).casts_shadows is None


def test_what_holds_for_the_whole_film_is_not_animated() -> None:
    sun = P.Lamp(direction=(0, 0, 1))
    s = scene_of(P.Box(), sun)
    for name, value in (("angular_size", .1), ("casts_shadows", True)):
        with pytest.raises(NotImplementedError, match=f"{name}.*whole film"):
            sun.animate.set(**{name: value})
    s.wait(1)
    with pytest.raises(NotImplementedError, match="whole film"):
        sun.angular_size = .1
    with pytest.raises((ValueError, NotImplementedError), match="strength="):
        sun.animate.set(illuminance=5)


def test_it_casts_shadows_unless_it_says_not_to(film) -> None:
    for where in (dict(direction=(0, 0, 1)), dict(at=(0, 0, 5), size=(1, 1), aim=(0, 0, 0))):
        lamps = [P.Lamp(**where, casts_shadows=c) for c in (None, True, False)]
        later = P.Lamp(**where)
        later.casts_shadows = False
        assert [x.casts for x in film(scene_of(P.Box(), *lamps, later, later.copy())).lights()] == [True, True, False, False, False]
        with pytest.raises(ValueError, match="True or False"):
            P.Lamp(**where, casts_shadows="soft")


def test_what_glints_of_it_and_what_does_not_are_numbers_that_move() -> None:
    plain, fill = P.Lamp((-3, -4, 5), size=2), P.Lamp(direction=(1, 0, 1), specular=0)
    assert (plain.specular.base, plain.diffuse.base, fill.specular.base) == (1, 1, 0)
    scene = P.Scene()
    scene.add(P.Sphere(), plain, fill)
    scene.play(plain.animate.set(diffuse=0), run_time=1)
    comp = package(scene.to_wire())
    words = {fb.PropertyId.LightDiffuse, fb.PropertyId.LightSpecular}
    stated = [p.Id() for i in range(comp.NodesLength()) for n in [comp.Nodes(i)] for p in map(n.Properties, range(n.PropertiesLength())) if p.Id() in words]
    moved = {t.Property() for t in map(comp.Tracks, range(comp.TracksLength()))} & words
    assert stated.count(fb.PropertyId.LightSpecular) == 1 and moved <= words and (moved or fb.PropertyId.LightDiffuse in stated)
    with pytest.raises(ValueError, match="size="):
        P.Lamp((0, 0), specular=0)


def test_its_strength_counts_once_beside_that_of_a_light(film) -> None:
    """`Light` has a `strength` of its own, which the light that a lamp makes leaves alone."""
    sun, plain = P.Lamp(direction=(1, 0, 1), illuminance=6, strength=.5), N.Light(kind="directional", key="plain", casts_shadows=False)
    plain.illuminance, plain.strength = 6, .5
    s = scene_of(P.Box(), sun, P.Mobject(plain))
    s.play(sun.strength.animate(rate_func=linear).set_value(1), plain.strength.animate(rate_func=linear).set_value(1))
    s.wait(.5)
    f = film(s)
    for frame, lux in ((0, 3), (2, 4.5), (5, 6)):
        close([x.illuminance for x in f.lights(frame)], (lux, lux))


@pytest.mark.parametrize("fill, said", [(None, 1), (.3, .3), (0, None)])
def test_lamps_alone_have_the_light_that_things_send_on(film, fill, said) -> None:
    s = P.Scene(fps=4, fill_light=fill)
    s.add(P.Box(), P.Lamp(direction=(1, 0, 1)), P.Lamp((0, 0, 5), size=1))
    close([x.illuminance for x in film(s).lights(0, FILL)], [] if said is None else [said])


def test_a_lamp_for_some_things_names_them() -> None:
    scene, ball, floor = P.Scene(), P.Sphere(), P.Box(9, 9, .1)
    group = P.Group(ball, P.Box())
    scene.add(floor, group, P.Lamp((-3, -4, 5), size=2, only=group), P.Lamp(direction=(1, 0, 1), exclude=[floor]))
    comp = package(scene.to_wire())
    lamps = []
    for i in range(comp.NodesLength()):
        if comp.Nodes(i).KindType() == fb.NodeKind.Light:
            light = fb.Light()
            light.Init(comp.Nodes(i).Kind().Bytes, comp.Nodes(i).Kind().Pos)
            if light.Kind() != FILL:
                lamps.append((light.Lights().OnlyLength(), light.Lights().ButLength()))
    assert lamps == [(2, 0), (0, 1)]
    with pytest.raises(ValueError, match="one of them"):
        P.Lamp((0, 0, 3), size=1, only=ball, exclude=floor)
    with pytest.raises(ValueError, match="a thing of the scene"):
        P.Lamp((0, 0, 3), size=1, only="ball")
    with pytest.raises(SceneInvalid, match="lights"):
        lone = P.Scene()
        lone.add(P.Sphere(), P.Lamp((0, 0, 3), size=1, only=P.Box()))
        lone.to_wire()


def test_a_copied_lamp_lights_what_was_copied_with_it() -> None:
    ball, floor = P.Sphere(key="ball"), P.Box(9, 9, .1, key="floor")
    lamp = P.Lamp((-3, -4, 5), size=2, only=[ball, floor])
    group = P.Group(ball, lamp)
    twin, alone = group.copy(), lamp.copy()
    assert twin[1].only == (twin[0], floor) and alone.only == lamp.only == (ball, floor)
    s = scene_of(floor, group, twin, alone)
    s.to_wire()
    ball, floor, late = P.Sphere(), P.Box(9, 9, .1), P.Scene(fps=4)  # what a frame doesn't hold yet is no reason to refuse it
    late.add(floor, P.Lamp((-3, -4, 5), size=2, only=ball), P.Lamp(direction=(1, 0, 1), exclude=ball))
    late.wait(1)
    late.play(P.FadeIn(ball))
    for at in (0, Fraction(3, 2)):
        late.to_wire(at=at)


def test_its_colour_is_a_colour_like_any(film) -> None:
    lamp = P.Lamp((0, 0, 4), size=(1, 1), color="#ff8040")
    s = scene_of(P.Box(), lamp)
    s.play(lamp.animate(rate_func=linear).set_color("#4080ff"))
    s.wait(.25)
    f = film(s)
    rgb = lambda h: np.array([lighting_linear(int(h[k:k + 2], 16) / 255) for k in (1, 3, 5)])  # noqa: E731
    close(f.light(0).color, rgb("#ff8040"))
    close(f.light(4).color, rgb("#4080ff"))


def lighting_linear(c: float) -> float:
    return c / 12.92 if c <= .04045 else ((c + .055) / 1.055) ** 2.4


# -- what it is aimed at ---------------------------------------------------------------------------------------------------
def test_it_follows_the_object_it_is_aimed_at(film) -> None:
    ball = P.Sphere(radius=.2).move_to((1, 0, 0))
    lamp = P.Lamp((0, -5, 3), size=(1, 1), aim=ball)
    s = scene_of(ball, lamp)
    s.play(ball.animate(rate_func=linear).move_to((-3, 2, 1)))
    f = film(s)
    close(f.light(0).lux((1, 0, 0)), ONE, 2e-2)
    for frame, at in ((0, (1, 0, 0)), (2, (-1, 1, .5))):
        light = f.light(frame)
        close(light.way, (np.array(at) - light.at) / np.linalg.norm(np.array(at) - light.at)), close(light.across[2], 0)
    close(f.light(2).power, f.light(0).power)


def test_aim_at_plain_animated_after_a_play_and_always(film) -> None:
    a, b = P.Box().move_to((3, 0, 0)), P.Sphere(radius=.3).move_to((-3, 0, 0))
    lamp = P.Lamp((0, -5, 3), size=(1, 1)).aim_at(a)
    s = scene_of(a, b, lamp)
    s.play(lamp.animate(rate_func=linear).aim_at(b))
    s.play(b.animate(rate_func=linear).shift((0, 0, 2)))  # it was turned to where it stood
    lamp.aim_at(b)  # and goes by it from this line on
    s.play(b.animate(rate_func=linear).shift((0, 0, 2)))
    f = film(s)
    for frame, at in ((0, (3, 0, 0)), (2, (0, 0, 0)), (6, (-3, 0, 0)), (8, (-3, 0, 2)), (10, (-3, 0, 3))):
        light = f.light(frame)
        close(light.way, (np.array(at) - light.at) / np.linalg.norm(np.array(at) - light.at))
    b, lamp = P.Sphere(radius=.3).move_to((-3, 0, 0)), P.Lamp((0, -5, 3), size=(1, 1))
    lamp.always.aim_at(b)
    s = scene_of(b, lamp)
    s.play(b.animate(rate_func=linear).shift((4, 0, 0)))
    light = film(s).light(2)
    close(light.way, (np.array((-1, 0, 0)) - light.at) / np.linalg.norm(np.array((-1, 0, 0)) - light.at))


def test_straight_down_and_at_itself(film) -> None:
    close(film(scene_of(P.Box(), P.Lamp((0, 0, 4), size=(2, 1), aim=(0, 0, 0)))).light().way, (0, 0, -1))
    line = here() + 1
    s = scene_of(P.Box(), P.Lamp((0, 0, 4), size=(2, 1), aim=(0, 0, 4)))
    with pytest.raises(SceneInvalid, match="stands at the point") as e:
        s.to_wire()
    assert e.value.line == line


# -- what every object goes through ----------------------------------------------------------------------------------------
def test_a_parent_that_moves_and_turns_takes_it_along(film) -> None:
    lamp, sun, box = P.Lamp((2, 0, 1), size=(2, 1), aim=(0, 0, 0)), P.Lamp(direction=(1, 0, 0)), P.Box(.5, .5, .5)
    g = P.Group(lamp, sun, box)
    s = scene_of(g)
    s.play(g.animate(rate_func=linear).rotate(np.pi / 2, axis=P.OUT, about_point=P.ORIGIN))
    s.play(g.animate(rate_func=linear).shift((0, 0, 1)))
    g.scale(2, about_point=(0, 0, 0))
    s.wait(.5)
    f = film(s)
    for frame, at, way in ((0, (2, 0, 1), (-1, 0, 0)), (2, (math.sqrt(2), math.sqrt(2), 1), (-1, -1, 0)), (6, (0, 2, 1.5), (0, -1, 0)),
                           (9, (0, 4, 4), (0, -1, 0))):
        panel, far = f.lights(frame)
        close(panel.at, at), close(panel.way, -np.array(at) / np.linalg.norm(at)), close(panel.across[2], 0)
        close(far.way, np.array(way) / np.linalg.norm(way))
    close(panel.size, (4, 2))


def round_the(up: int, turn: float, high: float) -> np.ndarray:
    """A direction by how far round an axis it is turned and how high it is, in degrees."""
    a, b = math.radians(turn), math.radians(high)
    out = np.zeros(3)
    out[up], out[(up + 1) % 3], out[(up + 2) % 3] = math.sin(b), math.cos(b) * math.cos(a), math.cos(b) * math.sin(a)
    return out


def test_a_sun_goes_round_and_never_through_the_middle(film) -> None:
    """The world is up where z is; and it goes on from wherever it is."""
    sun = P.Lamp(direction=round_the(2, 170, 20)).rotate(.4, axis=P.RIGHT)
    sun.direction = 2 * round_the(2, 170, 20)
    s = scene_of(P.Box(), sun)
    s.play(sun.direction.animate(rate_func=linear).set_value(round_the(2, -150, 60)))  # 40 degrees on, past half way round
    s.play(sun.animate(rate_func=linear).set(direction=(1, 0, 0)))  # straight
    s.play(sun.animate(run_time=.25).set(direction=(0, 0, 3)))
    s.play(sun.direction.animate(rate_func=linear).set_value(round_the(2, 30, 0)))  # straight above it is turned as where it goes
    twin = sun.copy()
    s.play(P.FadeIn(twin, run_time=.25))
    s.play(twin.direction.animate(rate_func=linear).set_value(round_the(2, 50, 0)))
    f = film(s)
    way = lambda frame: -f.lights(frame)[0].way  # noqa: E731
    for frame, turn, high in ((0, 170, 20), (1, 180, 30), (2, 190, 40), (3, 200, 50), (11, 30, 45), (13, 30, 0)):
        close(way(frame), round_the(2, turn, high), 1e-5)
    a, b = round_the(2, -150, 60), np.array((1, 0, 0))
    close(way(4), a, 1e-5), close(way(6), (a + b) / np.linalg.norm(a + b), 1e-5), close(way(8), b, 1e-5), close(way(9), (0, 0, 1), 1e-5)
    close(way(16), round_the(2, 30, 0), 1e-5), close(-f.lights(16)[1].way, round_the(2, 40, 0), 1e-5)


def test_a_sun_over_a_picture_goes_round_what_is_up_there(film) -> None:
    follows = P.ValueTracker(.5)
    fox, sun = P.Circle(1, color=P.RED, fill_opacity=1), P.Lamp(direction=(follows.value, .5, -1))
    s = scene_of(fox.set_light(sun))
    s.play(sun.direction.animate(rate_func=linear).set_value((-.5, .5, -1)))  # past behind us
    s.wait(.25)
    f = film(s)
    form, = (str(n["id"]) for n in f.ev.nodes if n["kind"]["type"] == "FormLamp")
    for frame, way in ((0, (.5, .5, -1)), (2, (0, .5, -math.sqrt(1.25))), (4, (-.5, .5, -1))):
        close([float.fromhex(v) for v in f.ev.frames[frame][form]["properties"]["translation"]], np.array(way) / math.sqrt(1.5))


def test_what_shapes_light_on_drawings_is_refused_on_solids() -> None:
    pane = lambda: P.Square(fill_opacity=1)  # noqa: E731
    for lamp, match in ((P.Lamp(direction=(0, 0, 1), through=pane()), "through= .*needn't be added"), (P.Lamp(direction=(0, 0, 1), soft=.1), "angular_size=")):
        with pytest.raises(SceneInvalid, match=match):
            scene_of(P.Box(), lamp).to_wire()
    fox = P.Circle(1, color=P.RED, fill_opacity=1)
    assert scene_of(P.Box(), fox.set_light(P.Lamp(direction=(0, 0, 1), through=pane()))).to_wire()  # it lights the drawing alone
    panel, sun = P.Lamp((0, 0, 3), size=1), P.Lamp(direction=(0, 0, 1))
    for word in ("through", "behind", "away", "soft"):
        with pytest.raises(ValueError, match="size=|shape"):
            panel.set(**{word: .1})
        assert getattr(panel, word) is None and getattr(sun, word) is None
    with pytest.raises(NotImplementedError, match="where it is made"):
        sun.through = pane()
    window = P.Lamp(direction=(0, 0, 1), through=pane(), away=2)
    with pytest.raises(NotImplementedError, match="where it is made"):
        window.set(away=1)
    assert window.away == 2
    sun.soft = .1
    s = scene_of(P.Circle(1, color=P.RED, fill_opacity=1).set_light(sun))
    s.play(sun.animate.set(soft=.2))
    assert sun.soft is not None


def test_numbers_turn_a_sun(film) -> None:
    sun = P.Lamp(direction=(1, 0, 1)).rotate(np.pi / 2, axis=P.OUT)
    group = P.Group(P.Lamp(direction=(1, 0, 0)), P.Box()).rotate(np.pi / 2, axis=P.UP)
    a, b = film(scene_of(sun, group)).lights()
    close(a.way, np.array((0, -1, -1)) / math.sqrt(2)), close(b.way, (0, 0, 1))


def test_a_panel_is_turned_by_its_aim() -> None:
    panel = P.Lamp((0, 0, 4), size=(2, 1))
    for turned in (lambda: panel.rotate(.3), lambda: panel.animate.rotate(.3), lambda: P.Rotate(panel, .3), lambda: P.Rotating(panel, axis=P.RIGHT)):
        with pytest.raises(NotImplementedError, match="aim_at"):
            turned()
    P.Rotate(panel, .3, about_point=(0, 0, 0)), P.Rotate(P.Lamp(direction=(1, 0, 0)), .3)


def test_its_light_goes_up_and_down_with_it(film) -> None:
    lamp = P.Lamp((0, 0, 4), size=(1, 1), aim=(0, 0, 0))
    s = scene_of(P.Box(.01, .01, .01))
    s.wait(.5)
    s.play(P.FadeIn(lamp, rate_func=linear))
    s.play(lamp.animate(rate_func=linear).set_opacity(.5))
    s.play(P.FadeOut(lamp, rate_func=linear))
    s.wait(.5)
    f = film(s)
    got = [f.light(k).lux((0, 0, 0)) for k in range(len(f.ev.frames))]
    close(np.array(got) / ONE, [0, 0, 0, .25, .5, .75, 1, .875, .75, .625, .5, .375, .25, .125, 0, 0, 0], 5e-3)


def test_it_comes_on_after_a_play_and_goes(film) -> None:
    """It is measured as it comes on: by where the ball stands then."""
    ball = P.Sphere(radius=.1)
    s = scene_of(ball)
    s.play(ball.animate(rate_func=linear).shift((4, 0, 0)))
    lamp = P.Lamp(size=(1, 1), at=(4, 0, 3), aim=ball)
    s.add(lamp)
    s.play(ball.animate(rate_func=linear).shift((0, 0, -3)))
    s.remove(lamp)
    s.wait(.5)
    f = film(s)
    assert [f.light(k).on for k in range(10)] == [False] * 4 + [True] * 4 + [False] * 2
    close(f.light(4).lux((4, 0, 0)), ONE, 2e-2), close(f.light(6).power, f.light(4).power)


def test_one_carried_about_before_it_comes_on_is_measured_where_it_does(film) -> None:
    ball = P.Sphere(radius=.1).move_to((0, 0, 2))
    lamp = P.Lamp(ball, size=(1, 1), aim=(0, 0, 0))
    s = scene_of(ball)
    s.play(ball.animate.shift((0, 0, 4)))
    s.play(P.FadeIn(lamp))
    s.play(ball.animate.shift((0, 0, 3)))
    f = film(s)
    close(f.light(8).lux((0, 0, 0)), ONE, 2e-2), close(f.light(11).power, f.light(8).power)


def test_one_that_comes_from_elsewhere_is_measured_where_it_was_put(film) -> None:
    lamp = P.Lamp((0, 0, 3), size=(1, 1), aim=(0, 0, 0))
    s = scene_of(P.Box(.01, .01, .01))
    s.play(P.FadeIn(lamp, shift=(0, 0, -3), scale=.5))
    s.play(lamp.animate.shift((0, 0, 3)))
    close(film(s).light(4).lux((0, 0, 0)), ONE, 2e-2)


def test_a_copy_is_a_lamp_of_its_own(film) -> None:
    a = P.Lamp((0, 0, 4), size=(1, 1), aim=(0, 0, 0))
    b = a.copy().shift((0, 3, 0)).set(strength=2)
    s = scene_of(P.Box(.01, .01, .01), a, b)
    s.play(b.animate(rate_func=linear).set(strength=0, aim=(1, 0, 0)))
    f = film(s)
    one, two = f.lights(0)
    close((one.lux((0, 0, 0)), two.lux((0, 0, 0))), (ONE, 2 * ONE), 5e-2), close(two.at, (0, 3, 4))
    one, two = f.lights(2)
    close((one.power, two.power), (f.lights(0)[0].power, f.lights(0)[1].power / 2)), close(one.way, (0, 0, -1))


def test_a_copied_set_is_lit_by_its_own_lamp(film) -> None:
    ball = P.Sphere(radius=.1)
    rig = P.Group(ball, P.Lamp((0, 0, 3), size=(1, 1), aim=ball))
    twin = rig.copy().shift((5, 0, 0))
    f = film(scene_of(rig, twin))
    for light, x in zip(f.lights(), (0, 5), strict=True):
        close(light.at, (x, 0, 3)), close(light.way, (0, 0, -1))


def test_beside_a_thing_and_on_one(film) -> None:
    box = P.Cube(2)
    lamp = P.Lamp((0, 0, 0), size=(.5, .5), aim=box).next_to(box, P.OUT, buff=1)
    carried = P.Lamp(box, size=(.5, .5), aim=(9, 0, 0)).shift((0, 0, 3))
    s = scene_of(box, lamp, carried)
    s.play(box.animate(rate_func=linear).shift((2, 0, 0)))
    f = film(s)
    close(f.lights(0)[0].at, (0, 0, 2), 1e-3), close(f.lights(2)[1].at, (1, 0, 3), 1e-6)


def test_a_frame_built_alone_is_lit_as_in_the_film() -> None:
    ball, sun = P.Sphere(radius=.1), P.Lamp(direction=(0, 0, 1), strength=.5)
    lamp = P.Lamp((0, 0, 3), size=(1, 1), aim=ball)
    s = scene_of(ball, sun)
    s.play(ball.animate.shift((4, 0, 0)))
    s.play(P.FadeIn(P.Group(lamp)))
    s.play(ball.animate.shift((0, 0, -3)))
    for at in (0, Fraction(5, 4), Fraction(5, 2)):
        assert kinds(s, at=Fraction(at)).count(fb.NodeKind.Light) in (2, 3)


def test_its_direction_and_size_are_those_it_lights_with(film) -> None:
    from palladion import expr as X

    panel, sun, mark = P.Lamp((0, 0, 4), size=(2, 1), aim=(0, 0, 0)), P.Lamp(direction=(1, 0, 0)), P.Sphere(radius=.1)
    mark.move_to(sun.direction)
    s = scene_of(mark, panel, sun)
    s.play(sun.animate(rate_func=linear).rotate(np.pi / 2), panel.animate(rate_func=linear).scale(2))
    sun.direction, panel.size = (1, 0, 0), (3, 1)
    s.play(sun.animate(rate_func=linear).rotate(np.pi / 2, axis=P.DOWN).set(direction=(0, 1, 0)), panel.animate(rate_func=linear).set(size=(1, 1)))
    s.wait(.25)
    sun.set(direction=(0, X.sin(P.time()), X.cos(P.time())))
    s.wait(.5)
    f = film(s)
    node, = (str(n["id"]) for n in f.ev.nodes if n["kind"]["type"] == "Surface")
    half = math.sqrt(.5)
    for frame, way, size in ((0, (1, 0, 0), (2, 1)), (2, (half, half, 0), (3, 1.5)), (4, (1, 0, 0), (3, 1)), (6, None, (2, 1)), (8, (0, 1, 0), (1, 1)),
                             (10, (0, math.sin(2.5), math.cos(2.5)), (1, 1))):
        close(f.lights(frame)[0].size, size)
        if way is not None:
            close(f.lights(frame)[1].way, -np.array(way)), close([float.fromhex(v) for v in f.ev.frames[frame][node]["world"]][12:15], way)


def test_a_group_of_lamps_is_sized_about_its_middle_wherever_its_sun_was_put(film) -> None:
    panel, sun = P.Lamp((0, 0, 4), size=(1, 1), aim=(0, 0, 0)), P.Lamp(direction=(1, 0, 1)).shift((0, 0, -2))
    s = scene_of(P.Box(), panel, sun)
    s.wait(.25)
    P.Group(panel, sun).scale(2)
    s.wait(.25)
    for _ in range(2):  # a second package of the scene has it so too
        close(film(s).lights(1)[0].at, (0, 0, 7), 1e-4)


def test_a_sun_that_is_shrunk_to_nothing_shines_from_where_it_did(film) -> None:
    ball, sun = P.Sphere(), P.Lamp(direction=(1, 0, 1))
    s = scene_of(P.Box(9, 9, .1))
    s.play(P.GrowFromCenter(P.Group(ball, sun), rate_func=linear))
    f = film(s)
    close([f.light(k).way for k in range(4)], [(-math.sqrt(.5), 0, -math.sqrt(.5))] * 4)


def test_a_lamp_in_a_layer_goes_as_it_does(film) -> None:
    room = P.Layer(P.Lamp((0, 0, 4), size=(2, 1), aim=(0, 0, 0)))
    s = scene_of(P.Box(.1, .1, .1), room)
    s.play(room.animate(rate_func=linear).rotate(np.pi / 2, axis=P.RIGHT, about_point=P.ORIGIN))
    s.play(P.FadeOut(room, rate_func=linear))
    f = film(s)
    close(f.light(2).at, (0, -4 / math.sqrt(2), 4 / math.sqrt(2))), close(f.light(4).at, (0, -4, 0)), close(f.light(4).way, (0, 1, 0))
    close([f.light(k).lux((0, 0, 0)) for k in (0, 4, 6)], (ONE, ONE, ONE / 2), 2e-2)


def test_a_lamp_does_not_turn_into_another() -> None:
    for turn in (P.Transform, P.ReplacementTransform):
        a, b = (P.Lamp((x, 0, 4), size=(1, 1), aim=(0, 0, 0)) for x in (0, 3))
        s = scene_of(P.Box(), a)
        line = here() + 1
        s.play(turn(a, b))
        with pytest.raises(SceneInvalid, match="FadeTransform") as e:
            s.to_wire()
        assert e.value.line == line


def test_a_lamp_fades_into_another(film) -> None:
    first, panel = (P.Lamp((x, 0, 4), size=(1, 1), aim=(0, 0, 0), strength=much) for x, much in ((-3, 1), (3, 2)))
    sun, s = P.Lamp(direction=(1, 0, 1)), scene_of(P.Box(.1, .1, .1), first)
    s.play(P.FadeTransform(first, panel, rate_func=linear))
    s.play(P.FadeTransform(panel, sun, rate_func=linear))
    s.wait(.5)
    f = film(s)
    lux = [sum(lamp.lux((0, 0, 0)) for lamp in f.lights(k)) for k in range(10)]
    close((lux[0], lux[4], lux[8]), (ONE, 2 * ONE, ONE), 2e-2)
    assert min(lux) > .9 * ONE, lux


def test_a_panel_has_a_place_in_the_world_and_no_distance() -> None:
    with pytest.raises(NotImplementedError, match="3D world"):
        P.Lamp((0, 0, 4), size=(1, 1)).at_distance(40)


# -- the scene's light -----------------------------------------------------------------------------------------------------
def test_it_takes_the_place_of_the_default_lamps(film) -> None:
    assert len(film(scene_of(P.Box())).lights()) == len(default_light.SETS[default_light.DEFAULT].lamps) > 1
    f = film(scene_of(P.Box(), P.Lamp(direction=(0, 0, 1))))
    assert len(f.lights()) == 1 and len(f.lights(0, FILL)) == 1
    s = P.Scene(fps=4, fill_light=0)
    s.add(P.Box(), P.Lamp(direction=(0, 0, 1)))
    assert not film(s).lights(0, FILL)


def test_a_scene_with_the_packages_own_light_is_as_it_was(film) -> None:
    f = film(scene_of(P.Box(), P.Mobject(core.Light(kind="directional")), P.Lamp(direction=(0, 0, 1))))
    assert len(f.lights()) == 2 and not f.lights(0, FILL)


def test_a_sky_beside_it_needs_no_fill(film) -> None:
    f = film(scene_of(P.Box(), P.Mobject(core.Light(kind="environment", color=(.2, .2, .2))), P.Lamp(direction=(0, 0, 1))))
    assert not f.lights(0, FILL)


def test_no_drawing_is_written_for_it() -> None:
    ball = P.Sphere(radius=.1)
    lamp = P.Lamp((0, 0, 3), size=(1, 1), aim=ball)
    s = scene_of(ball, lamp, P.Lamp(direction=(0, 0, 1)))
    s.play(lamp.animate.shift((1, 0, 0)), ball.animate.shift((0, 0, 1)))
    s.play(P.FadeOut(lamp))
    assert not {fb.NodeKind.Path2D, fb.NodeKind.FormLamp, fb.NodeKind.Form} & set(kinds(s))
    assert s.to_wire() == s.to_wire()


def test_drawings_alone_have_no_light_of_the_worlds() -> None:
    for lamp in (P.Lamp((2, 1), front=1), P.Lamp(direction=(-1, .5, .3)), P.Lamp((2, 1, 3), size=(1, 1))):
        fox = P.Circle(1, color=P.RED, fill_opacity=1).set_light(lamp)
        assert fb.NodeKind.Light not in kinds(scene_of(fox, lamp))


def test_a_lamp_of_drawings_that_solids_would_need_is_refused() -> None:
    line = here() + 1
    s = scene_of(P.Box(), P.Lamp((1, 2, 3)))
    with pytest.raises(SceneInvalid, match="size=") as e:
        s.to_wire()
    assert e.value.line == line
    fox = P.Circle(1, color=P.RED, fill_opacity=1).set_light(lamp := P.Lamp((1, 2), front=1))
    assert scene_of(P.Box(), fox, lamp).to_wire()  # it lights the drawing


def test_one_among_many_copies_is_refused() -> None:
    ball = P.Sphere(radius=.5)
    s = scene_of(P.Copies(P.Group(ball, P.Lamp((0, 0, 3), size=1, aim=ball)), P.Rows(place=[(-2, 0, 0), (2, 0, 0)])))
    s.wait(.5)
    with pytest.raises(SceneInvalid, match="a lamp for each row"):
        s.to_wire()


def test_one_aimed_at_a_flat_drawing_among_solids_is_refused() -> None:
    dot = P.Square()
    line = here() + 1
    s = scene_of(P.Box(), dot, P.Lamp((1, 2, 3), size=(1, 1), aim=dot))
    with pytest.raises(SceneInvalid, match="flat") as e:
        s.to_wire()
    assert e.value.line == line


def test_one_lamp_lights_both(film) -> None:
    fox = P.Circle(1, color=P.RED, fill_opacity=1).fix_in_frame()
    lamp = P.Lamp((-3, -4, 5), size=(2, 1), aim=(0, 0, 0))
    s = P.Scene(fps=4, camera=P.Camera(azimuth=-np.pi / 2, elevation=0.0))
    s.add(P.Box(), fox.set_light(lamp), lamp)
    s.play(lamp.animate(rate_func=linear).shift((4, 0, 0)).set(strength=.5))
    f = film(s)
    assert f.light().kind == RECTANGLE
    form, = (n for n in f.ev.nodes if n["kind"]["type"] == "FormLamp")
    for frame, x, gain in ((0, -3, 1), (2, -1, .75)):
        now = f.ev.frames[frame][str(form["id"])]
        w = [float.fromhex(v) for v in now["world"]][12:15]
        close(w, (x, 5, 4), 1e-6), close(float.fromhex(now["properties"]["light_gain"][0]), gain)


def test_a_sun_lights_both(film) -> None:
    fox = P.Circle(1, color=P.RED, fill_opacity=1).fix_in_frame()
    sun = P.Lamp(direction=(-3, -4, 5))
    s = P.Scene(fps=4, camera=P.Camera(azimuth=-np.pi / 2, elevation=0.0))
    s.add(P.Box(), fox.set_light(sun), sun)
    f = film(s)
    form, = (n for n in f.ev.nodes if n["kind"]["type"] == "FormLamp")
    now = f.ev.frames[0][str(form["id"])]
    close([float.fromhex(v) for v in now["properties"]["translation"]], np.array((-3, 5, 4)) / math.sqrt(50)), close(f.light().color, WHITE)


# -- seen in a thing -------------------------------------------------------------------------------------------------------
def mirrored(film, frame: int, light: Light, spot, normal) -> None:
    """The way from the lamp to the spot, sent back by a mirror there, goes to the camera; and the lamp faces the spot."""
    node, = (n for n in film.ev.nodes if n["kind"]["type"] == "Camera")
    eye = np.array([float.fromhex(v) for v in film.ev.frames[frame][str(node["id"])]["world"]])[12:15]
    n = np.asarray(normal, float) / np.linalg.norm(normal)
    to_eye = (eye - spot) / np.linalg.norm(eye - spot)
    way = light.way if light.kind == SUN else (spot - light.at) / np.linalg.norm(spot - light.at)
    close(way - 2 * (way @ n) * n, to_eye, 1e-5), close(light.way, way, 1e-5)


def shot() -> P.Scene:
    return P.Scene(fps=4, camera=P.Camera(look_at=(0, 0, 1), distance=9, azimuth=-1.2, elevation=.5))


def side(body, way) -> tuple:
    """The face of a regular body that looks most that way, its middle and its normal."""
    face = max(body.faces, key=lambda f: float(np.asarray(f.get_center()) @ way))
    corners = np.array(body.vertex_coords)[body.faces_list[list(body.faces).index(face)]]
    return face, corners.mean(0), corners.mean(0)


def test_seen_in_a_flat_face(film) -> None:
    s, body = shot(), P.Dodecahedron(2)
    face, spot, normal = side(body, (0, -.3, 1))
    R = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]])
    body.rotate(np.pi / 2).shift((1, 0, 1))
    spot, normal = R @ spot + (1, 0, 1), R @ normal
    s.add(body, P.Lamp((0, 0, 9), size=(1, 1)).mirror_in(face, distance=3))
    f = film(s)
    close(np.linalg.norm(f.light().at - spot), 3), mirrored(f, 0, f.light(), spot, normal)


def test_seen_in_a_ball_and_on_a_box_at_a_point(film) -> None:
    s = shot()
    ball, box = P.Sphere(radius=1).move_to((3, 0, 0)), P.Box(2, 2, 1).move_to((-3, 0, 0))
    lamps = P.Lamp((0, 0, 9), size=(1, 1)).mirror_in(ball, 4, at=(3.5, -1, 1)), P.Lamp(direction=(0, 0, 1)).mirror_in(box, at=(-3, 0, 1))
    s.add(ball, box, *lamps)
    f = film(s)
    panel, sun = f.lights()
    normal = np.array((.5, -1, 1)) / 1.5
    spot = panel.at + 4 * panel.way
    close(spot, (3, 0, 0) + normal, 5e-3), mirrored(f, 0, panel, spot, spot - (3, 0, 0))
    mirrored(f, 0, sun, np.array((-3, 0, .5)), (0, 0, 1))
    near, panel, sun = P.Lamp((0, 0)), P.Lamp((0, 0, 9), size=1), P.Lamp(direction=(0, 0, 1))
    for lamp, thing, words, match in ((panel, ball, {}, "at="), (panel, ball, dict(at=(3, 3, 0)), "does not see"), (near, box, {}, "solids"),
                                      (sun, ball, dict(distance=3, at=(3, 0, 1)), "no distance"), (panel, ball, dict(at=(3, 0, 0)), "middle")):
        with pytest.raises(ValueError, match=match):
            lamp.mirror_in(thing, **words)
    with pytest.raises(TypeError, match="no surface"):
        panel.mirror_in(P.Square())
    for thing in (ball, box):  # as the refusals and the docstring say it
        panel.mirror_in(thing, at=thing.get_zenith())


def test_seen_in_a_thing_as_it_stands_at_the_line(film) -> None:
    """After plays, by a lamp that is not on the scene yet, and one that is."""
    s, (body, other) = shot(), (P.Dodecahedron(1) for _ in range(2))
    face, spot, normal = side(body, (0, -.3, 1))
    s.add(body, other.shift((0, 0, -4)), kept := P.Lamp((0, 0, 9), size=(1, 1)))
    s.play(body.animate.rotate(np.pi / 2).shift((1, 0, 1)))
    panel, sun = P.Lamp((0, 0, 9), size=(1, 1)).mirror_in(face, distance=3), P.Lamp(direction=(0, 0, 1)).mirror_in(face)
    kept.mirror_in(face, distance=2)
    s.add(panel, sun)
    s.wait(.25)
    s.play(s.camera.animate.orbit(.3, .1))
    with pytest.raises(DiagnosticError, match=r"camera is at this line.*always\.mirror_in"):
        P.Lamp((0, 0, 9), size=(1, 1)).mirror_in(face)
    later = P.Lamp((0, 0, 9), size=(1, 1))
    later.always.mirror_in(face, distance=3)
    s.add(later)
    kept.mirror_in(face, distance=2)
    s.wait(.25)
    R = np.array([[0, -1, 0], [1, 0, 0], [0, 0, 1]])
    spot, normal = R @ spot + (1, 0, 1), R @ normal
    f = film(s)
    first, second, third = f.lights(4)[:3]
    close(np.linalg.norm(first.at - spot), 2), close(np.linalg.norm(second.at - spot), 3)
    for x in (first, second, third):
        mirrored(f, 4, x, spot, normal)
    first, _, _, last = f.lights(9)
    close(np.linalg.norm(last.at - spot), 3), mirrored(f, 9, last, spot, normal), mirrored(f, 9, first, spot, normal)


def test_a_highlight_comes_from_below_the_floor_too(film) -> None:
    """A camera above sees an upright face mirror what lies under the floor, and there the lamp stands."""
    s, floor, door = shot(), P.Box(9, 9, .1), P.Box(1, .2, 2).move_to((0, 0, 1.05))
    glint, said, key = (P.Lamp((2, -6, 5), size=(1, 1), aim=door, casts_shadows=c) for c in (None, True, None))
    for lamp in (glint, said):
        lamp.mirror_in(door, 4, at=(0, -1, 1))
    s.add(floor, door, glint, said, key, glint.copy())
    s.play(key.animate.mirror_in(door, 4, at=(0, -1, 1)))
    lights = film(s).lights()
    assert lights[0].at[2] < 0 and [x.casts for x in lights] == [False, True, True, False]


def test_seen_in_a_face_as_the_camera_moves(film) -> None:
    s, body = shot(), P.Octahedron(2)
    face, spot, normal = side(body, (.3, -1, .6))
    held, put = P.Lamp((0, 0, 9), size=(1, 1)), P.Lamp((0, 0, 9), size=(1, 1)).mirror_in(face, distance=3)
    held.always.mirror_in(face, distance=3)
    s.add(body, held, put)
    s.play(s.camera.animate.orbit(.5, .2), run_time=1)
    s.wait(.25)
    s.play(put.animate.mirror_in(face, distance=2))
    s.wait(.25)
    s.play(body.animate.shift((0, 0, 1)))
    put.mirror_in(face, distance=1)
    s.wait(.25)
    f = film(s)
    for frame in (0, 2, 4, 9, 14):
        mirrored(f, frame, f.lights(frame)[0], spot + (0, 0, frame == 14), normal)
    for frame, far in ((0, 3), (9, 2), (14, 1)):
        at = spot + (0, 0, frame == 14)
        light = f.lights(frame)[1]
        mirrored(f, frame, light, at, normal), close(np.linalg.norm(light.at - at), far)
    assert np.linalg.norm(f.lights(4)[1].at - f.lights(4)[0].at) > .5  # the camera went on, and it stood


def test_the_guides_scene_is_lit_as_it_says(film) -> None:
    guide = (Path(__file__).resolve().parents[4] / "docs/authoring.md").read_text().split("### A lamp of your own")[1]
    said = {}
    exec(guide.split("```python\n")[1].split("```")[0].replace("P.run(scene)", ""), said)
    f = film(said["scene"])
    lit = [[lamp for lamp in f.lights(frame) if lamp.on] for frame in (0, len(f.ev.frames) - 1)]
    assert [len(x) for x in lit] == [2, 2] and [lamp.casts for x in lit for lamp in x] == [True, True, True, False]
    close(lit[0][0].lux((0, 0, 1)), ONE, 2e-2)
    said |= dict(candle=P.Sphere(radius=.05), stage=P.Box(), bulb=P.Sphere(radius=.05))
    for words in re.findall(r"`(P\.Lamp\([^`]*\))`", guide.split("\n###")[0]):
        eval(words, said)
