"""A ripple over the plane, and a point carried by it.

    python3 examples/ripple/scene.py --all --out <dir>

The surface is z = A e^(-r^2/4) cos(3 sqrt(r^2 + 1/4) - 2.4 t), a formula the engine evaluates at
every frame. The slice over the x axis, the ball resting on it and the dropped line under the ball
are written from the same formula, so they stay on the surface as it moves; the ball touches it
where x = 1.18. The camera turns slowly round the scene, and the axis labels follow their tips.
"""

import math
import sys
from pathlib import Path

import numpy as np

sys.path[:0] = [str(Path(__file__).resolve().parents[2] / "python"), str(Path(__file__).resolve().parents[1])]

import palladion  # noqa: E402
from palladion import UP, MathTex, Mobject, Scene, Text, Wait  # noqa: E402
from palladion.core import Light, Surface  # noqa: E402
from palladion.expr import cos, exp, sin, sqrt, time  # noqa: E402
from solid import TAU, Orbit, ball, cone, facing, join, linear, solid, tube  # noqa: E402

LENGTH = 10.0
AMPLITUDE, RADIUS, FLOOR = 0.75, 2.4, -1.15
SPEED = 2.4
PHASE = 3.05 * SPEED  # the wave opens as it stands at 3.05 s
X_POINT, BALL = 1.18, 0.085
INK = "#dfe6ee"

scene = Scene(fps=60, background="#000000")
view = Orbit(eye=(4.5, -5.6, 3.55), look=(0.10, 0.12, -0.30), fov_degrees=33, azimuth=-0.03 * time())

# ---------------------------------------------------------------- lamps: all of them, in one place
sun = Light(kind="directional", key="sun")  # becomes three large lamps: a warm key, a blue rim, a soft fill
sun.rotation = facing((-0.4, -0.5, 0.77))
sun.illuminance = 5.5
ambient = Light(kind="environment", key="ambient")  # becomes the scene's fill, darkened where things are close
ambient.color = (0.6, 0.68, 0.85)
ambient.illuminance = 0.35
STAGED = True  # a floor for the surface to stand over; without it the scene is clean, on black


# ---------------------------------------------------------------- the formula, and what lies on it
def wave(r2):
    return AMPLITUDE * exp(-r2 / 4) * cos(3 * sqrt(r2 + 0.25) - SPEED * time() - PHASE)


def slope(x):
    """dz/dx along the slice y = 0."""
    rho = sqrt(x * x + 0.25)
    angle = 3 * rho - SPEED * time() - PHASE
    return -AMPLITUDE * exp(-x * x / 4) * (x / 2 * cos(angle) + 3 * x / rho * sin(angle))


def above(x, height):
    """The point `height` from the surface along its normal, over (x, 0)."""
    m = slope(x)
    k = height / sqrt(1 + m * m)
    return x - m * k, 0.0, wave(x * x) + k


def ripple(u, v):
    r, a = RADIUS * u, TAU * v
    return r * cos(a), r * sin(a), wave(r * r)


def slice_tube(u, v):
    x, a = RADIUS * (2 * u - 1), TAU * v
    px, _, pz = above(x, 0.018 + 0.020 * cos(a))
    return px, 0.020 * sin(a), pz


surface = Surface(ripple, samples=(129, 193), double_sided=True, key="ripple")
surface.base_color = linear("#3c8fd8")  # becomes the colour of the height, with thin lines of r and of the angle
surface.metalness, surface.roughness = 0.05, 0.3
curve = Surface(slice_tube, samples=(241, 13), double_sided=True, domain="display", key="slice")
curve.base_color = linear("#ffd43b")

marble = solid(ball(BALL, 40), "#fc6255", "point", roughness=0.3)
marble.translation = above(X_POINT, BALL)
height = wave(X_POINT * X_POINT)
dashes = join(*(tube([(0, 0, (i + 0.15) / 12), (0, 0, (i + 0.7) / 12)], 0.0085, 10) for i in range(12)))
drop = solid(dashes, INK, "drop", ink=True)  # one unit tall, stretched to the surface
drop.translation = (X_POINT, 0, FLOOR)
drop.scale = (1, 1, height - FLOOR)

# ---------------------------------------------------------------- the plane: slab, grid, axes, shadow of the slice
stage = []
if STAGED:
    slab = Surface(positions=[(-3.5, -3.5, FLOOR), (3.5, -3.5, FLOOR), (3.5, 3.5, FLOOR), (-3.5, 3.5, FLOOR)],
                   indices=[(0, 1, 2), (0, 2, 3)], double_sided=True, key="floor")
    slab.base_color, slab.roughness = (0.012, 0.016, 0.026), 0.6
    stage.append(slab)


def strip(x0, y0, x1, y1):
    z = FLOOR + 0.004
    return np.array([(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)]), np.array([(0, 1, 2), (0, 2, 3)])


lines = []
for i in range(-7, 8):  # every half unit, the whole ones wider
    at, w = i / 2, 0.003 if i % 2 else 0.0055
    lines += [strip(at - w, -3.5, at + w, 3.5), strip(-3.5, at - w, 3.5, at + w)]
stage.append(solid(join(*lines), "#29606f", "grid", ink=True))


def axis(direction, start, end):
    d, o = np.array(direction, float), np.array((0, 0, FLOOR + 0.012))
    return join(tube([o + d * start, o + d * (end - 0.16)], 0.0105), cone(o + d * (end - 0.2), o + d * end, 0.05))


stage.append(solid(join(axis((1, 0, 0), -3.3, 3.75), axis((0, 1, 0), -3.3, 3.75), axis((0, 0, 1), 0, 2.45)), INK, "axes", ink=True))
stage.append(solid(tube([(-RADIUS, 0, FLOOR + 0.016), (RADIUS, 0, FLOOR + 0.016)], 0.012), "#8a7a35", "slice.floor", ink=True))

# ---------------------------------------------------------------- words
title = Text("How fast does the ripple rise here?", font_size=38, key="title").move_to(3.42 * UP)
equation = MathTex(r"z = A\, e^{-r^2/4} \cos\!\big(3\sqrt{r^2 + \tfrac14} - 2.4\,t\big)", font_size=30, key="equation")
equation.move_to((-4.55, 2.62, 0))


def label(tex, tip, dx, dy):
    m = MathTex(tex, font_size=36, key=f"label.{tex}")
    x, y = view.screen(tip)
    m.node.translation = (x + dx, y + dy, 0)
    return m


scene.add(*(Mobject(n) for n in (*stage, surface, curve, marble, drop, view.camera(), sun, ambient)), title, equation,
          label("x", (3.75, 0, FLOOR + 0.012), 0.25, -0.12), label("z", (0, 0, FLOOR + 2.462), 0.26, 0.05))
scene.timeline = Wait(LENGTH, key="length")

if __name__ == "__main__":
    palladion.run(scene)
