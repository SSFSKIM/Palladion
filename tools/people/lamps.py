"""One light for every figure: a large warm lamp 45 degrees from where the face looks, a cold edge from behind, a little from all round."""
import palladion as P
from palladion.core import Light


def lamps(tall):
    def lamp(where, to, size, colour, lux, shadows=True):
        one = Light(kind="rectangle", size=(size * tall, size * tall), casts_shadows=shadows)
        one.translation, one.color = tuple(v * tall for v in where), colour
        return P.Mobject(one.aim(tuple(v * tall for v in to), illuminance=lux))
    mid = (0, 0, .7)
    return [lamp((-1.7, -2.1, 1.75), mid, .8, "#ffe6cc", 6.5), lamp((1.9, 1.7, 1.5), mid, .7, "#b9ccff", 6), lamp((2.0, -1.8, .8), mid, 1.4, "#c9d6ff", 1.1, False), P.Mobject(Light(kind="fill", color="#8a90a8"))]
