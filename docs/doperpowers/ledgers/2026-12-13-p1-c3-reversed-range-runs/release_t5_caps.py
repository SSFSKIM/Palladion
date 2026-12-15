"""The release (Manim CE 0.20.1) on T5's shape with each cap style: a Line (-3, -1) to (2, 1), stroke width 20,
cut by hand to its proportion [0.25, 1] (pointwise_become_partial), then Create(linear, 1 s) at 60 fps, 1920x1080.
Writes each captured frame of the play as a uint8 RGB .npy under <out>/<cap>/f<k>.npy, and prints per frame the
lit pixel count (any channel > 8) and the lit pixels' box.
    python -I -B release_t5_caps.py <out>"""
import sys
from pathlib import Path
import numpy as np
from manim import config, Scene, Line, Create, linear, WHITE, CapStyleType
from manim.renderer.cairo_renderer import CairoRenderer

OUT = Path(sys.argv[1])
config.pixel_width, config.pixel_height, config.frame_rate = 1920, 1080, 60
config.write_to_movie = False
config.disable_caching = True
config.media_dir = str(OUT / "media")
frames: list = []
_orig = CairoRenderer.add_frame
def add_frame(self, frame, num_frames=1):
    frames.append(np.array(frame[:, :, :3], dtype=np.uint8))
    return _orig(self, frame, num_frames)
CairoRenderer.add_frame = add_frame

CAPS = {"butt": CapStyleType.BUTT, "round": CapStyleType.ROUND, "square": CapStyleType.SQUARE}
for name, cap in CAPS.items():
    frames.clear()
    class T5(Scene):
        def construct(self):
            whole = Line((-3.0, -1.0, 0.0), (2.0, 1.0, 0.0), color=WHITE, stroke_width=20)
            cut = whole.copy()
            cut.pointwise_become_partial(whole, 0.25, 1.0)
            cut.set_cap_style(cap)
            self.play(Create(cut, rate_func=linear, run_time=1.0))
    T5().render()
    d = OUT / name
    d.mkdir(parents=True, exist_ok=True)
    print(f"{name}: {len(frames)} frames captured")
    for k, f in enumerate(frames):
        np.save(d / f"f{k}.npy", f)
        lit = np.argwhere(f.max(axis=2) > 8)
        box = (f"x {lit[:, 1].min()}..{lit[:, 1].max()}, y {lit[:, 0].min()}..{lit[:, 0].max()}" if len(lit) else "-")
        if k <= 16 or k % 15 == 0 or k == len(frames) - 1:
            print(f"  frame {k:2d}: lit {len(lit):6d}  box {box}")
