"""Spike C's morph scene (spikes/framevalues/scenes/morph_algebra at 406a2fc50), written again for
N1's M4 rows: an algebra derivation in the owner's idiom (Write, then each line morphed into the
next with ReplacementTransform, a shape morphed beside it, waits between); composed for the spike,
nothing of the owner's material. Built as an example is, through a daemon of the checkout:

    python3 cpp/scene/perf/morph_algebra/scene.py --build --out <dir>
"""
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "python"))

import palladion  # noqa: E402
from palladion import (BLUE, GREEN, YELLOW, Circle, Create, FadeIn, MathTex, ReplacementTransform,  # noqa: E402
                       Scene, Sequential, Square, SurroundingRectangle, Text, Triangle, Wait, Write)

scene = Scene(fps=30)
title = Text("Completing the square", font_size=40, key="title")
title.node.translation = (0.0, 3.2, 0.0)
lines = [r"x^2 + 6x + 5 = 0", r"x^2 + 6x = -5", r"x^2 + 6x + 9 = 4", r"(x + 3)^2 = 4", r"x + 3 = \pm 2",
         r"x = -1 \;\text{or}\; x = -5"]
eqs = [MathTex(t, font_size=48, key=f"eq{i}") for i, t in enumerate(lines)]
for e in eqs:
    e.node.translation = (1.5, 0.5, 0.0)
square = Square(side_length=2.0, color=BLUE, fill_opacity=0.3, key="square")
square.shift((-4.0, -1.5, 0.0))
circle = Circle(radius=1.1, color=GREEN, fill_opacity=0.3, key="circle")
circle.shift((-4.0, -1.5, 0.0))
triangle = Triangle(color=YELLOW, fill_opacity=0.3, key="triangle")
triangle.shift((-4.0, -1.5, 0.0))

# The first line and the square are on screen from the start: the SDK refuses a morph whose source
# family's opacity a Write changed (NotImplementedError naming it), so they are not written in.
scene.add(eqs[0], square)
steps = [Write(title, run_time=1.0, key="title_in"), Wait(1.0)]
for i in range(1, len(eqs)):
    steps += [ReplacementTransform(eqs[i - 1], eqs[i], run_time=1.0, key=f"step{i}"), Wait(1.0)]
    if i == 2:
        steps += [ReplacementTransform(square, circle, run_time=1.0, key="to_circle"), Wait(0.5)]
    if i == 4:
        steps += [ReplacementTransform(circle, triangle, run_time=1.0, key="to_triangle"), Wait(0.5)]
box = SurroundingRectangle(eqs[-1], color=YELLOW, key="box")
steps += [Create(box, run_time=0.8, key="box_in"), Wait(2.0)]
scene.timeline = Sequential(*steps)

if __name__ == "__main__":
    palladion.run(scene)
