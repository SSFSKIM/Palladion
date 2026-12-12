"""Calls of a stateful updater without dt at each boundary, around a static and a non-static wait.
Printed: for each frame write, (absolute first frame, frames in the write, calls since the previous write).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I boundary.py"""
import tempfile
from manim import Scene, Dot, Square, RIGHT, UP, tempconfig
def run(nonstatic):
    calls, rows, k = [0], [], [0]
    class S(Scene):
        def construct(self):
            d = Dot(); s = Square()
            def plain(m): calls[0] += 1
            d.add_updater(plain)
            if nonstatic: d.add_updater(lambda m, dt: None)
            self.add(d, s)
            self.play(s.animate.shift(RIGHT), run_time=0.2)   # 6 frames
            self.wait(0.2)                                    # 6 frames
            self.play(s.animate.shift(UP), run_time=0.2)      # 6 frames
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160, "pixel_height": 90,
            "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame
        def add_frame(frame, num_frames=1):
            rows.append((k[0], num_frames, calls[0])); k[0] += num_frames; calls[0] = 0
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    rows.append(("after the last frame", 0, calls[0]))
    return rows
print("static wait     :", run(False))
print("non-static wait :", run(True))
