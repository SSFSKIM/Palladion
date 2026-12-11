"""Golden: the pinned Manim CE 0.20.1's frames of `examples/camera_pixels`, read with the
registered measure (C3 V10, the 2D camera in pixels).

    cd <scratch> && ~/.local/share/palladion-spikes/s2/venv/bin/python -I <repo>/tests/parity/generators/v10_camera.py [--keep DIR]

Needs LaTeX and dvisvgm (`MathTex`). Run it from a scratch directory: Manim writes `media/`
where it runs. The scene below is `examples/camera_pixels/scene.py` written by hand as a
`MovingCameraScene`, its numbers the example's own constants (`registered.constants`). The pans move the frame (`frame.animate.move_to(..).set(height=..)`).
The follow adds the frame to the scene with an updater that moves it to the dot, and zooms
with `suspend_mobject_updating=False`, so the updater keeps it on the dot while it zooms. It
renders at 1920 x 1080 and 30 fps on black, checks the frame count and that no pixel mixes two
inks, and reads each registered frame with `measure.read`, one reading per colour.

Each case is one registered frame: `frame` (its index), `camera` (the frame's centre x, y and
height, as Manim holds them), and `readings`, one per colour of `COLOURS`, each
`[x, y, width, height, plateau, level]` (level NaN where the ink has no interior) or null.
`--keep DIR` writes the registered frames as PNG (outside the repository).
"""

from __future__ import annotations

import argparse
import math
import pathlib
import sys
import tempfile

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[3]
sys.path[:0] = [str(ROOT / "tests/parity"), str(ROOT / "tests/parity/generators"), str(ROOT / "tests/parity/camera")]

import manim  # noqa: E402
from manim import (PURE_BLUE, PURE_GREEN, PURE_RED, WHITE, Circle, DashedVMobject, Dot, MathTex,  # noqa: E402
                   MovingCameraScene, ReplacementTransform, Square, VMobject, tempconfig)

import measure  # noqa: E402
import registered  # noqa: E402
from _golden import f64, write  # noqa: E402

assert manim.__version__ == "0.20.1", manim.__version__


K = registered.constants()
P1, D0, STEP = K["P1"], K["D0"], K["STEP"]


def at(dx, dy):
    return [P1[0] + dx, P1[1] + dy, 0.0]


class CameraInPixels(MovingCameraScene):
    def construct(self):
        frame = self.camera.frame
        zigzag = VMobject(color=PURE_RED, stroke_width=6).set_points_as_corners(
            [at(-1.55, -0.55), at(-1.2, 0.55), at(-0.85, -0.4), at(-0.5, 0.6)])
        square = Square(side_length=0.6, color=PURE_BLUE, fill_opacity=1, stroke_width=0).move_to(at(0.0, 0.3))
        circle = Circle(radius=0.33, color=PURE_BLUE, fill_opacity=1, stroke_width=0).move_to(at(0.0, 0.3))
        dashed = DashedVMobject(Circle(radius=0.33, color=PURE_GREEN, stroke_width=4).move_to(at(1.0, 0.3)),
                                num_dashes=10)
        glyphs = MathTex("a^2+b^2", font_size=30, color=WHITE).move_to(at(0.45, -0.5))
        dot = Dot([*D0, 0.0], radius=0.1, color=PURE_RED)
        self.add(zigzag, square, dashed, glyphs, dot)
        self.wait(K["REST"])
        self.play(frame.animate.move_to([*P1, 0.0]).set(height=K["ZOOM_IN"]), run_time=K["ZOOM"])
        self.play(ReplacementTransform(square, circle), run_time=K["MORPH"])
        self.play(frame.animate.move_to([*D0, 0.0]), run_time=K["PAN"])
        self.add(frame)  # a frame's updaters run only while it is in the scene
        frame.add_updater(lambda f: f.move_to(dot))
        self.play(dot.animate.shift([*STEP, 0.0]),
                  frame.animate(suspend_mobject_updating=False).set(height=K["ZOOM_OUT"]), run_time=K["FOLLOW"])
        self.wait(K["END"])


def unmixed(image, k):
    """No pixel mixes two inks: at most one primary is lit, or all three equally (white)."""
    rgb = image[:, :, :3].astype(int)
    lit = (rgb > 2).sum(axis=2)
    grey = (rgb.max(axis=2) - rgb.min(axis=2)) <= 1
    mixed = int(((lit > 1) & ~grey).sum())
    if mixed:
        raise SystemExit(f"{mixed} pixels of frame {k} mix two inks")


def run(keep=None) -> list:
    want = set(registered.FRAMES)
    cases, state = [], {"k": 0}
    with tempfile.TemporaryDirectory() as media, tempconfig({
            "pixel_width": measure.WIDTH, "pixel_height": measure.HEIGHT, "frame_rate": K["FPS"],
            "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR",
            "progress_bar": "none", "background_color": manim.BLACK}):
        scene = CameraInPixels()
        renderer = scene.renderer

        def add_frame(frame, num_frames=1):
            renderer.time += num_frames * (1 / renderer.camera.frame_rate)
            for k in range(state["k"], state["k"] + num_frames):
                if k not in want:
                    continue
                image = np.array(frame)
                unmixed(image, k)
                f = renderer.camera.frame
                readings = []
                for colour in registered.COLOURS:
                    r = measure.read(image, colour)
                    readings.append(None if r is None else f64(
                        [r["x"], r["y"], r["width"], r["height"], r["plateau"],
                         math.nan if r["level"] is None else r["level"]]))
                cases.append({"frame": k, "camera": f64([*f.get_center()[:2], f.height]), "readings": readings})
                if keep:
                    measure.write_png(pathlib.Path(keep) / f"manim-{k:04d}.png", image[:, :, :3])
            state["k"] += num_frames

        renderer.add_frame = add_frame
        scene.render()
    if state["k"] != registered.COUNT:
        raise SystemExit(f"{state['k']} frames, registered {registered.COUNT}")
    return cases


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--keep")
    args = ap.parse_args()
    cases = run(args.keep)
    for c in cases:
        cam = np.frombuffer(__import__("base64").b64decode(c["camera"]["f64le"]), "<f8")
        print(c["frame"], "camera", np.round(cam, 4), "inks", [r is not None for r in c["readings"]])
    print("wrote", write("v10_camera", cases, __file__))


if __name__ == "__main__":
    main()
