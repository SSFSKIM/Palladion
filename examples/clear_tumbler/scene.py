"""A tumbler of water on a checked cloth: what stands behind it is seen through it, bent and the other way round.

The glass and the water are two closed solids of `clear=`, each turned about z from its outline. The water reaches a hair into
the glass, so that no air is left between them. The straw stirs slowly, and looks broken where it goes into the water.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import numpy as np  # noqa: E402
import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
from palladion.core import Light  # noqa: E402

HEIGHT, FLOOR, WALL, LEVEL = 3.3, .36, .085, 2.35  # of the glass, its bottom, its side, and how high the water stands


def outside(z):
    return .88 + .2 * z / HEIGHT


def inside(z):
    return outside(z) - WALL


def turned(*corners, **look):
    """An outline from the axis back to it, turned about z. Its corners: the distance from the axis, the height, and how far
    before and after it the outline leaves the straight way to go round it."""
    at, soft = np.array([(r, z, 0) for r, z, _ in corners]), [s for *_, s in corners]
    way = np.diff(at, axis=0)
    way /= np.linalg.norm(way, axis=1)[:, None]
    outline = P.VMobject().start_new_path(at[0])
    for k in range(1, len(at) - 1):
        outline.add_line_to(at[k] - soft[k] * way[k - 1])
        outline.add_quadratic_bezier_curve_to(at[k], at[k] + soft[k] * way[k])
    return P.SolidOfRevolution(outline.add_line_to(at[-1]), axis=P.OUT, resolution=256, **look)


def glass_of_water():
    lip, hair, r = .48 * WALL, .004, inside(LEVEL)
    glass = turned((0, 0, 0), (outside(0), 0, .1), (outside(HEIGHT), HEIGHT, lip), (inside(HEIGHT), HEIGHT, lip),
                   (inside(FLOOR), FLOOR, .16), (0, FLOOR, 0), clear="glass")
    water = turned((0, FLOOR - hair, 0), (inside(FLOOR) + hair, FLOOR - hair, .16), (r + hair, LEVEL, .008),
                   (r - .05, LEVEL - .07, .045), (0, LEVEL - .07, 0), clear="water")  # it climbs the glass a little at its rim
    return P.Group(glass, water)


def straw():
    """It leans on the rim, and its foot stands on the bottom of the glass."""
    y, x = np.mgrid[0:64, 0:64] / 64
    stripes = np.where(((x + y) % 1 < .5)[..., None], (214, 48, 49), (250, 246, 236)).astype(np.uint8)
    foot, rim, radius = (-.66, FLOOR + .06), (inside(HEIGHT) - .1, HEIGHT), .075
    lean = np.arctan2(rim[0] - foot[0], rim[1] - foot[1])
    tube = P.ParametricSurface(lambda u, v: (radius * X.cos(u), radius * X.sin(u), v), u_range=(0, P.TAU), v_range=(0, 4.9),
                               resolution=(48, 64), color=P.ImagePaint(stripes, repeat=(1, 9)), roughness=.45)
    return tube.rotate(lean, axis=P.UP, about_point=P.ORIGIN).shift((foot[0], 0, foot[1]))


def cloth():
    """Blue and white gingham, flat under the glass and in soft folds further out."""
    y, x = np.mgrid[0:128, 0:128]
    band = ((x < 64) * 1. + (y < 64)) / 2  # both threads white, one, both blue
    thread = .95 + .05 * np.sin(x * np.pi / 4) * np.sin(y * np.pi / 4)
    check = (np.array((244, 240, 228)) + band[..., None] * (np.array((38, 84, 150)) - (244, 240, 228))) * thread[..., None]

    def folds(u, v):
        away = X.smoothstep(X.sqrt(u * u + v * v), over=(1.6, 4.6))
        return u, v, away * (.09 * X.sin(1.7 * u + .9 * X.sin(.8 * v)) * X.sin(1.1 * v + 1) + .03 * X.sin(4.1 * u + 2.3 * v)) - .004

    return P.ParametricSurface(folds, u_range=(-6.5, 6.5), v_range=(-6, 4), resolution=(156, 120), roughness=.95,
                               color=P.ImagePaint(check.round().astype(np.uint8), repeat=(19.5, 15)))


def lemon():
    half = P.ParametricFunction(lambda t: (.56 * X.sin(t), -.66 * X.cos(t) - .13 * X.cos(t)**9, 0), t_range=(0, P.PI))
    return P.SolidOfRevolution(half, axis=P.OUT, color="#f2c01e", roughness=.42)


def jug():
    outline = P.VMobject().set_points_smoothly([(1.0, 0, 0), (1.32, .9, 0), (1.2, 2, 0), (.78, 3, 0), (.72, 3.7, 0), (.95, 4.3, 0)])
    return P.SolidOfRevolution(outline, axis=P.OUT, color="#1f6f78", roughness=.28)


def build():
    s = P.Scene(fps=60, background="#3b3a38")
    s.add(P.Box(40, 14, .3, color="#6b4327", roughness=.5).move_to((0, 0, -.32)), cloth())
    s.add(P.Box(40, .2, 7, color="#d2b48f", roughness=.9).move_to((0, 8, 2.5)))  # the wall
    s.add(jug().shift((-1.7, 3.4, .05)))
    s.add(lemon().rotate(80*P.DEGREES, axis=P.UP).rotate(25*P.DEGREES).move_to((1.7, 2.0, .6)))
    s.add(lemon().rotate(75*P.DEGREES, axis=P.UP).rotate(-50*P.DEGREES).move_to((2.9, 2.9, .6)))
    stirrer = straw().rotate(15*P.DEGREES, about_point=P.ORIGIN)
    s.add(stirrer, glass_of_water())

    window, sun, sky = Light(kind="rectangle", size=(5, 6), color="#dfeaff", casts_shadows=True), Light(
        kind="directional", color="#ffdcae", angular_size=1.5*P.DEGREES, casts_shadows=True), Light(kind="sky", color="#aebfd6", casts_shadows=True)
    window.translation, sun.translation, sky.illuminance = (-9, -3, 6), (5, 3, 5.5), .7
    s.add(P.Mobject(window.aim((0, 0, 1), illuminance=2)), P.Mobject(sun.aim((0, 0, 0), illuminance=3)), P.Mobject(sky))

    view = s.camera
    view.set(look_at=(.1, 0, 1.75), distance=13, azimuth=-96*P.DEGREES, elevation=17*P.DEGREES)
    s.play(P.Rotate(stirrer, 150*P.DEGREES, axis=P.OUT, about_point=P.ORIGIN), view.animate.orbit(12*P.DEGREES),
           run_time=6, rate_func=P.linear)
    return s


if __name__ == "__main__":
    P.run(build())
