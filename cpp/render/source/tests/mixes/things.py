"""The engine's things, a line each: what check.py mixes by ones, twos and threes and has the frame loop record.

Whoever teaches the engine to draw a new thing adds its line here: what makes it (small, near the origin, in view of the
camera below, and moving where its kind moves), what says in a recording that it was drawn, and where it is not drawn yet.
"""

from dataclasses import dataclass, field
from pathlib import Path
from typing import Callable

import numpy as np
import palladion as P
from palladion import expr as X
from palladion.core import Light

T = P.time
FLAT_FILL = dict(fill_opacity=1, stroke_width=0)


@dataclass(frozen=True)
class Thing:
    make: Callable  # () -> a mobject, or a function of the scene and of whether it is there
    # In every frame that shows it, a pipeline whose label has one of these words (`|` between them) has a draw or a dispatch. Things with
    # the same words vouch for each other: that one of them is missing beside another shows only in the mixes that have it alone.
    drawn: str
    beside: str = ""  # but only beside one of these: a lamp alone lights nothing
    refused: dict = field(default_factory=dict)  # by device, the words of its refusal, for as long as it isn't drawn there
    plain: str = ""  # its words on Metal, where a surface has one colour in the place of a package's shader


def words(text, at, moves=0.0):
    return P.InWorld(P.Text(text).scale(.8)).rotate(90*P.DEGREES, axis=P.RIGHT).move_to((at[0] + moves*X.sin(3*T()), *at[1:]) if moves else at)


def painted(text, at):
    """A card with a gradient, a blend mode and a group that shows as one on it, which goes to and fro."""
    sheet = P.Rectangle(width=2, height=1.2, fill_color=P.LinearGradient("#3d8bd4", "#ffb45e"), **FLAT_FILL)
    pair = P.Layer(P.Circle(.25, color="#ff4444", **FLAT_FILL), P.Circle(.25, color="#4444ff", **FLAT_FILL).shift(.2*P.RIGHT), opacity=.6)
    drawn = P.VGroup(sheet, P.Circle(.35, color="#ffee44", **FLAT_FILL).shift(.6*P.RIGHT).set_blend("multiply"), pair.shift(.6*P.LEFT), P.Text(text).scale(.5))
    return P.InWorld(drawn).rotate(90*P.DEGREES, axis=P.RIGHT).move_to((at[0] + .4*X.sin(3*T()), *at[1:]))


def wood(year=.2):
    return P.ShaderMatter(Path(__file__).with_name("rings.slang"), "Rings", early="#d9b27c", late="#7a4a25", year=year)


def cloth():
    """A sheet that bends from moment to moment."""
    x, y = np.meshgrid(np.linspace(-.6, .6, 5), np.linspace(-.6, .6, 5))
    moments = np.stack([np.c_[x.ravel(), y.ravel(), .2*np.sin(3*x.ravel() + k)] for k in np.linspace(0, 6, 40)])
    corner = np.array([r*5 + c for r in range(4) for c in range(4)])
    return P.Mesh.from_samples(4, moments, np.r_[np.c_[corner, corner + 1, corner + 6], np.c_[corner, corner + 6, corner + 5]]).move_to((-.4, -2.4, .9))


def lamp():
    light = Light(kind="rectangle", size=(.5, .5), color="#ffc985", casts_shadows=True)
    light.translation = (0, -2, 5)
    return P.Mobject(light.aim((0, 0, 0), illuminance=6))


def figure():
    """A drawn arm on joints that swings."""
    arm = P.Rig(joints={"shoulder": (0, 0), "elbow": (.7, -.3), "hand": (1.3, .1)}, chains={"arm": "shoulder elbow hand"})
    arm.add(P.Limb(width=(.3, .24, .16), color="#d8573c"), on="arm")
    return arm.rotate(.3*X.sin(3*T())).shift(3*P.LEFT + 2*P.DOWN)


def sky():
    light = Light(kind="sky", color="#8898b8", casts_shadows=True)
    light.illuminance = 2
    return P.Mobject(light)


def stage():
    """A set beside the scene, which a view in the corner shows, with one of each sort of thing that a frame prepares in a way of its own:
    the scene may have none of them."""
    log = P.Sphere(radius=.9, color="#4b3626", inside=wood()).cut_by(P.HalfSpace(P.DOWN))
    bent = P.ParametricSurface(lambda a, b: (2*a - 1, 2*b - 2.4, .2*X.sin(5*a + T()) + 1.4), color="#aa66cc")
    many = P.Copies(P.Sphere(radius=.12, color="#77cc88"), P.Rows(place=[(.5*x - 1, -1.6, .2) for x in range(5)]))
    beside = P.Stage(log, cloth().move_to((1.6, 0, .9)), bent, many, words("set", (0, 1.2, 1.4)), camera=P.Camera(look_at=(0, 0, .3), distance=6))
    return P.View(beside, width=3, height=1.8).to_corner(P.UL)


def picture(**given):  # what is of the whole picture and no body: the camera says it
    away = {name: 0 for name in given}
    return lambda: lambda scene, there: scene.camera.set(**(given if there else away))


