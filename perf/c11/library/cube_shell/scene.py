"""Cube Shell, original C12 development fixture: 6³ − 5³ = 91 unit cubes."""
import math
from itertools import product

from palladion import expr as E
from palladion.core import Camera, Light, Scene, Surface, Tracker
from palladion.rate import smooth

# Shared outward-facing unit mesh. The small gap separates neighbours.
VERTICES = [(x, y, z) for z, y, x in product((-.45, .45), repeat=3)]
QUADS = ((0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4),
         (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5))
TRIANGLES = [t for a, b, c, d in QUADS for t in ((a, b, c), (a, c, d))]


def lesson(*, revised=False, renumber=False):
    s = Scene(fps=30, key="cube-shell", background=(.018, .028, .055))
    beats = [s.beat(1) for _ in range(6)]
    s.timeline = s.seq(*beats)
    if renumber:
        s.add(Tracker(key="inserted-before-the-draws"))

    for x, y, z in product(range(6), repeat=3):
        corner = (x, y, z) == (5, 0, 5)
        shell = x == 5 or y == 0 or z == 5
        box = Surface(positions=VERTICES, indices=TRIANGLES, key=f"unit-{x}-{y}-{z}")
        box.base_color = (1., .38, .045) if shell else (.04, .35, .85)
        box.roughness = .44
        box.opacity = .84 if corner else .27 if shell else .53
        target = (x - 2.5, y - 2.5, z - 2.5)
        box.translation = target
        if corner:
            box.translation = (4.25, -2.5, 2.5)
            box.tween("translation", to=target, during=beats[3], rate=smooth)
        s.add(box)

    key = Light(key="key")
    key.rotation = (.4, 0, 0, math.sqrt(.84))
    key.illuminance = 1.
    key.tween("illuminance", to=7.25 if revised else 4., during=beats[1], rate=smooth)
    key.tween("rotation", to=(0, .5, 0, math.sqrt(.75)), during=beats[2], rate=smooth)
    sky = Light(kind="environment", key="sky")
    sky.illuminance = .25
    sky.color = (.7, .84, 1.)

    turn = Tracker(key="azimuth")
    turn.value = (.55, 0.)
    turn.tween("value", to=(1.25, 0.), during=beats[4], rate=smooth)
    theta = turn.read("value")
    tilt = math.radians(58)
    x, w = math.sin(tilt/2), math.cos(tilt/2)
    eye = Camera(orthographic=True, key="eye")
    eye.ortho_height = 12.
    radius = 24*math.sin(tilt)
    eye.translation = (radius*E.sin(theta), -radius*E.cos(theta), 24*math.cos(tilt))
    eye.rotation = (x*E.cos(theta/2), x*E.sin(theta/2), w*E.sin(theta/2), w*E.cos(theta/2))
    return s.add(key, sky, turn, eye)


if __name__ == "__main__":
    import palladion
    palladion.run(lesson(revised=False))
