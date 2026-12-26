"""An evening street: lamps that glow in the damp air, each with its cone of light and its pool of light on the road.

A lamp is three things of one place and one colour: a small ball that shines (`P.Glow(white=1)`), the light that one sees
in the air under it (`P.LightCone`), and the light that falls on the street (`Light`). `P.Haze` lets the houses pale into
the evening, and a second one lies on the ground.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.core import Light  # noqa: E402

WARM = "#ffc985"


def lamp_post(x, y):
    top = (x, y, 3.4)
    post = P.Cylinder(.05, 3.4, color="#2a2f38").move_to((x, y, 1.7))
    bulb = P.Sphere(top, .13, color=WARM, glow=P.Glow(white=1, size=.7))
    cone = P.LightCone(top, (x, y, 0), radius=1.5, color=WARM, strength=.12)
    light = Light(kind="rectangle", size=(.3, .3), color=WARM, casts_shadows=True)
    light.translation = (x, y, 3.2)
    return post, bulb, cone, P.Mobject(light.aim((x, y, 0), illuminance=5))


def build():
    s = P.Scene(fps=60, background="#1a2436")
    sky = Light(kind="sky", color="#41567c")
    sky.illuminance = .5
    s.add(P.Box(80, 80, .1, color="#4a5260").shift(.05*P.IN), P.Mobject(sky))
    for y in (0, 6, 12, 18):
        s.add(*lamp_post(-2.6, y), *lamp_post(2.6, y + 3))
    for k, (x, h) in enumerate(((-7, 5), (7, 4), (-7.5, 7), (7, 8), (-7, 6), (7.5, 9), (-7, 10), (7, 7))):
        s.add(P.Box(5, 5.4, h, color="#76808e", bevel=.05).move_to((x, 6*(k // 2) + 1, h/2)))
    s.add(P.Haze(half_at=22), P.Haze(half_at=14, color="#7d8ba3", floor=0, height=.6))

    view = s.camera
    view.set(look_at=(0, 9, 1.8), distance=15, azimuth=-90*P.DEGREES, elevation=6*P.DEGREES, exposure=0)  # an evening is dark
    s.play(view.animate.set(look_at=(0, 14, 1.8)).orbit(6*P.DEGREES), run_time=4, rate_func=P.linear)
    return s


if __name__ == "__main__":
    P.run(build())
