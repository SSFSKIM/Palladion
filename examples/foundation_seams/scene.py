"""K9.b's fixture: one scene that crosses every seam C1 built (C1 FD3, G4).

    python3 examples/foundation_seams/scene.py --all --out <dir>

The left half is 2D: a parabola and its four-strip right-endpoint staircase on axes, a
table of the sums (a grid of equations) and the integral (a flex row) laid out by the
build, and a dot that springs along the curve when the narration says "signature". The
curve is traced to ExprIR; the staircase calls `math.ceil`, so it is sampled at build. The
lower right is 3D: a lit paraboloid with a material, an in-world card that names it, and a
screen label beneath it, faded in at "hundred strips". One label sits off the frame on
purpose, so lint reports OFF_FRAME at its line.

Everything is placed on the narration's words. Its audio and word timestamps are the lock
directory's (`scene.lock/`: C6's s4-narration entry under this scene's id, `narr/seams`),
read through `palladion_materializer.formats`; the audio is not in git, and the gate puts
it in each host's blob store (`ci/blobs/k9.json`). Without the lock directory the run
writes `requests.json` and stops, reporting the speech request unbound (exit status 4).
Two lengths show how a beat meets a cue: the curve's fade is fixed, so it plays and then
holds until the staircase's cue, and the integral's fade is a window, `run_time=(1, 8)`,
that stretches to fill the time before the 3D part's cue.

Reaches past C3's vocabulary, each to the core SDK (`palladion.core`):
- the camera and the two lights are core `Camera` and `Light` nodes, placed and set
  (translation, rotation, colour, strength) on the node and added through `Mobject(node)`:
  the vocabulary has no camera or light yet;
- the paraboloid is drawn double-sided (`Surface.double_sided`), which `ParametricSurface`
  does not take;
- the title, the screen label and the stray label are placed by their node's translation,
  where a Manim script would call `to_edge` or `move_to`: those read the text's ink box,
  and the measure provider is installed by `palladion.run`, after this module has built the
  scene (`palladion.runner`'s docstring); the box is read at the hand-over instead, which
  centres each text on the translation set here.
"""

import math
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion  # noqa: E402
from palladion import (BLUE, GREY_B, GREY_E, OUT, PI, RIGHT, TEAL, WHITE, YELLOW, Axes, Dot, FadeIn, Flex,  # noqa: E402
                       Grid, InWorld, MathTex, Mobject, ParametricSurface, Parallel, RoundedRectangle, Scene,
                       Sequential, SpringTo, Text)
from palladion.core import Camera, Light  # noqa: E402

# The narration's request: C6's s4-narration entry, reused under this scene's id (the request
# hash covers neither the project nor the scene, so the entry binds as it stands).
NARRATION = (
    "Here is a curve, the graph of f of x equals x squared, drawn from x equals zero out to x equals two. "
    "Suppose we want the area trapped between this curve and the horizontal axis. There is no rectangle or "
    "triangle with that shape, so we cheat. We slice the region into thin vertical strips, each one of width "
    "delta x, and we pretend every strip is a rectangle whose height is the value of the function at its right "
    "edge. With four strips the rectangles overshoot the curve, and their total area comes out to three point "
    "seven five. With eight strips the overshoot shrinks, and the total drops to three point one eight. With a "
    "hundred strips the staircase hugs the parabola so tightly that you can barely see the gaps, and the sum is "
    "two point six eight. Notice the pattern: every time we double the number of strips, the error is roughly "
    "cut in half. That is the signature of a limit."
)
VOICE = {"model": "eleven_multilingual_v2", "provider": "elevenlabs", "seed": 42, "voice": "JBFqnCBsd6RMkjVDRZzb"}


def right_sum(n: int) -> float:
    """The right-endpoint Riemann sum of x^2 over [0, 2] with n strips."""
    return sum((2 * i / n) ** 2 for i in range(1, n + 1)) * 2 / n


def facing(back, up=(0.0, 0.0, 1.0)) -> tuple[float, float, float, float]:
    """The rotation (quaternion x, y, z, w) that turns local +Z to `back` and local +Y as near
    `up` as it goes. A camera looks along its local -Z, so its `back` points from what it looks
    at to the eye; a directional light shines along its local -Z, so its `back` points at the
    light."""
    b = np.asarray(back, float) / np.linalg.norm(back)
    r = np.cross(up, b)
    r /= np.linalg.norm(r)
    m = np.column_stack([r, np.cross(b, r), b])
    w = math.sqrt(max(0.0, 1.0 + m[0, 0] + m[1, 1] + m[2, 2])) / 2
    x = math.copysign(math.sqrt(max(0.0, 1.0 + m[0, 0] - m[1, 1] - m[2, 2])) / 2, m[2, 1] - m[1, 2])
    y = math.copysign(math.sqrt(max(0.0, 1.0 - m[0, 0] + m[1, 1] - m[2, 2])) / 2, m[0, 2] - m[2, 0])
    z = math.copysign(math.sqrt(max(0.0, 1.0 - m[0, 0] - m[1, 1] + m[2, 2])) / 2, m[1, 0] - m[0, 1])
    return (x, y, z, w)


scene = Scene(fps=30)
narration = scene.narrate("narr/seams", NARRATION, key="narration", **VOICE)

# -- 2D: the graph, the table and the integral -------------------------------------------

title = Text("Area under a parabola", font_size=40, key="title")
title.node.translation = (-3.6, 3.45, 0.0)

