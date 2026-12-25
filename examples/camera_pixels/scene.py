"""The 2D camera in pixels (C3 V10): content a camera can draw wrongly, under a zoom to 4x with
a pan, and then a stretch where the camera's centre follows a moving dot while it zooms out.

    python3 examples/camera_pixels/scene.py --all --out <dir>

The content is a cluster around `P1`, each kind of ink in one colour, so the registered parity
measure (`tests/parity/measure.py`) reads each kind as one box:

- red: an open zigzag, stroked (mitred joins, flat ends), and the dot the camera follows;
- green: a dashed circle;
- blue: a filled square that morphs into a filled circle (`ReplacementTransform`);
- white: typeset glyphs.

The camera's frame follows values for the whole scene. Its centre is two trackers, which the pans
animate, plus the dot's displacement from where it rests, which only the follow moves. Its height is a
third, so that a zoom goes evenly in the height as Manim's does (`frame.animate.set(height=2)`
goes by ratio, each halving in the same time). The same scene drawn by the pinned Manim is
`tests/parity/generators/v10_camera.py`, and the same content with the camera folded in by
hand is `tests/parity/camera/twin.py`. Both are compared with this scene by
`tests/parity/camera/compare.py`.
"""

import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[2] / "python"))

import palladion  # noqa: E402
from palladion import (PURE_BLUE, PURE_GREEN, PURE_RED, WHITE, Circle, DashedVMobject, Dot, MathTex,  # noqa: E402
                       Parallel, Scene, ReplacementTransform, Sequential, Square, ValueTracker, VMobject, Wait)

FPS = 30
H = 8.0                          # the frame's height at rest
P1 = (-2.0, 1.0)                 # the cluster's centre, where the zoom goes
D0 = (P1[0] + 1.6, P1[1] - 0.8)  # where the followed dot rests; the pan at 4x ends there
STEP = (-1.4, -0.4)              # the dot's move while the camera follows it
ZOOM_IN, ZOOM_OUT = 2.0, 4.0     # frame heights: 4x, then 2x
# The timeline, in seconds: rest, zoom to 4x with a pan to P1, morph, pan to the dot, follow, rest.
REST, ZOOM, MORPH, PAN, FOLLOW, END = 0.5, 1.5, 1.0, 1.0, 1.5, 0.5


def at(dx, dy):
    return [P1[0] + dx, P1[1] + dy, 0.0]


def content():
    """The cluster, in the scene's coordinates: (zigzag, square, circle, dashed, glyphs, dot)."""
    zigzag = VMobject(color=PURE_RED, stroke_width=6, key="zigzag").set_points_as_corners(
        [at(-1.55, -0.55), at(-1.2, 0.55), at(-0.85, -0.4), at(-0.5, 0.6)])
    square = Square(side_length=0.6, color=PURE_BLUE, fill_opacity=1, stroke_width=0, key="square").move_to(at(0.0, 0.3))
    circle = Circle(radius=0.33, color=PURE_BLUE, fill_opacity=1, stroke_width=0, key="circle").move_to(at(0.0, 0.3))
    dashed = DashedVMobject(Circle(radius=0.33, color=PURE_GREEN, stroke_width=4).move_to(at(1.0, 0.3)), num_dashes=10)
    glyphs = MathTex("a^2+b^2", font_size=30, color=WHITE, key="glyphs").move_to(at(0.45, -0.5))
    dot = Dot(D0 + (0.0,), radius=0.1, color=PURE_RED, key="dot")
    return zigzag, square, circle, dashed, glyphs, dot


def build() -> Scene:
    scene = Scene(fps=FPS)
    zigzag, square, circle, dashed, glyphs, dot = content()
    cx, cy, height = ValueTracker(0.0, key="cx"), ValueTracker(0.0, key="cy"), ValueTracker(H, key="height")
    scene.add(cx, cy, height, zigzag, square, dashed, glyphs, dot)
    here = dot.live.get_center()
    scene.camera.frame.move_to((cx.value + here[0] - D0[0], cy.value + here[1] - D0[1], 0.0)).set(height=height.value)
    scene.timeline = Sequential(
        Wait(REST, key="rest"),
        Parallel(height.animate(run_time=ZOOM).set_value(ZOOM_IN),
                 cx.animate(run_time=ZOOM).set_value(P1[0]), cy.animate(run_time=ZOOM).set_value(P1[1])),
        ReplacementTransform(square, circle, run_time=MORPH, key="morph"),
        Parallel(cx.animate(run_time=PAN).set_value(D0[0]), cy.animate(run_time=PAN).set_value(D0[1])),
        Parallel(dot.animate(run_time=FOLLOW).shift([*STEP, 0.0]), height.animate(run_time=FOLLOW).set_value(ZOOM_OUT)),
        Wait(END, key="end"),
    )
    return scene


if __name__ == "__main__":
    palladion.run(build())
