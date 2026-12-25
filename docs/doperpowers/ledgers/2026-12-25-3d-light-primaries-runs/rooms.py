"""The rooms of the ledger on primaries (2026-12-25-p1-c9-render-primaries.md) as scenes of the engine, to be held against
its pictures by wavelength; and one whose solids are made of a package's own shader.

    python3 rooms.py --all            ROOM=ordinary | strong | stone
"""
import os
from pathlib import Path

import palladion as P
from palladion.core import Light

ROOM = os.environ.get("ROOM", "ordinary")
# Walls left, right, back, floor, ceiling; the tall box, the low box, the ball. Lamps: on the ceiling, on the left wall.
PAINTS, LAMPS = {
    "ordinary": (["#e9e3d8", "#1f6f78", "#e9e3d8", "#b5824f", "#f2f0ec", "#b3202a", "#e5b21f", "#2f8f3a"], [("#ffd3a3", 18), ("#cfe0ff", 10)]),
    "strong": (["#d01818", "#1840d0", "#e8e8e8", "#8a2be2", "#f0c010", "#18b030", "#f07010", "#10b0c0"], [("#ffb347", 18), ("#5a78ff", 14)]),
    "stone": (["#e9e3d8", "#1f6f78", "#e9e3d8", "#b5824f", "#f2f0ec", "#1f6f78", "#e5b21f", "#2f8f3a"], [("#ffd3a3", 18), ("#cfe0ff", 10)]),
}[ROOM]


def lamp(at, to, size, color, strength):
    light = Light(kind="rectangle", size=size, color=color, casts_shadows=True)
    light.translation = at
    return P.Mobject(light.aim(to, illuminance=strength))


s = P.Scene(fps=24, background="#000000")
look = [dict(color=c, roughness=1) for c in PAINTS]
if ROOM == "stone":
    file = Path(P.__file__).parent / "shader/tests/look/stone.slang"
    for i in (5, 6, 7):
        look[i] = dict(material=P.ShaderMaterial(file, "Marble", grain=.4, stone=PAINTS[i], vein="#f4f0e6", polish=1))
s.add(P.Box(.1, 5.2, 2.7, **look[0]).move_to((-2.05, 2.5, 1.35)), P.Box(.1, 5.2, 2.7, **look[1]).move_to((2.05, 2.5, 1.35)),
      P.Box(4.2, .1, 2.7, **look[2]).move_to((0, 5.05, 1.35)), P.Box(4.2, 5.2, .1, **look[3]).move_to((0, 2.5, -.05)),
      P.Box(4.2, 5.2, .1, **look[4]).move_to((0, 2.5, 2.75)), P.Box(.9, .9, 1.3, **look[5]).move_to((-.9, 3.55, .65)),
      P.Box(.9, .7, .7, **look[6]).move_to((.8, 3.05, .35)), P.Sphere((.8, 3.05, 1.05), .35, **look[7]))
(top, k0), (side, k1) = LAMPS
s.add(lamp((0, 2.5, 2.69), (0, 2.5, 0), (1, 1), top, k0 / 6), lamp((-1.99, 1.7, 1.6), (1.99, 1.7, 1.6), (1, 1.2), side, k1 / 8))
s.camera.set(look_at=(0, 1.05, 1.35), distance=1.0, azimuth=-90 * P.DEGREES, elevation=0, fov=59.8 * P.DEGREES)
s.wait(float(os.environ.get("LASTS", 1 / 24)))

if __name__ == "__main__":
    P.run(s)
