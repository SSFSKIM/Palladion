"""Chladni's plate: shaken at its middle by a rising tone, it lets the sand gather where it stands still.

`Swing` in `plate.slang` sums the plate's own shapes once a frame into a `P.ShaderField`. The surface is moved by it, its
material reads it to know where the sand lies, and `pitch` is a number of the scene like any other.
"""

from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion as P  # noqa: E402
from palladion import expr as X  # noqa: E402

LOOK = Path(__file__).parent / "plate.slang"
HALF = 2.6


def build():
    s = P.Scene(fps=30, background="#0b0d12")
    pitch = P.ValueTracker(17)
    side = (-HALF, HALF)
    swing = P.ShaderField(LOOK, "Swing", x=side, y=side, cells=(512, 512), range=((-1, 0), (1, 1)), pitch=pitch.value, turn=1.7 * X.time())
    plate = P.ParametricSurface(lambda u, v: (u, v, .16 * swing.at(u, v)), u_range=side, v_range=side, resolution=360,
                                material=P.ShaderMaterial(LOOK, "Sanded", swing=swing, steel="#33526b", sand="#f1d9a6"))
    s.camera.set(look_at=(0, 0, -.2), distance=11, azimuth=-62 * P.DEGREES, elevation=38 * P.DEGREES, fov=36 * P.DEGREES)
    tone = P.VGroup(P.Text("tone", font_size=30), P.DecimalNumber(pitch.value, num_decimal_places=0, font_size=44)).arrange(P.RIGHT, buff=.25)
    s.add(plate, tone.to_corner(P.UL))
    for to in (36, 68, 100):
        s.play(pitch.animate(run_time=2.2).set_value(to))
        s.wait(.8)
    return s


if __name__ == "__main__":
    P.run(build())
