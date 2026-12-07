"""K9.b's fixture: one scene that crosses every seam C1 built (C1 FD3, G4).

    python3 examples/foundation_seams/scene.py --all --out <dir>

A parabola and its right-endpoint staircase on axes, a table of Riemann sums laid out by the
build (a grid of equations) and a caption (a flex row), revealed at words of the narration,
whose audio and word timestamps come from the scene's lock directory (`scene.lock/`, C6's
s4-narration entry under this scene's id). A dot springs to the curve's end at "limit". The
curve is traced to ExprIR; the staircase calls math.ceil, so it is sampled at build. One
label is placed off the frame on purpose: lint reports it (OFF_FRAME) at its line.

The audio is not in git: the gate delivers it to the host's blob store (ci/blobs/k9.json).
"""

import math
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion  # noqa: E402
from palladion import (BLUE, GREY_B, WHITE, YELLOW, Axes, FadeIn, Flex, Grid, MathTex, Mobject,  # noqa: E402
                       Parallel, Scene, Sequential, SpringTo, Text, Wait)
from palladion.core import Group, Path as Shape  # noqa: E402

# The narration's request: C6's s4-narration entry, reused under this scene's id (the request
# hash covers neither the project nor the scene, so the entry binds as it stands).
NARRATION = (
    "Here is a curve, the graph of f of x equals x squared, drawn from x equals zero out to x equals two. "
    "Suppose we want the area trapped between this curve and the horizontal axis. There is no rectangle or "
    "triangle with that shape, so we cheat. We slice the region into thin vertical strips, each one of width "
    "delta x, and we pretend every strip is a rectangle whose height is the value of the function at its right "
    "edge. With four strips the rectangles overshoot the curve, and their total area comes out to three point "
    "seven five. With eight strips the overshoot shrinks, and the total drops to three point one eight. With a "
    "hundred strips the staircase hugs the parabola so tightly that you can barely see the gaps, and the sum is "
    "two point six eight. Notice the pattern: every time we double the number of strips, the error is roughly "
    "cut in half. That is the signature of a limit."
)
VOICE = {"model": "eleven_multilingual_v2", "provider": "elevenlabs", "seed": 42, "voice": "JBFqnCBsd6RMkjVDRZzb"}

K = 4 * (math.sqrt(2) - 1) / 3  # a quarter circle's cubic handle


def disc(r: float, key: str) -> Mobject:
    pts = [(r, 0), (r, K * r), (K * r, r), (0, r), (-K * r, r), (-r, K * r), (-r, 0), (-r, -K * r), (-K * r, -r),
           (0, -r), (K * r, -r), (r, -K * r), (r, 0)]
    return Mobject(Shape([0, 3, 3, 3, 3, 4], pts, key=key))


def right_sum(n: int) -> float:
    return sum((2 * i / n) ** 2 for i in range(1, n + 1)) * 2 / n


scene = Scene(fps=30)
narration = scene.narrate("narr/seams", NARRATION, key="narration", **VOICE)

# The graph: axes, the traced curve and the sampled staircase, moved together.
axes = Axes(x_range=(0, 2.25, 0.5), y_range=(0, 4.5, 1), x_length=6, y_length=5.5, key="axes")
curve = axes.plot(lambda x: x * x, x_range=(0, 2), key="curve", color=YELLOW)
# Four strips' right endpoints: the height of each strip is f at its right edge.
stairs = axes.plot(lambda x: (math.ceil(2 * x) / 2) ** 2, x_range=(0, 2), samples=801, key="stairs", color=BLUE)
graph = Mobject(Group(axes.node, stairs.node, curve.node, key="graph"))
graph_at = (-3.2, -0.6, 0.0)
graph.node.translation = graph_at

title = Text("Area under a parabola", font_size=40, key="title")
title.node.translation = (-6.6, 3.3, 0.0)

# The table of sums, laid out by the build: a grid of equations, header row first. It fades in
# whole: an item of a container on screen cannot yet be revealed on its own (sent to C3; with
# that change each row would fade in at its own cue, "four", "eight" and "hundred strips").
cells = [MathTex("n", key="h_n"), MathTex("S_n", key="h_s")]
for n in (4, 8, 100):
    cells += [MathTex(str(n), key=f"n{n}"), MathTex(f"{right_sum(n):.2f}", key=f"s{n}")]
table = Grid(*cells, columns=2, column_gap=0.9, row_gap=0.3, key="table")
table.node.translation = (3.6, 0.9, 0.0)

# The caption, a flex row of three equations centred on their axis.
caption = Flex(MathTex(r"\int_0^2 x^2\,dx", key="integral"), MathTex("=", key="equals"),
               MathTex(r"\frac{8}{3}", key="value", color=YELLOW), align="center", gap=0.25, key="caption")
caption.node.translation = (3.6, -2.3, 0.0)

# The dot: on the curve's start, springing to its end.
dot = disc(0.09, "dot")
dot.node.fill_color, dot.node.fill_opacity = WHITE, 1.0
start = axes.c2p(0, 0)
end = axes.c2p(2, 4)
dot.node.translation = (graph_at[0] + start[0], graph_at[1] + start[1], 0.0)

# Seeded: wholly off the frame, for lint's OFF_FRAME at this line.
stray = Text("off the frame", font_size=30, color=GREY_B, key="stray")
stray.node.translation = (12.0, 0.0, 0.0)

scene.add(graph, title, dot, stray)
scene.timeline = Parallel(
    narration,
    Sequential(
        Wait(0.5),
        FadeIn(table, run_time=1.0, key="table_in").at(narration.cue("four strips")),
        FadeIn(caption, run_time=1.0, key="caption_in").at(narration.cue("limit")),
    ),
    SpringTo(dot, (graph_at[0] + end[0], graph_at[1] + end[1]), stiffness=60, damping=7,
             key="dot_spring").at(narration.cue("signature")),
)

if __name__ == "__main__":
    palladion.run(scene)