SOLID, FORMULA = "view3d.opaque|surfaces.view", "exprnodes.kernel|exprnodes.tape"
BY_PATHS = "only a card's picture has a stroke, a gradient"  # said of a card in a moving frame that is drawn step by step
THINGS = {
    "body": Thing(lambda: P.Group(P.Box(7, 7, .1, color="#8a8f96").shift(.05*P.IN), P.Box(1.2, 1.2, 1.2, color="#c05a3a").move_to((-1.6, 0, .6))), SOLID),
    "moving body": Thing(lambda: P.Sphere(radius=.7, color="#3a7ac0").move_to((1.2, .4 + X.sin(3*T()), .8)), SOLID),
    "unlit body": Thing(lambda: P.Box(.8, .8, .8, color="#ffffff", unlit=True).move_to((-.4, 1.6, 1.8)), SOLID),
    "glass": Thing(lambda: P.Sphere(radius=.6, color="#90d0ff").move_to((0, -1.4, 1)).set_opacity(.35), "fsSee|fsBuild|glass"),
    "cut body": Thing(lambda: P.Sphere(radius=.8, color="#dd8855").move_to((2.6, -1, 1)).cut_by(P.HalfSpace(P.RIGHT, at=(2.6, -1, 1))), "cut|images"),
    "body with an inside": Thing(lambda: P.Sphere(radius=.7, color="#4b3626", inside=wood()).move_to((-2.6, -1.4, .8)).cut_by(P.HalfSpace(P.DOWN, at=(-2.6, -1.4, .8))), "materials.Rings",
                                 plain="cut|images"),
    "body whose paint moves": Thing(lambda: P.Box(.9, .9, .9, material=wood(.2 + .1*X.sin(3*T()))).move_to((-3, 1.2, .5)), "materials.Rings", plain=SOLID),
    "carved copies": Thing(lambda: P.Copies(P.Box(.3, .3, .3, material=wood(.1), roughness=.4), P.Rows(place=[(.6*x - 1, 2.2 + .5*y, .2) for x in range(5) for y in range(2)])), "materials.copies",
                           plain="copiesWrite"),
    "pictured body": Thing(lambda: P.Box(1, 1, 1, color=P.ImagePaint(np.random.default_rng(1).integers(0, 255, (16, 16, 3), np.uint8))).move_to((2.2, 1.6, .5)), "images"),
    "cloth": Thing(cloth, SOLID),
    "copies": Thing(lambda: P.Copies(P.Sphere(radius=.15, color="#77cc88"), P.Rows(place=[(.6*x - 2, .6*y - 2, .2) for x in range(6) for y in range(6)])), "copiesWrite"),
    "formula": Thing(lambda: P.ParametricSurface(lambda a, b: (3*a - 1.5, 3*b - 1.5, .3*X.sin(5*a + T()) + 1.8), color="#aa66cc"), FORMULA),
    "coloured formula": Thing(lambda: P.ParametricSurface(lambda a, b: (3*a - 1.5, 3*b + .5, .5*X.sin(5*a)*X.cos(4*b) + 1), color_by="z"), FORMULA),
    "sea": Thing(lambda: P.Sea(wind=(5, 6), fetch=1.2e5), FORMULA),
    "line": Thing(lambda: P.Curve3D(lambda t: (3*t - 1.5, -1, 1 + X.sin(6*t)), color="#ffee88", stroke_width=4), "view3d.lines|shutter.lines",
                  refused={"metal": "lines in space are drawn by Vulkan alone"}),
    "words": Thing(lambda: P.Group(words("flat", (-1.5, -1, 2.2)), words("cards", (1.4, .6, 2))), "Card|card"),
    "painted card": Thing(lambda: painted("card", (.4, 2, 1.4)), "Card|card", refused={"vulkan": BY_PATHS, "metal": BY_PATHS}),
    "moving words": Thing(lambda: words("move", (0, -1.2, 1.6), moves=.6), "Card|card"),
    "haze": Thing(lambda: P.Haze(half_at=14), ".air"),
    "cone": Thing(lambda: P.LightCone((0, 0, 5), (0, 0, 0), radius=1.6, color="#ffe2b0"), ".air"),
    "halo": Thing(lambda: P.Halo((0, 1, 2), radius=1.2, color="#ffb84e"), ".air"),
    "cloud": Thing(lambda: P.Cloud(at=(0, 3, 3), width=5), "clouds.walk"),
    "mist by a shader": Thing(lambda: P.ShaderVolume(Path(__file__).with_name("mist.slang"), "Mist", size=1.7, color="#9fc7ff", thick=1 + .5*X.sin(3*T())).move_to((.4, -2.6, 1.2)), "Mist",
                              refused={"metal": "draws in space (ShaderVolume), which this engine draws on Vulkan alone"}),
    "drawing": Thing(lambda: P.Circle(radius=.8, color="#ffffff").set_fill("#3355aa", .7).shift((2 + X.sin(2*T()), 1, 0)), "coverage2d"),
    "figure": Thing(figure, "coverage2d"),
    "still drawings": Thing(lambda: P.Group(*(P.Circle(radius=2.5, color="#ffffff").set_fill("#aa3377", .3).shift((.02*k - 1, 0, 0)) for k in range(60))), "packLayer"),
    "layer": Thing(lambda: P.Circle(radius=.8, color="#ffffff").set_fill("#33aa77", 1).at_distance(7), "world2d.lay"),
    "bloom": Thing(picture(bloom=1), "loop.finish"),
    "view": Thing(lambda: P.View(P.Camera(look_at=(0, 0, .8), distance=12, azimuth=.4), width=3, height=1.8).to_corner(P.UR), "coverage2d"),
    "stage": Thing(stage, "materials.Rings", plain="Card|card"),
    "lamp": Thing(lamp, "shadows.", beside="body|moving body"),
    "sky": Thing(sky, "sky_light", beside="body|moving body"),
}
LIGHTS = ("lamp", "sky")  # what takes the place of the light that a scene has of itself
# What is mixed in a flat scene whose camera moves over it. The first two there alone: a layer in the world has no 3D beside it
# yet (LAYER_UNSUPPORTED as the package is built), and what stands still in the frame is kept as a picture where the space moves.
FLAT = ("still drawings", "layer", "drawing", "bloom")
OF_FLAT = FLAT[:2]
