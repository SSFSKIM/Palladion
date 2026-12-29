"""The small scenes of tests/landing/first.py, one for each thing that an author does and that the engine draws by a path of its own,
and one for each pair of them that meet in one frame by a path that neither takes alone,
and of what stands in the space alone. A second each, written as docs/authoring.md writes them.

    tools/env python3 tests/landing/scenes/first.py default --sheet    # any of KINDS, then what `P.run` takes
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

import palladion as P
from palladion import expr as X

FLAT = dict(fill_opacity=1, stroke_width=0)
DEG = P.DEGREES
LOOKS = Path(__file__).parent / "looks.slang"
MAC = sys.platform == "darwin"  # where the engine draws tubes and as yet no lines (docs/authoring.md, Curves)


def default(s: P.Scene) -> None:
    """Solids, and not a word of light or of where the camera stands."""
    ball = P.Sphere(radius=1, color=P.BLUE).move_to((0, 0, 1))
    s.add(P.Box(8, 8, .1, color=P.GREY_B).shift(.05 * P.IN), ball, P.Box(1, 1, 1, bevel=.1, color=P.RED).move_to((2, 0, .5)))
    s.play(ball.animate.shift(P.LEFT), s.camera.animate.orbit(20 * DEG))


def formula(s: P.Scene) -> None:
    """Text, a formula, a graph that is drawn on."""
    ax = P.Axes(x_range=(0, 4), y_range=(0, 3), x_length=7, y_length=4).to_edge(P.DOWN)
    law = P.MathTex(r"y = \sqrt{x}, \quad \int_0^4 \sqrt{x}\,dx = \tfrac{16}{3}").to_edge(P.UP)
    s.add(ax, law, P.Text("the area under a root", font_size=30).next_to(law, P.DOWN))
    s.play(P.Create(ax.plot(lambda x: x**.5, color=P.YELLOW)), law.animate.scale(1.1))


def figure(s: P.Scene) -> None:
    """A drawn figure on joints that walks, lit by a lamp."""
    girl = P.Rig(joints={"hips": (0, 1.9), "chest": (0, 2.8), "neck": (0, 3.25), "head": (0, 3.8), "shoulder": (.4, 3), "elbow": (.8, 2.4),
                         "hand": (.95, 1.7), "hip": (.2, 1.8), "knee": (.24, 1), "foot": (.22, .12)},
                 chains={"body": "hips chest neck head", "arm": "chest shoulder elbow hand", "leg": "hips hip knee foot"}, sides=("arm", "leg"))
    for side in ("left", "right"):
        girl.add(P.Limb(width=(.36, .28, .2), color="#27304f"), on=f"{side} leg")
        girl.add(P.Limb(width=(.28, .23, .17), color="#d8573c"), on=f"{side} arm")
    girl.add(P.Limb(width=(.85, .75, .3), color="#d8573c"), on="body")
    girl.add(P.Circle(.5, color="#f2c3a0", **FLAT).move_to((0, 3.9, 0)), on="head")
    girl.shift(2.6 * P.DOWN + 2 * P.LEFT)
    flame = P.Dot((2.4, 1.6, 0), radius=.12, color="#fff2c0", glow=True)
    girl.set_light(P.Lamp(flame, front=1.4, reach=4))
    s.add(P.FullScreenRectangle(fill_color="#241c33", **FLAT), girl, flame)
    s.play(P.Walk(girl, by=1.2), flame.animate.shift(.6 * P.UP))


def view(s: P.Scene) -> None:
    """A scene in 3D, and in its corner the same scene from another camera."""
    ball = P.Sphere(radius=.6, color=P.TEAL).move_to((0, 0, .6))
    s.add(P.Box(8, 8, .1, color=P.GREY_B).shift(.05 * P.IN), ball)
    s.add(P.View(P.Camera(look_at=ball, distance=4, elevation=70 * DEG), width=4, height=3).to_corner(P.UR))
    s.play(ball.animate.shift(1.5 * P.RIGHT))


def globe(s: P.Scene) -> None:
    """The Earth with its borders and relief, one country coloured, as it turns."""
    earth = P.Globe(radius=3, look_at="Korea", relief=True)
    s.add(earth)
    s.play(earth["Korea"].animate.set_fill("#ff5a4d"), earth.animate.set(look_at="India"))


def copies(s: P.Scene) -> None:
    """Six hundred stones from one table."""
    rng = np.random.default_rng(4)
    rows = P.Rows(place=np.c_[rng.uniform(-6, 6, (600, 2)), np.zeros(600)], size=rng.uniform(.1, .4, 600), late=rng.uniform(0, 1, 600),
                  turn=lambda r: P.turn(r.number, P.OUT), tint=lambda r: P.interpolate_color(P.BLUE_E, P.TEAL_A, r.late))
    field = P.Copies(lambda r: P.Box(bevel=.1, color=r.tint, roughness=.6), rows)
    s.add(P.Box(14, 14, .1, color=P.GREY_E).shift(.05 * P.IN), field)
    s.play(s.camera.animate.orbit(20 * DEG))


def clip() -> Path:
    """A film of two seconds, beside this script, where an author's files are, until it ends."""
    global kept
    kept = tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parent)
    out = Path(kept.name) / "clip.mp4"
    # One thread: on another number of cores the encoder writes other bytes, and the pictures of two runs would differ.
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=s=640x360:r=24:d=2", "-pix_fmt", "yuv420p", "-threads", "1", out], check=True)
    return out


