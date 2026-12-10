"""K6.g's motion fixture: an in-world card like foundation_seams' (a translucent rounded backing with
an equation on it), tilted to a perspective camera and turning about a near-vertical axis: slowly, 4
degrees over 120 frames at 30 fps, so that a tie between its layers that rounding decides would
change from frame to frame; then half a turn over 180 frames, through edge-on (about frame 205) and
on to its back.

    python3 perf/tools/cardtie/turning_card.py --build --size 640x360 --out DIR [--no-backing]

--no-backing draws the backing at opacity 0 (a layer that adds nothing): where the equation is the
front layer at sample 0 without the backing, it must be with it (motion.py --against).
"""

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[3] / "python"))

import numpy as np  # noqa: E402

import palladion  # noqa: E402
from palladion import GREY_E, OUT, PI, RIGHT, InWorld, MathTex, Mobject, Rotate, RoundedRectangle, Scene, Sequential  # noqa: E402
from palladion.core import Camera, Light  # noqa: E402

BACKING = "--no-backing" not in sys.argv
if not BACKING:
    sys.argv.remove("--no-backing")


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


scene = Scene(fps=30)
AXIS = (0.0, 0.08, 1.0)  # near vertical: the SDK turns a turned node about OUT itself only (lowering.py)
EYE, LOOK = (4.0, -5.0, 3.6), (0.0, 0.0, 0.6)
card = InWorld(RoundedRectangle(corner_radius=0.12, width=2.1, height=0.62, fill_color=GREY_E,
                                fill_opacity=0.85 if BACKING else 0.0, stroke_width=0, key="backing"),
               MathTex(r"z = \tfrac{2}{5}\,(x^2 + y^2)", font_size=28, key="card_eq"), key="card")
card.rotate_about_origin(PI / 2, RIGHT)
card.rotate_about_origin(math.atan2(EYE[1], EYE[0]) + PI / 2 + 0.35, OUT)
card.shift((0.0, 0.0, 0.6))

camera = Camera(key="camera")
camera.translation = EYE
camera.rotation = facing(np.subtract(EYE, LOOK))
sun = Light(kind="directional", key="sun")
sun.rotation = facing((-0.35, -0.55, 0.76))
sun.illuminance = 6.0

scene.add(card, Mobject(camera), Mobject(sun))
scene.timeline = Sequential(Rotate(card, angle=4 * PI / 180, axis=AXIS, about_point=(0.0, 0.0, 0.6), run_time=4.0, key="turn"),
                            Rotate(card, angle=PI, axis=AXIS, about_point=(0.0, 0.0, 0.6), run_time=6.0, key="half_turn"))

if __name__ == "__main__":
    palladion.run(scene)
