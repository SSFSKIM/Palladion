"""Calls of a stateful updater without dt on the first frame after it is attached:
at the scene's first play, and attached between two plays. Run through the release's scene loop.
V5's probe, copied here by V5's leave.
Printed: (first frame written, frames in the write, calls since the previous write), per write.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I attach_first_frame.py"""
import tempfile
from manim import Scene, Dot, Square, RIGHT, UP, tempconfig
def run(mid):
    calls, rows, k = [0], [], [0]
    class S(Scene):
        def construct(self):
            d = Dot(); s = Square(); self.add(d, s)
            def plain(m): calls[0] += 1
            if not mid: d.add_updater(plain)
            self.play(s.animate.shift(RIGHT), run_time=0.2)
            if mid: d.add_updater(plain)
            self.play(s.animate.shift(UP), run_time=0.2)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160, "pixel_height": 90,
            "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame
        def add_frame(frame, num_frames=1):
            rows.append((k[0], num_frames, calls[0])); k[0] += num_frames; calls[0] = 0
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    return rows
print("attached before play 1:", run(False))
print("attached between plays:", run(True))
