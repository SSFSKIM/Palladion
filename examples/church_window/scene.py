"""The sun through a church window: a shaft of light in dusty air, and what it falls on.

`P.LightShaft` starts at the window, a thin `P.Box`, and goes the way the sun does; the sun itself is a `Light` of the same
direction and colour.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.core import Light  # noqa: E402

SUN, WAY = "#ffd9a0", (1, -.25, -.8)


def build():
    s = P.Scene(fps=60, background="#0b0f16")
    stone = "#6d6a66"
    s.add(P.Box(16, 16, .1, color="#57504a").shift(.05*P.IN), P.Box(16, .3, 8, color=stone).move_to((0, 5, 4)))
    for z, h in ((.9, 1.8), (6.4, 3.2)):  # the wall on the left, open where the windows are
        s.add(P.Box(.3, 16, h, color=stone).move_to((-5, 0, z)))
    for y in (-5.2, -1.6, 2, 4.8):
        s.add(P.Box(.3, 2.4 if y < 4 else .8, 3, color=stone).move_to((-5, y, 3.3)))
    for y in (-3.4, .2, 3.7):
        window = P.Box(.02, 1.2, 3, color=SUN, glow=P.Glow(white=1, size=.4, strength=.4)).move_to((-5, y, 3.3))
        window.casts_shadows = False  # the sun comes in through it
        s.add(window, P.LightShaft(window, direction=WAY, length=8, color=SUN, strength=.14))
    for x in (-1, 2.6):
        s.add(P.Cylinder(.35, 8, color="#7a766f").move_to((x, 3, 4)))
    sun, sky = Light(kind="directional", color=SUN, casts_shadows=True), Light(kind="sky", color="#8fa3c4")
    sun.translation, sky.illuminance = [-6*c for c in WAY], 1.1
    s.add(P.Mobject(sun.aim((0, 0, 0), illuminance=10)), P.Mobject(sky))

    view = s.camera
    view.set(look_at=(-1, 1.5, 2.4), distance=13, azimuth=-62*P.DEGREES, elevation=9*P.DEGREES, exposure=0)  # a church is dark
    s.play(view.animate.orbit(-14*P.DEGREES), run_time=4)
    return s


if __name__ == "__main__":
    P.run(build())
