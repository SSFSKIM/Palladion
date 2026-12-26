"""Study 16's hard case: a wheel whose twelve teeth go on by exactly one pitch in eight frames before a small lamp, and a second
lamp that flickers with a period of eight frames. What stands every eighth frame looks the same; nothing between does."""
import math

import numpy as np

import palladion as P
from palladion import expr as X
from palladion.core import Light

scene = P.Scene(fps=60, background="#20242c")
t = X.time()
floor = P.Box(16, 16, .1, color="#b8b2a6").shift(.05 * P.IN)
wall = P.Box(16, .1, 8, color="#a7b0b8").move_to((0, 5, 4))
post = P.Cylinder(.12, 3.0, color="#6b4a34").move_to((3.2, 1.2, 1.5))
cube = P.Box(1.2, 1.2, 1.2, color="#8a4b3c", bevel=.05).move_to((-3.4, 1.0, .6))


def wheel(teeth=12, inner=1.0, outer=1.7, thick=.12):
    points, faces = [], []
    for k in range(teeth):
        a = math.tau * k / teeth
        b, c = a + math.tau * .5 / teeth, a + math.tau / teeth
        for r0, r1, u, v in ((.15, inner, a, c), (inner, outer, a, b)):
            n = len(points)
            for z in (-thick / 2, thick / 2):
                points += [(r0 * math.cos(u), r0 * math.sin(u), z), (r1 * math.cos(u), r1 * math.sin(u), z), (r1 * math.cos(v), r1 * math.sin(v), z), (r0 * math.cos(v), r0 * math.sin(v), z)]
            faces += [(n + 4, n + 5, n + 6), (n + 4, n + 6, n + 7), (n + 2, n + 1, n), (n + 3, n + 2, n)]
            for i in range(4):
                j = (i + 1) % 4
                faces += [(n + i, n + j, n + 4 + j), (n + i, n + 4 + j, n + 4 + i)]
    return P.Mesh(np.array(points), np.array(faces), color="#c98f3f", roughness=.6, double_sided=True, key="wheel")


turning = wheel()
turn = t * 60 / 8 * math.tau / 12
turning.node.translation = (0, 1.0, 1.9)
turning.node.rotation = (0, 0, X.sin(turn / 2), X.cos(turn / 2))
lamp = Light(kind="rectangle", size=(.35, .35), color="#ffe2b8", casts_shadows=True, key="lamp")
lamp.translation = (0, .4, 4.6)
lamp.aim((0, 1.0, 0), illuminance=9)
flicker = Light(kind="rectangle", size=(.8, .8), color="#a8c8ff", casts_shadows=True, key="flicker")
flicker.translation = (-5, -3, 4)
flicker.aim((-2, 1, .5), illuminance=4)
flicker.power = float(flicker.power) * (.55 + .45 * X.cos(t * 60 / 8 * math.tau))
sky = Light(kind="sky", color="#7f97bf")
sky.illuminance = .8
scene.add(floor, wall, post, cube, turning, *(P.Mobject(v) for v in (lamp, flicker, sky)))
scene.camera.set(look_at=(0, 1.2, 1.2), distance=11, azimuth=(-78 + t * 2) * P.DEGREES, elevation=24 * P.DEGREES)
scene.wait(4)

if __name__ == "__main__":
    P.run(scene)
