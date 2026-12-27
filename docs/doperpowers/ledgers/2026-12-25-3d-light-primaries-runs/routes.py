"""One strongly coloured thing, met by every way that light takes in the engine: does a colour turn into light once on each?

A teal wall (right) under a warm lamp and a blue one. It is seen straight, in the polished metal on the left, through a
grey pane, beside copies of its own colour that are seen through, and by what it throws back on the white box at its foot.
An orange card that is shown as written is seen once straight and once in the metal: there alone a shown colour becomes light, late. On the grey
floor stand solids of strong colours, one of them gold; the small ball glows in a colour of its own.

    python3 routes.py            builds; a frame of 480 x 270 judges it
"""
import math
import os

import palladion as P
from palladion.core import Light

TEAL = "#279590"


def lamp(at, to, size, color, lux):
    light = Light(kind="rectangle", size=size, color=color, casts_shadows=True)
    light.translation = at
    return P.Mobject(light.aim(to, illuminance=lux))


def build():
    s = P.Scene(fps=24, background="#101318", fill_light=0)
    grey = dict(roughness=.9, color="#bcbcbc")
    s.add(P.Box(9, 9, .1, **grey).move_to((0, 0, -.05)), P.Box(9, .1, 4, **grey).move_to((0, 2.55, 2)))
    turned = lambda thing, degrees, at: thing.rotate(degrees * P.DEGREES, axis=P.OUT).move_to(at)
    s.add(turned(P.Box(2.6, .1, 3, color=TEAL, roughness=.8), -45, (2.35, 1.2, 1.5)))
    s.add(turned(P.Box(2.2, .1, 2.5, color="#f9f9f9", metalness=1, roughness=0), 49, (-2.0, 1.1, 1.35)))
    s.add(P.Box(1.0, .04, 1.2, color="#cbcbcb", roughness=1, opacity=.15).move_to((1.75, -.7, 1.65)))
    s.add(P.Box(.6, .6, .7, color="#ededed", roughness=.9).move_to((1.55, .35, .35)))
    rows = P.Rows(5, place=lambda r: (-.25 + .16 * r.number, 1.9 - .05 * r.number, .75 + .36 * r.number), tint=[TEAL] * 5)
    s.add(P.Copies(lambda r: P.Box(.62, .04, .3, color=r.tint, roughness=1, opacity=.5), rows))
    card = P.InWorld(P.Rectangle(width=.7, height=.5, fill_color="#e0762a", fill_opacity=1, stroke_width=0), key="card")
    s.add(turned(card.rotate(90 * P.DEGREES, axis=P.RIGHT), -35, (-.75, .9, 2.0)))
    for x, y, color, metal, rough in ((-1.55, -1.1, "#b33027", 0, .5), (-.9, -1.3, "#e1bc30", 0, .5), (-.25, -1.4, "#3045b3", 0, .5),
                                      (.4, -1.3, "#953895", 0, .5), (-.6, -.3, "#ffdb93", 1, .25)):
        s.add(P.Sphere((x, y, .27), .27, color=color, metalness=metal, roughness=rough))
    glowing = P.Sphere((.25, -.3, .17), .17, color="#000000", roughness=1)
    glowing.node.emission = (.10, .55, .15)
    s.add(glowing)
    s.add(lamp((-1.4, -4.2, 4.2), (.8, .6, .8), (.9, .9), "#ffc57c", 5.0), lamp((1.6, -4.6, 2.6), (-.8, 1, .8), (1.2, .8), "#89b3ff", 2.2))
    s.camera.set(look_at=(.2, .3, 1.0), distance=8.2, azimuth=-90 * P.DEGREES, elevation=9 * P.DEGREES)
    s.wait(1 / 24)
    return s


if __name__ == "__main__":
    P.run(build())
