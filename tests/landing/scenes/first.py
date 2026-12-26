"""The small scenes of tests/landing/first.py, one for each thing that an author does and that the engine draws by a path of its own.
A second each, written as docs/authoring.md writes them.

    tools/env python3 tests/landing/scenes/first.py default --sheet    # any of KINDS, then what `P.run` takes
"""
import subprocess
import sys
import tempfile
from pathlib import Path

import numpy as np

import palladion as P

FLAT = dict(fill_opacity=1, stroke_width=0)
DEG = P.DEGREES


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


def footage(s: P.Scene) -> None:
    """A film in the frame's corner, and on a board that stands in the scene."""
    global kept  # beside this script, where an author's files are, until it ends
    kept = tempfile.TemporaryDirectory(dir=Path(__file__).resolve().parent)
    clip = Path(kept.name) / "clip.mp4"
    subprocess.run(["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc2=s=640x360:r=24:d=2", "-pix_fmt", "yuv420p", clip], check=True)
    board = P.Box(4, .1, 2.25, color=P.VideoPaint(clip)).move_to((0, 0, 1.2))
    s.add(P.Box(8, 8, .1, color=P.GREY_B).shift(.05 * P.IN), board, P.VideoMobject(clip, width=4).to_corner(P.DL))
    s.play(P.Rotate(board, 20 * DEG, axis=P.OUT))


KINDS = {f.__name__: f for f in (default, formula, figure, view, globe, copies, footage)}

if __name__ == "__main__":
    scene = P.Scene(fps=24)
    KINDS[sys.argv.pop(1)](scene)
    P.run(scene)
