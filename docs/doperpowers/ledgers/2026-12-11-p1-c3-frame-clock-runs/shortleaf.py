"""A leaf shorter than its play: its position at each frame (F1's min(1, t/R_leaf)), under linear and smooth.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I shortleaf.py"""
import tempfile
from manim import Scene, Dot, Square, RIGHT, UP, linear, smooth, tempconfig
for name, rf in (("linear", linear), ("smooth", smooth), ("lambda t: t (no @unit_interval)", lambda t: t)):
    rows = []
    class S(Scene):
        def construct(self):
            a, b = Dot(), Square(); self.add(a, b)
            self.a = a
            self.play(a.animate(run_time=0.2, rate_func=rf).shift(RIGHT), b.animate(run_time=0.3).shift(UP))
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160, "pixel_height": 90,
            "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame
        def add_frame(frame, num_frames=1):
            rows.append(round(float(sc.a.get_center()[0]), 6)); return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}: x of the 0.2 s leaf at frames 0..8 of a 0.3 s play (9 frames):", rows)