def flat_footage(s: P.Scene) -> None:
    """A film on a flat page, with a caption."""
    film = P.VideoMobject(clip(), width=9)
    s.add(film, P.Text("a film", font_size=40).next_to(film, P.DOWN))
    s.play(film.animate.scale(.8))


def footage(s: P.Scene) -> None:
    """A film in the frame's corner, on a board that stands in the scene, and on a box that is cut open."""
    film = clip()
    board = P.Box(4, .1, 2.25, color=P.VideoPaint(film)).move_to((0, 0, 1.2))
    cut = P.Box(1.2, 1.2, 1.2, color=P.VideoPaint(film)).move_to((2.6, -1.5, .6)).cut_by(P.HalfSpace(P.RIGHT))
    s.add(P.Box(8, 8, .1, color=P.GREY_B).shift(.05 * P.IN), board, cut, P.VideoMobject(film, width=4).to_corner(P.DL))
    s.play(P.Rotate(board, 20 * DEG, axis=P.OUT))


# Two things that are each drawn alone by their own tests, and here together.

def signs(s: P.Scene) -> None:
    """Words that stand in the world, in misty air with a cone of light, and no cloud."""
    words = P.InWorld(P.Text("harbour", color=P.YELLOW)).rotate(P.PI / 2, axis=P.RIGHT).move_to((0, 0, 1.4))
    s.add(P.Box(12, 12, .1, color=P.GREY_B).shift(.05 * P.IN), P.Box(1, 1, 1, color=P.RED).move_to((-2, 1, .5)), words, P.Haze(half_at=14),
          P.LightCone((2.5, 1, 4), (2.5, 1, 0), radius=1.2, color="#ffc985"))
    s.play(words.animate.shift(P.LEFT))


def finished(s: P.Scene) -> None:
    """The same with the finish of a film, and a card of drawings that shine."""
    card = P.InWorld(P.VGroup(P.Circle(1, color=P.TEAL, **FLAT), P.Text("open", font_size=60))).rotate(P.PI / 2, axis=P.RIGHT).move_to((0, 0, 1.3))
    lamp = P.Sphere((1.8, 0, 1.6), .2, color="#ffd9a0", glow=P.Glow(white=1, size=.7))
    s.camera.finish = "film"
    s.add(P.Box(12, 12, .1, color=P.GREY_D).shift(.05 * P.IN), P.Sphere(radius=.7, color=P.BLUE).move_to((-2, 0, .7)), card, lamp)
    s.play(card.animate.shift(.5 * P.UP), s.camera.animate.orbit(15 * DEG))


