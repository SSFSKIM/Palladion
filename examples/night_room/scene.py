"""A dark room and its two lamps: one on the table is switched on, and a spot opens over the vase in the corner.

A lamp gives light and is not seen itself, so what one sees of it is drawn beside it: a bulb that shines, and the lamp at the bulb,
`P.Lamp(bulb, radius=...)`. It stands in the bulb, which therefore throws no shadow of it, and the shade round it does: light falls
below and goes out above. The spot is a ball of light held to a cone, `angle=`, which is a number of its own and opens.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402

BRASS = dict(color="#d8a65a", metalness=1, roughness=.22)
WOOD = dict(color="#6e4227", roughness=.4, coat=.6, coat_roughness=.2)
TABLE = .74  # how high its top is


def turned(*points, smooth=False, **look):
    """What stands on a lathe: points (distance from the axis, height), with edges there or as one smooth line."""
    line = [(x, z, 0) for x, z in points]
    return P.SolidOfRevolution(P.VMobject().set_points_smoothly(line) if smooth else P.Polygon(*line), **look)


def room():
    wall = dict(color="#7b8a86", roughness=.9)
    floor = P.Group(*(P.Box(6, .235, .04, bevel=.006, color=c, roughness=.45).move_to((.4, -3.45 + .24 * k, -.02))
                      for k, c in enumerate((("#5d3d28", "#68452d", "#573823", "#634029", "#6d4a31") * 5)[:22])))
    walls = (P.Box(w, d, 3.4, **wall).move_to((x, y, 1.7))
             for w, d, x, y in ((6, .1, .4, 1.75), (6, .1, .4, -3.6), (.1, 5.4, -2.6, -.9), (.1, 5.4, 3.4, -.9)))
    return P.Group(floor, *walls, P.Box(6, 5.4, .1, **wall).move_to((.4, -.9, 3.45)), P.Box(6, .03, .14, bevel=.01, color="#d9d3c4").move_to((.4, 1.68, .07)))


def table():
    legs = (P.Cylinder(.028, TABLE - .04, **WOOD).move_to((x, y, TABLE / 2 - .02)) for x in (-.55, .55) for y in (-.28, .28))
    return P.Group(P.Box(1.35, .75, .045, bevel=.015, **WOOD).move_to((0, 0, TABLE - .0225)), *legs)


def lamp_with_shade(place, burns):
    x, y, z = place
    foot = turned((0, 0), (.11, 0), (.11, .012), (.03, .03), (.012, .06), (.012, .33), (0, .33), **BRASS)
    shade = turned((.17, .27), (.172, .27), (.107, .47), (.105, .47), color="#e8d8b4", roughness=.8, double_sided=True)
    # As bright as a bulb is beside what it lights, 60 times white paper; the lamp in it is what lights the room, so it lights nothing itself.
    bulb = P.Sphere(radius=.032, color=P.BLACK, emission="#ffd9a0", emission_strength=60 * burns, lights_others=0).move_to((0, 0, .365))
    return P.Group(foot, shade, bulb).shift((x, y, z)), bulb


def mirror(at):
    return P.Group(P.Box(1.0, .05, .8, bevel=.02, **BRASS), P.Box(.9, .02, .7, color="#eef2f2", metalness=1, roughness=.005).shift((0, -.022, 0))).move_to(at)


def build():
    s = P.Scene(fps=24, background="#05070c")
    burns = P.ValueTracker(0)  # how strongly the bulb does, for what is seen of it and for its light
    standing, bulb = lamp_with_shade((-.34, 1.27, TABLE), burns.value)
    corner = (1.6, 1.0)
    vase = turned((.06, 0), (.12, .09), (.15, .22), (.12, .36), (.055, .46), (.045, .51), (.07, .56), (.062, .565), (.036, .51), (.04, .46),
                  smooth=True, color="#2f6f86", roughness=.18, coat=1).move_to((*corner, .88))
    plinth = P.Box(.42, .42, .6, bevel=.01, color="#cfc8ba", roughness=.8).move_to((*corner, .3))
    books = P.Group(*(P.Box(.26, .19, .035, bevel=.005, color=c).rotate(a, axis=P.OUT).move_to((.06, .98, TABLE + .0185 + .036 * k))
                      for k, (c, a) in enumerate((("#8c3b2e", .2), ("#c9a24b", .05), ("#34506b", .35)))))
    ball = P.Sphere(radius=.075, metalness=1, roughness=.06, color="#e9ecef").move_to((.44, .95, TABLE + .075))
    s.add(room(), table().shift((0, 1.15, 0)), standing, books, ball, mirror((.42, 1.68, 1.5)), plinth, vase)

    lamp = P.Lamp(bulb, radius=.032, color="#ffbe78", aim=(-.34, 1.7, 1.75), strength=burns.value)
    spot = P.Lamp((.9, -1.3, 2.5), radius=.04, angle=6 * P.DEGREES, soft=.35, aim=vase, color="#fff0dc", strength=0)
    s.add(lamp, spot)
    view = s.camera
    view.set(look_at=(.5, 1.1, 1.05), distance=4, azimuth=-98 * P.DEGREES, elevation=9 * P.DEGREES, fov=34 * P.DEGREES, bloom=1)

    s.play(burns.animate(run_time=.4).set_value(1), view.animate(run_time=4, rate_func=P.linear).orbit(16 * P.DEGREES),
           spot.animate(run_time=1.6).set(strength=1, angle=26 * P.DEGREES).delay(1), ball.animate(run_time=2.4).shift((-.12, -.12, 0)).delay(1.2))
    burns.set_value(1 - .75 * X.maximum(0, X.sin(23 * P.time())) ** 6)  # the bulb is loose
    s.wait(1)
    return s


if __name__ == "__main__":
    P.run(build())
