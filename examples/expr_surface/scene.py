"""A 3D-forward scene (K9.c, G7): a rippling surface whose height is an ExprIR expression of
time, lit and seen at an angle, for about nine seconds.

    python3 examples/expr_surface/scene.py --all --out <dir>

The surface is z = A e^(-r^2/4) cos(3 sqrt(r^2 + 1/4) - 2.4t) over a disc of radius 2.4, traced to ExprIR
with `time()` among its leaves: the frame's leaf values change at every shutter step, so the
snapshot holds them per step (collapsed when equal), and the preset's expression evaluator
draws it (`tape` in preview, `kernel` in master-1080p). Its amplitude A grows from zero
over the first two seconds, so the surface rises out of the plane before it ripples. A title
and the equation sit on the screen; a card in the world names the radius.

Reaches past C3's vocabulary to the core SDK (`palladion.core`) as the fixture does: the
camera and the lights are core nodes, and the surface is drawn double-sided.
"""

import math
import sys
from pathlib import Path

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion  # noqa: E402
from palladion import (GREY_B, FadeIn, MathTex, Mobject, ParametricSurface, Parallel, Scene,  # noqa: E402
                       Sequential, Text, Wait)
from palladion.core import Camera, Light  # noqa: E402
from palladion.expr import exp, cos, minimum, sqrt, time  # noqa: E402

RISE = 2.0      # seconds over which the amplitude grows to its full height
HOLD = 9.0      # the scene's length in seconds
RADIUS = 2.4
ROUND = 0.25    # r^2 + ROUND under the cosine's square root


def facing(back, up=(0.0, 0.0, 1.0)) -> tuple[float, float, float, float]:
    """The rotation (quaternion x, y, z, w) that turns local +Z to `back` and local +Y as near
    `up` as it goes (a camera looks along its local -Z; a directional light shines along it)."""
    b = np.asarray(back, float) / np.linalg.norm(back)
    r = np.cross(up, b)
    r /= np.linalg.norm(r)
    m = np.column_stack([r, np.cross(b, r), b])
    w = math.sqrt(max(0.0, 1.0 + m[0, 0] + m[1, 1] + m[2, 2])) / 2
    x = math.copysign(math.sqrt(max(0.0, 1.0 + m[0, 0] - m[1, 1] - m[2, 2])) / 2, m[2, 1] - m[1, 2])
    y = math.copysign(math.sqrt(max(0.0, 1.0 - m[0, 0] + m[1, 1] - m[2, 2])) / 2, m[0, 2] - m[2, 0])
    z = math.copysign(math.sqrt(max(0.0, 1.0 - m[0, 0] - m[1, 1] + m[2, 2])) / 2, m[1, 0] - m[0, 1])
    return (x, y, z, w)


def ripple(s, a):
    """The point at polar coordinates (radius s, angle a): z rises with time to its full
    amplitude, then the rings travel outwards."""
    x, y = s * np.cos(a), s * np.sin(a)
    t = time()
    amplitude = 0.75 * minimum(t / RISE, 1.0)
    r2 = x * x + y * y
    rounded = sqrt(r2 + ROUND)  # r, rounded at the pole: a crest born at the centre is a smooth cap, not a cone
    # with a pinhole crater (r alone gives both, and they read as mesh faults)
    return (x, y, amplitude * exp(-r2 / 4.0) * cos(3.0 * rounded - 2.4 * t))


scene = Scene(fps=60)

surface = ParametricSurface(lambda u, v: ripple(u * RADIUS, v * 2 * math.pi), u_range=(0.0, 1.0),
                            v_range=(0.0, 1.0), resolution=(63, 95), color="#3c8fd8", metalness=0.05,
                            roughness=0.3, key="ripple")
surface.node.double_sided = True

title = Text("A surface that is a function of time", font_size=36, key="title")
title.node.translation = (0.0, 3.45, 0.0)
equation = MathTex(r"z = A(t)\, e^{-r^2/4} \cos\!\big(3\sqrt{r^2 + \tfrac14} - 2.4\,t\big)", font_size=34, key="equation")
equation.node.translation = (-1.2, -3.45, 0.0)
note = Text("ExprIR, evaluated on the GPU", font_size=22, color=GREY_B, key="note")
note.node.translation = (4.7, -3.6, 0.0)

EYE, LOOK = (3.4, -4.0, 2.9), (0.0, 0.0, -0.25)
camera = Camera(key="camera")
camera.translation = EYE
camera.rotation = facing(np.subtract(EYE, LOOK))
sun = Light(kind="directional", key="sun", casts_shadows=False)  # no shadow: the gate compares this scene between GPUs, and only one with rays has shadows
sun.rotation = facing((-0.4, -0.5, 0.77))
sun.illuminance = 5.5
sky = Light(kind="environment", key="sky")
sky.color = (0.6, 0.68, 0.85)
sky.illuminance = 0.35

scene.add(surface, Mobject(camera), Mobject(sun), Mobject(sky))
scene.timeline = Parallel(
    Wait(HOLD, key="length"),
    Sequential(FadeIn(title, run_time=0.8, key="title_in"), FadeIn(equation, note, run_time=0.8, key="equation_in")),
)

if __name__ == "__main__":
    palladion.run(scene)