axes = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=5.6, y_length=5.0, key="axes")
axes.shift((-3.6, -0.55, 0.0))
curve = axes.plot(lambda x: x * x, x_range=(0, 2), color=YELLOW, key="curve")  # traced to ExprIR
# Four strips' right endpoints: each strip is as tall as f at its right edge. math.ceil needs
# a number, so the function is sampled at build, never traced.
stairs = axes.plot(lambda x: (math.ceil(2 * x) / 2) ** 2, x_range=(0, 2), samples=801, color=BLUE, key="stairs")

# The table shows the true sums. The narration misstates two: it says "three point one eight" for
# S_8 = 3.1875 (truncated) and "two point six eight" for S_100 = 2.7068 (2.68 is S_300). Its fix
# is a new synthesis of the locked audio, a paid call that is C6's to ask for.
# The table of sums, laid out by the build: a grid of equations, header row first. It fades
# in whole: an item of a container on screen cannot yet be revealed on its own.
cells = [MathTex("n", font_size=36, key="h_n"), MathTex("S_n", font_size=36, key="h_s")]
for n in (4, 8, 100):
    cells += [MathTex(str(n), font_size=36, key=f"n{n}"),
              MathTex(f"{right_sum(n):.2f}", font_size=36, key=f"s{n}")]
table = Grid(*cells, columns=2, column_gap=0.8, row_gap=0.3, key="table")
table.shift((1.5, 1.45, 0.0))

# The integral, a flex row of three equations centred on its axis.
caption = Flex(MathTex(r"\int_0^2 x^2\,dx", font_size=40, key="integral"), MathTex("=", font_size=40, key="equals"),
               MathTex(r"\frac{8}{3}", font_size=40, color=YELLOW, key="value"), align="center", gap=0.25,
               key="caption")
caption.shift((5.0, 2.9, 0.0))

# The dot: made on the curve's start; its spring moves its translation, which starts at zero,
# so the spring's target is the displacement to the curve's end.
start, end = axes.c2p(0, 0), axes.c2p(2, 4)
dot = Dot(start, radius=0.09, color=WHITE, key="dot")

# Seeded: wholly off the frame, for lint's OFF_FRAME at this line.
stray = Text("off the frame", font_size=30, color=GREY_B, key="stray")
stray.node.translation = (12.0, 0.0, 0.0)

# -- 3D: a lit surface, a card in the world, a label on the screen -----------------------

# z = (x^2 + y^2) / 2.5 over a square, traced to ExprIR and evaluated by the preset's
# expression evaluator. A mid-rough teal dielectric with a touch of metal.
bowl = ParametricSurface(lambda u, v: (u, v, (u * u + v * v) / 2.5), u_range=(-1.1, 1.1), v_range=(-1.1, 1.1),
                         resolution=(39, 39), color=TEAL, metalness=0.1, roughness=0.35, key="bowl")
bowl.node.double_sided = True

# The card: an equation on a rounded backing, stood upright behind the surface and turned to
# face the camera (its plane's +Z towards the eye, horizontally), in metres. Its backing has no
# outline: a card draws fills (K6.b's Tier 1 refuses a stroke on a card).
EYE, LOOK = (5.0, -6.5, 4.2), (-2.2, -2.9, 2.3)
card = InWorld(RoundedRectangle(corner_radius=0.12, width=2.1, height=0.62, fill_color=GREY_E, fill_opacity=0.85,
                                stroke_width=0, key="backing"),
               MathTex(r"z = \tfrac{2}{5}\,(x^2 + y^2)", font_size=28, key="card_eq"), key="card")
card.rotate_about_origin(PI / 2, RIGHT)
card.rotate_about_origin(math.atan2(EYE[1], EYE[0]) + PI / 2, OUT)
card.shift((-0.35, 0.75, 2.5))

# The screen label: Screen content (2D outside any InWorld), set under the surface's image.
label = Text("a lit ExprIR surface", font_size=24, color=GREY_B, key="label")
label.node.translation = (4.45, -3.55, 0.0)

camera = Camera(key="camera")
camera.translation = EYE
camera.rotation = facing(np.subtract(EYE, LOOK))
sun = Light(kind="directional", key="sun", casts_shadows=False)  # no shadow: the gate compares this scene between GPUs, and only one with rays has shadows
sun.rotation = facing((-0.35, -0.55, 0.76))  # from above, on the camera's left
sun.illuminance = 6.0
sky = Light(kind="environment", key="sky")
sky.color = (0.55, 0.65, 0.85)
sky.illuminance = 0.3

# -- time ----------------------------------------------------------------------------------

scene.add(axes, title, dot, stray, Mobject(camera), Mobject(sun), Mobject(sky))
scene.timeline = Parallel(
    narration,
    Sequential(
        FadeIn(curve, run_time=1.0, key="curve_in").at(narration.cue("curve", 1)),
        FadeIn(stairs, run_time=1.0, key="stairs_in").at(narration.cue("thin vertical strips")),
        FadeIn(table, run_time=1.0, key="table_in").at(narration.cue("four strips")),
        FadeIn(caption, run_time=(1.0, 8.0), key="caption_in").at(narration.cue("eight strips")),
        FadeIn(bowl, card, label, run_time=1.5, key="world_in").at(narration.cue("hundred strips")),
    ),
    SpringTo(dot, end - start, stiffness=120, damping=14, key="dot_spring").at(narration.cue("signature")),
)

if __name__ == "__main__":
    palladion.run(scene)
