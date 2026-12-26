"""One thing in a close shot of a film, the same light for all: a window from the left, a cold edge from behind, a dark table, darkness.

    THING=lion.glb python3 near.py --frame 0 ...      whole
Environment: THING, TALL (metres), TURN (degrees), LOOK "x,y,z" and WIDE (what the picture shows across), in shares of the thing's height.
"""
import os

import palladion as P
from palladion.core import Light

D = P.DEGREES
E = os.environ.get
TALL = float(E("TALL", "1"))
look = [float(v) for v in E("LOOK", "0,0,.5").split(",")]
wide = float(E("WIDE", "2.4"))


def lamp(where, size, to, colour, lux, shadows=True):
    one = Light(kind="rectangle", size=size, casts_shadows=shadows)
    one.translation, one.color = where, colour
    return P.Mobject(one.aim(to, illuminance=lux))


def film(thing, *more, look=look, wide=wide, turn=float(E("TURN", "0")), up=float(E("UP", "6")), side=float(E("SIDE", "0")), table=True, key=1.0, fill="#181b22", inside=None, lit=None, turns=0.0, seconds=1.0):
    if isinstance(thing, P.Model):
        thing.move_to((0, 0, thing.get_depth() / 2)).rotate(turn * D, axis=P.OUT)
    fov = 14 * D
    import math
    far = wide / 2 / math.tan(fov / 2 * 16 / 9) if False else wide / 2 / (math.tan(fov / 2) * 16 / 9)
    at = tuple(TALL * v for v in look)
    view = P.Camera(look_at=at, distance=TALL * far, azimuth=(-90 + side) * D, elevation=up * D, fov=fov, near=.01)
    scene = P.Scene(fps=24, camera=view, background=E("GROUND", "#000000"), look=E("LOOKS", "film"))
    s = TALL * (lit or wide)  # the lamps stay where they are when the camera goes back
    window = lamp((at[0] - 1.5 * s, at[1] - .7 * s, at[2] + .8 * s), (1.2 * s, 1.5 * s), at, "#eef3ff", 7 * key)
    edge = lamp((at[0] + 1.1 * s, at[1] + 1.3 * s, at[2] + .9 * s), (.7 * s, .7 * s), at, "#bcd0ff", 6 * key)
    room = lamp((at[0] + 1.2 * s, at[1] - 2.2 * s, at[2] + .5 * s), (3 * s, 2 * s), at, "#dfe4f0", .7 * key, False)
    if E("EVEN"):  # its colours alone: light of one strength from everywhere, grey behind
        window = edge = room = None
        table, fill = False, "#ffffff"
    if table:
        wood = P.ShaderMaterial("near.slang", "Table", wood="#2a1a10", dark="#050608", reach=1.6 * s)
        scene.add(P.Box(40 * s, 40 * s, .04 * TALL, material=wood).move_to((0, 0, -.021 * TALL)))
    if inside:
        thing.material = inside([window, edge])
    scene.add(thing, *more, *(x for x in (window, edge, room) if x), P.Mobject(Light(kind="fill", color=fill)))
    if turns:
        scene.play(view.animate(rate_func=P.linear).orbit(turns * D), run_time=seconds)
    else:
        scene.wait(seconds)
    return scene


if __name__ == "__main__":
    P.run(film(P.Model(E("THING"), height=TALL), table=E("TABLE", "1") == "1"))