def glass(s: P.Scene) -> None:
    """Drawn lines before, in and behind a ball that one sees through."""
    t = np.linspace(0, 4 * np.pi, 200)
    turns = np.c_[1.6 * np.cos(t), 1.6 * np.sin(t), .2 + t / 8]
    wide = dict(thickness=.03) if MAC else dict(stroke_width=5)
    ball = P.Sphere(radius=1.1, color=P.BLUE_B).move_to((0, 0, 1.1)).set_opacity(.35)
    line = P.Curve3D(turns, color=P.YELLOW, **wide)
    s.add(P.Box(8, 8, .1, color=P.GREY_B).shift(.05 * P.IN), line, P.Line3D((-1.5, 0, .3), (1.5, 0, 1.9), color=P.RED, **wide), ball)
    s.play(P.Rotate(line, 60 * DEG, axis=P.OUT), ball.animate.shift(.6 * P.RIGHT))


def water(s: P.Scene) -> None:
    """A sea with a box afloat, past which the camera travels, so that a film's frames are blurred."""
    sea = P.Sea(wind=9)
    crate = P.Box(3, 3, 2, color=P.ORANGE).always.float_on(sea)
    s.add(sea, crate)
    s.camera.set(look_at=(0, 0, 1), distance=26, azimuth=-70 * DEG, elevation=9 * DEG)
    s.play(s.camera.animate.orbit(25 * DEG))


def cut(s: P.Scene) -> None:
    """A ball with a core, which a plane opens, under two lamps that throw shadows."""
    head, core = P.Sphere(radius=1.2, color=P.BLUE, inside=P.RED_A), P.Sphere(radius=.5, color=P.YELLOW)
    plane = P.HalfSpace(P.RIGHT, at=.8 * P.RIGHT)
    body = P.Group(head, core).shift(1.2 * P.OUT).cut_by(plane, leave=core)
    s.add(P.Box(10, 10, .1, color=P.GREY_B).shift(.05 * P.IN), body, P.Lamp((-4, -5, 6), size=(2, 2), aim=body),
          P.Lamp(direction=(.8, -.5, .6), color="#89a9ff", strength=.4))
    s.play(plane.animate.shift(1.2 * P.LEFT))


def desk(s: P.Scene) -> None:
    """Things that stand on a table under one soft lamp: where each meets the table shows whether its shadow begins at its foot."""
    s.add(P.Box(3.2, 2.2, .06, color="#d8d2c4", bevel=.01).move_to((0, 0, -.03)), P.Box(8, .1, 5, color="#b9c0c6").move_to((0, 1.6, 0)),
          P.Cylinder(.11, .32, color="#c2553d").move_to((-.55, -.1, .16)), P.Sphere((.12, -.42, .15), .15, color="#4d79a8"),
          P.Box(.34, .22, .5, color="#e0b14a", bevel=.01).rotate(28 * DEG, axis=P.OUT).move_to((.62, .22, .25)),
          P.Cylinder(.012, 1.05, color="#33363b").move_to((-.1, .42, .525)),
          P.Box(.5, .3, .05, color="#6e8f6a", bevel=.005).rotate(-20 * DEG, axis=P.OUT).move_to((-.95, -.55, .025)),
          P.Lamp((-1.5, -1.3, 2.1), size=(.8, .8), aim=(0, 0, .1), color="#ffe9cf"))
    s.camera.set(look_at=(0, 0, .15), distance=3, azimuth=-80 * DEG, elevation=28 * DEG)
    s.play(s.camera.animate.orbit(10 * DEG))


def looks(s: P.Scene) -> None:
    """Shaders of the author's own: on a ball and on copies of a box, painted in marks that have a light each, in a log that is sawn through,
    and in the space (looks.slang)."""
    lamp = P.Lamp((-3, -4, 5), size=(1, 1), aim=(0, 0, .6))
    marble = P.ShaderMaterial(LOOKS, "Marble", grain=.7, stone="#e8e4dc", vein="#39424f")
    board = P.ShaderMaterial(LOOKS, "Board", paint="#28527a")
    marks = P.ShaderMaterial(LOOKS, "Marks", lamps=lamp, size=.25, light="#f0a07a", shade="#c2584f", deep="#5f2f4a")
    log = P.Cylinder(radius=.5, height=1.4, color="#4b3626", inside=P.ShaderMatter(LOOKS, "Rings", early="#d9b27c", late="#9a6a3c", year=.08))
    nebula = P.ShaderVolume(LOOKS, "Nebula", size=2, density=7, drift=0, glow="#ff8a4a", edge="#4a5bd6").move_to((1.9, 1.2, 1.1))
    ball = P.Sphere(radius=.6, material=marble).move_to((-1.9, 0, .6))
    s.add(P.Box(9, 7, .1, color=P.GREY_B).shift(.05 * P.IN), ball, P.Sphere(radius=.6, material=marks).move_to((-.5, 0, .6)),
          log.move_to((.9, -.2, .7)).cut_by(P.HalfSpace(P.DOWN)), P.Copies(P.Box(.5, .5, .5, material=board), P.Rows(place=[(-2.4 + .9 * k, -1.6, .25) for k in range(6)])),
          nebula, lamp)
    s.camera.set(look_at=(0, 0, .6), distance=7.5, azimuth=-80 * DEG, elevation=24 * DEG)
    s.play(ball.animate.shift(.6 * P.UP), nebula.animate.set(drift=.5), s.camera.animate.orbit(10 * DEG))


