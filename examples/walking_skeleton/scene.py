"""K9.a's walking skeleton: one equation and one shape, through the daemon, 2D only.

    python3 examples/walking_skeleton/scene.py --sheet --render --out <dir>

The disc slides in under the equation, holds, and the pair fades. Built from the SDK's core
nodes (no vocabulary yet); `palladion.run` does the rest.
"""

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion  # noqa: E402
from palladion.core import Equation, Path as Shape, Scene, TextStyle  # noqa: E402

K = 4 * (math.sqrt(2) - 1) / 3  # a quarter circle's cubic handle


def disc(r: float) -> Shape:
    # PathVerb: 0 MoveTo, 3 CubicTo, 4 Close.
    pts = [(r, 0), (r, K * r), (K * r, r), (0, r), (-K * r, r), (-r, K * r), (-r, 0), (-r, -K * r), (-K * r, -r),
           (0, -r), (K * r, -r), (r, -K * r), (r, 0)]
    return Shape([0, 3, 3, 3, 3, 4], pts, key="disc")


scene = Scene(fps=30, background=(0.06, 0.07, 0.09))
eq = Equation(r"\oint_{\partial S} \omega = \int_S d\omega", style=TextStyle(font_size=0.9), key="stokes")
eq.translation = (-3.2, 1.0, 0.0)
eq.fill_color = (0.95, 0.95, 0.92)
eq.fill_opacity = 1.0

shape = disc(0.8)
shape.fill_color = (0.35, 0.65, 1.0)
shape.fill_opacity = 1.0
scene.add(eq, shape)

slide, hold, fade = scene.beat(1.0, label="slide"), scene.beat(0.5, label="hold"), scene.beat(0.5, label="fade")
scene.timeline = scene.seq(slide, hold, fade)
# Clip-local seconds t over the 1 s slide: from x = -6 to 0, easing out.
shape.follow("translation", lambda t: (-6.0 * (1.0 - t) ** 2, -1.5, 0.0), during=slide)
for node in (eq, shape):
    node.follow("opacity", lambda t: 1.0 - 1.6 * t, during=fade)

if __name__ == "__main__":
    palladion.run(scene)
