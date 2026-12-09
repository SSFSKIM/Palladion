"""C6's example: a scene whose narration the materializer synthesized and locked (C6 M4).

    palladion-materializer run examples/circle_area/scene.py   # once, with a provider key: speech, then the build
    python3 examples/circle_area/scene.py --all --out <dir>    # every later build reads the lock

The narration's audio and word timestamps are the lock directory's (`scene.lock/`, entry
`narr/area`), written by `palladion-materializer run` from a real ElevenLabs synthesis; the
audio is not in git, and the gate puts it in each host's blob store (`ci/blobs/c6.json`).
Without it the build writes `requests.json` and stops, reporting the speech unbound (exit
status 4). Each shape fades in at the word that names it.

The directory is its own project (`palladion.json` here, not `examples/palladion.json`): the
examples job runs every scene as `scene.py`, and one project holds one scene of a stem
(C6-D6), so a second narrated example under `palladion-examples` would be refused.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion  # noqa: E402
from palladion import BLUE, YELLOW, Circle, FadeIn, MathTex, Parallel, Polygon, Scene, Sequential, Text  # noqa: E402

NARRATION = ("Take a circle of radius r. Unroll its thin rings into a triangle, whose base is the circumference "
             "and whose height is the radius. Its area is pi r squared.")
VOICE = {"model": "eleven_multilingual_v2", "provider": "elevenlabs", "seed": 7, "voice": "JBFqnCBsd6RMkjVDRZzb"}

scene = Scene(fps=30)
narration = scene.narrate("narr/area", NARRATION, key="narration", **VOICE)

title = Text("The area of a circle", font_size=40, key="title")
title.node.translation = (0.0, 3.3, 0.0)
circle = Circle(radius=1.5, color=BLUE, fill_opacity=0.35, key="circle")
circle.shift((-3.2, 0.2, 0.0))
triangle = Polygon((1.0, -1.3, 0.0), (5.7, -1.3, 0.0), (1.0, 0.2, 0.0), color=YELLOW, fill_opacity=0.35, key="triangle")
formula = MathTex(r"A = \tfrac{1}{2}\,(2\pi r)\,r = \pi r^2", font_size=44, key="formula")
formula.node.translation = (0.0, -2.8, 0.0)

scene.add(title)
scene.timeline = Parallel(
    narration,
    Sequential(
        FadeIn(circle, run_time=1.0, key="circle_in").at(narration.cue("circle")),
        FadeIn(triangle, run_time=1.0, key="triangle_in").at(narration.cue("triangle")),
        FadeIn(formula, run_time=1.0, key="formula_in").at(narration.cue("pi r squared")),
    ),
)

if __name__ == "__main__":
    palladion.run(scene)
