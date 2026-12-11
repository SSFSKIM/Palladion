"""An undecorated rate function under a leaf shorter than its play: the in-play overshoot past alpha 1,
and the value after the play, where finish() interpolates at alpha 1 (scene.py:1376-1378, animation.py:216-226).
The play's run time is 0.25 s (7.5 frames: 8 frames by np.arange), so the child's length (8/30 s) is not its run time.
Printed: x of the short leaf's dot at every frame written, then the frames of a following 0.1 s play.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I snap.py"""
import tempfile
import numpy as np
from manim import Scene, Dot, Square, RIGHT, UP, tempconfig
FPS = 30
for name, rf in (("f(t) = t", lambda t: t), ("f(t) = t*t", lambda t: t * t)):
    rows = []
    class S(Scene):
        def construct(self):
            a, b, c = Dot(), Square(), Square(); self.add(a, b, c); self.a = a
            self.play(a.animate(run_time=0.2, rate_func=rf).shift(RIGHT), b.animate(run_time=0.25).shift(UP))
            self.play(c.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160, "pixel_height": 90,
            "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame
        def add_frame(frame, num_frames=1):
            rows.append(round(float(sc.a.get_center()[0]), 6)); return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    n = len(np.arange(0, 0.25, 1 / FPS))
    pred = [round(float(rf((k / FPS) / 0.2)), 6) for k in range(n)]
    # the plan's alpha: where(eq(p,1), 1, p * (N*T) / R_leaf), p = k/N on the child's frames
    plan = [round(float(rf(1.0 if k == n else (k / n) * (n / FPS) / 0.2)), 6) for k in range(n + 1)]
    print(f"{name}: play of 0.25 s = {n} frames; x at frames 0..{n-1} then the next play's frames: {rows}")
    print(f"   Manim f((k/30)/0.2) at k < {n}: {pred}; equal to the run: {rows[:n] == pred}")
    print(f"   the plan's alpha, frames 0..{n} (frame {n} = the next play's first frame, alpha 1): {plan};"
          f" equal to the run: {plan == rows[:n + 1]}")
    wrong = [round(float(rf((k / n) * 0.25 / 0.2)), 6) for k in range(n)]
    print(f"   with the authored run time 0.25 s in place of the child's length {n}/30 s: {wrong};"
          f" equal to the run: {wrong == rows[:n]}")
