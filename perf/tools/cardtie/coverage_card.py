"""K6.h's coverage fixture: text on in-world cards, composed for where a glyph's coverage can jump
(the free ends of bars, the extrema of bowls, sharp corners, thin diagonals), turning about a
near-vertical axis: slowly (4 degrees over 30 frames, so an edge moves a twentieth of a pixel a frame)
then a whole turn over 60 frames, through edge-on twice and across the card's back. The larger card's
x-height is about 6 pixels facing the camera; a second card at half its size (about 3) turns with it,
where a pixel's footprint spans many of a glyph's bands.

    python3 perf/tools/cardtie/coverage_card.py --build --size 640x360 --out DIR
"""

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "python"))

import numpy as np  # noqa: E402

import palladion  # noqa: E402
from palladion import GREY_E, OUT, PI, RIGHT, WHITE, InWorld, Lamp, MathTex, Mobject, Rotate, Parallel, RoundedRectangle, Scene, Sequential  # noqa: E402
from palladion.core import Camera  # noqa: E402


def facing(back, up=(0.0, 0.0, 1.0)):
    """The quaternion that turns local +Z to `back`, local +Y as near `up` as it goes."""
    b = np.asarray(back, float) / np.linalg.norm(back)
    r = np.cross(up, b)
    r /= np.linalg.norm(r)
    m = np.column_stack([r, np.cross(b, r), b])
    w = math.sqrt(max(0.0, 1.0 + m[0, 0] + m[1, 1] + m[2, 2])) / 2
    x = math.copysign(math.sqrt(max(0.0, 1.0 + m[0, 0] - m[1, 1] - m[2, 2])) / 2, m[2, 1] - m[1, 2])
    y = math.copysign(math.sqrt(max(0.0, 1.0 - m[0, 0] + m[1, 1] - m[2, 2])) / 2, m[0, 2] - m[2, 0])
    z = math.copysign(math.sqrt(max(0.0, 1.0 - m[0, 0] - m[1, 1] + m[2, 2])) / 2, m[1, 0] - m[0, 1])
    return (x, y, z, w)


AXIS = (0.0, 0.06, 1.0)  # near vertical (the SDK turns a node about OUT itself only)
EYE, LOOK = (3.2, -4.4, 2.9), (0.0, 0.0, 0.5)
TEXT = r"\tfrac{3}{7} - \overline{e\,o} = \sqrt{v} \div 4"


def card(width, height, font_size, key, at):
    c = InWorld(RoundedRectangle(corner_radius=0.08 * height / 0.5, width=width, height=height, fill_color=GREY_E,
                                 fill_opacity=0.8, stroke_width=0, key=f"{key}_back"),
                MathTex(TEXT, font_size=font_size, key=f"{key}_text"), key=key)
    c.rotate_about_origin(PI / 2, RIGHT)
    c.rotate_about_origin(math.atan2(EYE[1], EYE[0]) + PI / 2 + 0.3, OUT)
    c.shift(at)
    return c


scene = Scene(fps=30, fill_light=0)
big = card(1.84, 0.44, 24, "big", (0.0, 0.0, 0.6))
small = card(0.92, 0.23, 12, "small", (0.9, 0.9, -0.25))
camera = Camera(key="camera")
camera.translation = EYE
camera.rotation = facing(np.subtract(EYE, LOOK))
sun = Lamp(direction=(-0.3, -0.5, 0.8), illuminance=6, color=WHITE, casts_shadows=False, key="sun")
scene.add(big, small, Mobject(camera), sun)
scene.timeline = Sequential(
    Parallel(Rotate(big, angle=4 * PI / 180, axis=AXIS, about_point=(0.0, 0.0, 0.6), run_time=1.0, key="slow_big"),
             Rotate(small, angle=4 * PI / 180, axis=AXIS, about_point=(0.9, 0.9, -0.25), run_time=1.0, key="slow_small")),
    Parallel(Rotate(big, angle=2 * PI, axis=AXIS, about_point=(0.0, 0.0, 0.6), run_time=2.0, key="turn_big"),
             Rotate(small, angle=2 * PI, axis=AXIS, about_point=(0.9, 0.9, -0.25), run_time=2.0, key="turn_small")))

if __name__ == "__main__":
    palladion.run(scene)
