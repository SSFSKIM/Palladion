"""A boat on a rising sea, and one wave that was asked for.

The wind goes from a breeze to a gale while the shot runs: the same waves grow, and foam comes where they fold. The great
wave stands over its place at the moment that the script names. Nothing is simulated, so any frame can be drawn alone.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402


def trawler():
    hull = P.Box(22, 6, 5, bevel=1.2, color="#9c3a2c").shift((0, 0, .6))
    house = P.Box(5, 4.4, 5, bevel=.3, color="#e9e4d6").shift((-5.5, 0, 5))
    mast = P.Cylinder(radius=.18, height=9, color="#3b3f45").shift((4, 0, 7))
    return P.Group(hull, house, mast)


def build():
    s = P.Scene(fps=24, sky=P.ClearSky(elevation=14 * P.DEGREES, from_camera=140 * P.DEGREES, clouds=.5, haze=1.5))
    sea = P.Sea(wind=(5, 6), fetch=1.2e5)
    boat = trawler().rotate(25 * P.DEGREES).always.float_on(sea)
    s.add(sea, boat)
    s.camera.set(look_at=(0, 0, 4), distance=95, azimuth=-70 * P.DEGREES, elevation=5 * P.DEGREES, fov=34 * P.DEGREES)

    sea.add_wave(14, at=(30, 20), when=7)
    s.play(sea.animate(run_time=6).set(wind=17), s.camera.animate(run_time=6).orbit(18 * P.DEGREES))
    s.wait(3)
    return s


if __name__ == "__main__":
    P.run(build())
