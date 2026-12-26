"""Eight seconds with a beginning and an end: a small robot looks out into the mist, and is not as alone as it thinks.

One function makes all the robots. One lamp, a low sun, does the work, and the mist has the colour of the sky it comes from. Every
movement is a list of seconds and values (`P.stops`), so the shot is read, and changed, in the lines under THE SHOT.
"""

import math
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402
from palladion.core import Light  # noqa: E402

MIST, SUN, SKY, LAMP, DARK = "#50617a", "#ffb27a", "#8fb4ff", "#ffb14a", "#1d2026"
IRON = dict(color=DARK, roughness=.6)


def rod(a, b, width):
    return P.Line3D(a, b, thickness=width, **IRON)


def robot(h, coat, nod=0, look=0, shine=0, hand=lambda *_: [], arms=(-.25,)):
    """A tin robot `h` high that looks along -y. `nod` and `look` turn its head, `shine` lights its eyes, `hand` is what it holds out."""
    at = lambda x, y, z: (x*h, y*h, z*h)
    tin, lit = dict(color=coat, roughness=.45), X.clip(shine, 0, 1)
    eye = dict(color=P.interpolate_color(DARK, "#fff0cf", lit), roughness=.05, glow=P.Glow(size=.2*h, strength=shine, white=.4*lit, color=LAMP))
    head = P.Group(P.Box(.36*h, .28*h, .25*h, bevel=.04*h, **tin).move_to(at(0, 0, .86)),
                   rod(at(0, 0, .98), at(0, 0, 1.08), .02*h), P.Sphere(at(0, 0, 1.1), .028*h, **tin),
                   *(P.Cylinder(.05*h, .02*h, direction=P.UP, **IRON).move_to(at(x, -.14, .87)) for x in (-.085, .085)),
                   *(P.Sphere(at(x, -.145, .87), .036*h, **eye) for x in (-.085, .085)))
    head.rotate(nod, axis=P.RIGHT, about_point=at(0, 0, .74)).rotate(look, axis=P.OUT, about_point=P.ORIGIN)
    body = P.Group(P.Box(.44*h, .3*h, .38*h, bevel=.05*h, **tin).move_to(at(0, 0, .5)),
                   P.Cylinder(.07*h, .08*h, **IRON).move_to(at(0, 0, .71)),
                   P.Box(.2*h, .02*h, .12*h, bevel=.008*h, **IRON).move_to(at(0, -.15, .52)),
                   *(rod(at(x, 0, 0), at(x, 0, .34), .1*h) for x in (-.11, .11)),
                   *(P.Box(.13*h, .2*h, .06*h, bevel=.02*h, **tin).move_to(at(x, -.03, .03)) for x in (-.11, .11)),
                   *(rod(at(x, 0, .63), at(1.16*x, -.02, .36), .07*h) for x in arms))
    return P.Group(body, head, *hand(h, at, tin))


def palm(h, at, tin):
    """An arm that holds its open hand before the chest."""
    elbow, wrist = at(.33, -.1, .42), at(.12, -.37, .44)
    return [rod(at(.25, 0, .63), elbow, .07*h), rod(elbow, wrist, .05*h), P.Sphere(elbow, .04*h, **IRON), P.Sphere(wrist, .04*h, **IRON),
            P.Box(.17*h, .15*h, .03*h, bevel=.012*h, **tin).move_to(at(0, -.4, .455)),
            *(P.Box(.09*h, .028*h, .024*h, bevel=.01*h, **tin).rotate(.35, axis=P.UP).move_to(at(-.12, -.456 + .038*k, .47)) for k in range(4))]


def lantern(h, at, tin):
    """An arm that holds a lantern up."""
    elbow = at(-.37, -.08, .5)
    return [rod(at(-.25, 0, .63), elbow, .06*h), rod(elbow, at(-.36, -.24, .66), .05*h),
            P.Sphere(at(-.36, -.26, .58), .05*h, color=LAMP, glow=P.Glow(size=.5*h, white=1, strength=2))]


def far_lamp(round_, high, lux, color, wide=.03):
    """A lamp as far off as the sun, `round_` and `high` in degrees as the camera's azimuth and elevation are."""
    a, b = math.radians(round_), math.radians(high)
    lamp = Light(kind="directional", color=color, angular_size=wide, casts_shadows=True)
    lamp.translation = (math.cos(a)*math.cos(b), math.sin(a)*math.cos(b), math.sin(b))
    return P.Mobject(lamp.aim((0, 0, 0), illuminance=lux))


def build():
    # THE SHOT: 1 s close; the camera draws back and the mist opens; at 5 s it is seen; then the two look at each other, and are not alone.
    big, coat = 26, "#b9482e"
    far = P.stops({-1: 3, .9: 3.3, 5.6: 56, 9: 50}, ratio=True)
    small = robot(1, "#eeb02f", nod=P.stops({.5: 0, 1.3: -.15, 5.4: -.15, 6.4: -.5}), shine=.5, hand=lantern, arms=(.25,))
    small.rotate(P.stops({5.5: 0, 6.6: 1.9}), about_point=P.ORIGIN)
    giant = robot(big, coat, nod=P.stops({4.6: 0, 6.2: .42}), shine=P.stops({5: 0, 5.5: 1.5}), hand=palm).shift((0, .4*big, -.47*big))
    others = [robot(big, coat, look=turn, shine=P.stops({t: 0, t + .4: 3}), arms=(-.25, .25)).shift((x, y, -.47*big))
              for x, y, turn, t in ((-44, 78, .3, 6.2), (46, 100, -.3, 6.6), (-92, 120, .4, 6.9), (6, 130, 0, 7.1))]
    air = [P.Haze(half_at=P.stops({1: 7, 4.8: 75}, ratio=True)), P.Haze(half_at=26, color="#e39a72", floor=-.5*big, height=.2*big)]

    # The light: the main lamp 45 degrees from where the small one looks, a cool edge from behind, a little from all round.
    fill = Light(kind="fill", color=SKY)
    fill.illuminance = .4
    light = [far_lamp(-142, 28, 9, SUN, wide=.1), far_lamp(50, 22, 2, SKY), P.Mobject(fill)]

    s = P.Scene(fps=60, background=MIST)
    s.camera.set(distance=far, look_at=(0, 0, .5 + .09*far), azimuth=P.stops({-1: -112, 9: -72})*P.DEGREES, elevation=P.stops({1: 3, 5: -4})*P.DEGREES)
    s.add(small, giant, *others, *air, *light)
    s.wait(8)
    return s


if __name__ == "__main__":
    P.run(build())
