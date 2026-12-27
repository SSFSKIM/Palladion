"""The engine's things, a line each: what check.py mixes by ones, twos and threes and has the frame loop record.

Whoever teaches the engine to draw a new thing adds its line here: what makes it (small, near the origin, in view of the
camera below, and moving where its kind moves), what says in a recording that it was drawn, and where it is not drawn yet.
"""

from dataclasses import dataclass, field
from typing import Callable

import palladion as P
from palladion import expr as X
from palladion.core import Light

T = P.time


@dataclass(frozen=True)
class Thing:
    make: Callable  # () -> a mobject, or a function of the scene and of whether it is there
    # In every frame that shows it, a pipeline whose label has one of these words (`|` between them) has a draw or a dispatch. Things with
    # the same words vouch for each other: that one of them is missing beside another shows only in the mixes that have it alone.
    drawn: str
    beside: str = ""  # but only beside one of these: a lamp alone lights nothing
    refused: dict = field(default_factory=dict)  # by device, the words of its refusal, for as long as it isn't drawn there


def words(text, at, moves=0.0):
    return P.InWorld(P.Text(text).scale(.8)).rotate(90*P.DEGREES, axis=P.RIGHT).move_to((at[0] + moves*X.sin(3*T()), *at[1:]) if moves else at)


def lamp():
    light = Light(kind="rectangle", size=(.5, .5), color="#ffc985", casts_shadows=True)
    light.translation = (0, -2, 5)
    return P.Mobject(light.aim((0, 0, 0), illuminance=6))


def sky():
    light = Light(kind="sky", color="#8898b8", casts_shadows=True)
    light.illuminance = 2
    return P.Mobject(light)


def picture(**given):  # what is of the whole picture and no body: the camera says it
    away = {name: 0 for name in given}
    return lambda: lambda scene, there: scene.camera.set(**(given if there else away))


SOLID, FORMULA, AIR = "view3d.opaque|surfaces.view", "exprnodes.kernel|exprnodes.tape", {"metal": "light and mist in the air are not drawn yet"}
THINGS = {
    "body": Thing(lambda: P.Group(P.Box(7, 7, .1, color="#8a8f96").shift(.05*P.IN), P.Box(1.2, 1.2, 1.2, color="#c05a3a").move_to((-1.6, 0, .6))), SOLID),
    "moving body": Thing(lambda: P.Sphere(radius=.7, color="#3a7ac0").move_to((1.2, .4 + X.sin(3*T()), .8)), SOLID),
    "unlit body": Thing(lambda: P.Box(.8, .8, .8, color="#ffffff", unlit=True).move_to((-.4, 1.6, 1.8)), SOLID),
    "glass": Thing(lambda: P.Sphere(radius=.6, color="#90d0ff").move_to((0, -1.4, 1)).set_opacity(.35), "fsSee|fsBuild|glass"),
    "cut body": Thing(lambda: P.Sphere(radius=.8, color="#dd8855").move_to((2.6, -1, 1)).cut_by(P.HalfSpace(P.RIGHT, at=(2.6, -1, 1))), "cut|images"),
    "copies": Thing(lambda: P.Copies(P.Sphere(radius=.15, color="#77cc88"), P.Rows(place=[(.6*x - 2, .6*y - 2, .2) for x in range(6) for y in range(6)])), "copiesWrite"),
    "formula": Thing(lambda: P.ParametricSurface(lambda a, b: (3*a - 1.5, 3*b - 1.5, .3*X.sin(5*a + T()) + 1.8), color="#aa66cc"), FORMULA),
    "coloured formula": Thing(lambda: P.ParametricSurface(lambda a, b: (3*a - 1.5, 3*b + .5, .5*X.sin(5*a)*X.cos(4*b) + 1), color_by="z"), FORMULA),
    "sea": Thing(lambda: P.Sea(wind=(5, 6), fetch=1.2e5), FORMULA, refused={"metal": "a surface wears a shader of the package"}),
    "line": Thing(lambda: P.Curve3D(lambda t: (3*t - 1.5, -1, 1 + X.sin(6*t)), color="#ffee88", stroke_width=4), "view3d.lines|shutter.lines",
                  refused={"metal": "lines in space are drawn by Vulkan alone"}),
    "words": Thing(lambda: P.Group(words("flat", (-1.5, -1, 2.2)), words("cards", (1.4, .6, 2))), "Card|card"),
    "moving words": Thing(lambda: words("move", (0, -1.2, 1.6), moves=.6), "Card|card"),
    "haze": Thing(lambda: P.Haze(half_at=14), ".air", refused=AIR),
    "cone": Thing(lambda: P.LightCone((0, 0, 5), (0, 0, 0), radius=1.6, color="#ffe2b0"), ".air", refused=AIR),
    "halo": Thing(lambda: P.Halo((0, 1, 2), radius=1.2, color="#ffb84e"), ".air", refused=AIR),
    "cloud": Thing(lambda: P.Cloud(at=(0, 3, 3), width=5), "clouds.walk", refused={"metal": "engine.clouds"}),
    "drawing": Thing(lambda: P.Circle(radius=.8, color="#ffffff").set_fill("#3355aa", .7).shift((2 + X.sin(2*T()), 1, 0)), "coverage2d"),
    "still drawings": Thing(lambda: P.Group(*(P.Circle(radius=2.5, color="#ffffff").set_fill("#aa3377", .3).shift((.02*k - 1, 0, 0)) for k in range(60))), "packLayer"),
    "layer": Thing(lambda: P.Circle(radius=.8, color="#ffffff").set_fill("#33aa77", 1).at_distance(7), "world2d.lay"),
    "bloom": Thing(picture(bloom=1), "loop.finish"),
    "lamp": Thing(lamp, "shadows.", beside="body|moving body"),
    "sky": Thing(sky, "sky_light", beside="body|moving body"),
}
LIGHTS = ("lamp", "sky")  # what takes the place of the light that a scene has of itself
# What is mixed in a flat scene whose camera moves over it. The first two there alone: a layer in the world has no 3D beside it
# yet (LAYER_UNSUPPORTED as the package is built), and what stands still in the frame is kept as a picture where the space moves.
FLAT = ("still drawings", "layer", "drawing", "bloom")
OF_FLAT = FLAT[:2]
