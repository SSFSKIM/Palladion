"""A planet with its air, and its sun: `glow=` on a ball is light round it, `P.Halo` a light round a bare point."""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion.core import Light  # noqa: E402


def build():
    s = P.Scene(fps=60, background="#05070d")
    planet = P.Sphere((0, 0, 0), 2, color="#3f7fd6", glow=P.Glow(color="#7fb2ff", size=.3, strength=.6))
    moon = P.Sphere((3.6, 0, .8), .35, color="#c9c4ba")
    sun = (-6, 7, 3)
    s.add(planet, moon, P.Halo(sun, 5, "#ffe0b0", strength=20))
    light, dark = Light(kind="directional", color="#ffe9c8"), Light(kind="environment", color="#8fb0e0")
    light.translation, dark.illuminance = sun, .12
    s.add(P.Mobject(light.aim((0, 0, 0), illuminance=6)), P.Mobject(dark))

    view = s.camera
    view.set(look_at=(0, 0, 0), distance=12, azimuth=-90*P.DEGREES, elevation=8*P.DEGREES)
    s.play(P.Rotate(moon, 100*P.DEGREES, axis=P.OUT, about_point=(0, 0, 0)), view.animate.orbit(20*P.DEGREES), run_time=5)
    return s


if __name__ == "__main__":
    P.run(build())
