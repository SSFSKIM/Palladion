"""The no-camera twin of `examples/camera_pixels` (C3 V10): the same content and timeline with
the camera folded into the content by hand, so that comparing the two isolates the 2D camera's
view group (C3 AD6) from everything else that draws.

    python3 tests/parity/camera/twin.py --build --out DIR    # palladion.run's flags

Everything hangs from the scene's root, a plain group (`world`). Its scale is k = H / h, its translation is
-k (cx + u STEP) and its stroke scale is k. These are written from trackers: `h` (the frame's
height) and `cx`, `cy` (the pans) play the example's zooms and pans with the same lengths and
rates, and `u` plays the dot's move. So nothing reads content, and nothing here uses
`palladion.timeline.view`. A frame of height h centred on c shows the scene's point p at
k (p - c), with strokes k times as wide, as the pinned Manim's moving camera draws them.
"""

import importlib.util
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "python"))

import palladion  # noqa: E402
from palladion import Parallel, ReplacementTransform, Scene, Sequential, ValueTracker, Wait  # noqa: E402

_spec = importlib.util.spec_from_file_location("camera_pixels_scene", ROOT / "examples/camera_pixels/scene.py")
example = importlib.util.module_from_spec(_spec)
_spec.loader.exec_module(example)


def build() -> Scene:
    E = example
    scene = Scene(fps=E.FPS)
    zigzag, square, circle, dashed, glyphs, dot = E.content()
    cx, cy = ValueTracker(0.0, key="cx"), ValueTracker(0.0, key="cy")
    h, u = ValueTracker(E.H, key="h"), ValueTracker(0.0, key="u")
    world = scene.core.root  # everything drawn hangs from it, the morph's target included
    k = E.H / h.value
    world.scale = (k, k, 1.0)
    world.translation = (-k * (cx.value + u.value * E.STEP[0]), -k * (cy.value + u.value * E.STEP[1]), 0.0)
    world.stroke_scale = k
    scene.add(cx, cy, h, u, zigzag, square, dashed, glyphs, dot)
    scene.timeline = Sequential(
        Wait(E.REST),
        Parallel(h.animate(run_time=E.ZOOM).set_value(E.ZOOM_IN),
                 cx.animate(run_time=E.ZOOM).set_value(E.P1[0]), cy.animate(run_time=E.ZOOM).set_value(E.P1[1])),
        ReplacementTransform(square, circle, run_time=E.MORPH),
        Parallel(cx.animate(run_time=E.PAN).set_value(E.D0[0]), cy.animate(run_time=E.PAN).set_value(E.D0[1])),
        Parallel(dot.animate(run_time=E.FOLLOW).shift([*E.STEP, 0.0]),
                 u.animate(run_time=E.FOLLOW).set_value(1.0), h.animate(run_time=E.FOLLOW).set_value(E.ZOOM_OUT)),
        Wait(E.END),
    )
    return scene


if __name__ == "__main__":
    palladion.run(build())