def worked(s: P.Scene) -> None:
    """Solids made of solids and worn, on land that water has shaped: two of the SDK's own shaders, over many points with colours."""
    land = P.Terrain(12, 12, 1.6, "hills", finest=.08, seed=2)
    trees = P.Copies(P.Cone(.10, .42, color="#2f4a2c").shift(.2 * P.OUT), P.Rows.on(land, 150, gap=.3, up=P.OUT, where=lambda r: r.normal[2] > .8))
    chest = P.Weathered(P.Difference(P.Box(1.2, .8, .7, bevel=.03), P.Box(1, .6, .6).move_to((0, 0, .2)), bevel=.02), "painted metal", finest=.015)
    s.add(land, trees, chest.move_to(land.point_at(0, -3.4), aligned_edge=P.IN))
    s.camera.set(look_at=(0, -2.6, .9), distance=6, azimuth=-80 * DEG, elevation=22 * DEG)
    s.play(chest.animate.set(wear=.9), s.camera.animate.orbit(12 * DEG))


# One kind of thing in the space, and nothing else there: no floor, no solid that would have its light or its depth made anyway.
# Before a plain background, so that a frame without the thing is empty.

def around(s: P.Scene, distance: float, elevation: float = 20) -> None:
    s.camera.set(look_at=P.ORIGIN, distance=distance, azimuth=-70 * DEG, elevation=elevation * DEG)
    s.play(s.camera.animate.orbit(20 * DEG))


def lone_lines(s: P.Scene) -> None:
    t = np.linspace(0, 6 * np.pi, 300)
    s.add(P.Curve3D(np.c_[2 * np.cos(t), 2 * np.sin(t), t / 6 - 1.6], color=P.YELLOW, **(dict(thickness=.08) if MAC else dict(stroke_width=14))))
    around(s, 8)


def lone_words(s: P.Scene) -> None:
    s.add(P.InWorld(P.Text("alone", font_size=200, color=P.TEAL)).rotate(P.PI / 2, axis=P.RIGHT))
    around(s, 9)


def lone_cloud(s: P.Scene) -> None:
    s.add(P.Cloud("cumulus", at=(0, 0, -1.5), width=8))  # seen by the light on it alone: here the one that no script states
    around(s, 14)


def lone_surface(s: P.Scene) -> None:
    s.add(P.ParametricSurface(lambda u, v: (u, v, X.sin(u) * X.cos(v)), u_range=(-3, 3), v_range=(-3, 3)))
    around(s, 12, 35)


def lone_water(s: P.Scene) -> None:
    s.add(P.Sea(wind=6), P.Lamp(direction=(.4, -.5, .8)))  # a lamp of its own, so that no sky stands behind it
    around(s, 30, 12)


def lone_points(s: P.Scene) -> None:
    rng = np.random.default_rng(2)
    s.camera.set(bloom=1, glare=1)
    s.add(*(P.PointSource(tuple(at), strength=2000, color="#cfe0ff") for at in rng.uniform(-3, 3, (24, 3))))
    around(s, 12)


KINDS = {f.__name__: f for f in (default, formula, figure, view, globe, copies, flat_footage, footage, signs, finished, glass, water, cut, desk, looks, worked,
                                 lone_lines, lone_words, lone_cloud, lone_surface, lone_water, lone_points)}

if __name__ == "__main__":
    scene = P.Scene(fps=24)
    KINDS[sys.argv.pop(1)](scene)
    P.run(scene)
