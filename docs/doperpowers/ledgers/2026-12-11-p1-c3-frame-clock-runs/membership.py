"""Which mobjects' updaters Manim calls: only those in the scene's list (and their families).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I membership.py"""
import tempfile
from manim import Scene, Dot, Square, FadeOut, FadeIn, RIGHT, tempconfig
CALLS = {}
def tick(name):
    def f(m, dt): CALLS[name] = CALLS.get(name, 0) + 1
    return f
class M(Scene):
    def construct(self):
        s = Square(); self.add(s)
        off = Dot(); off.add_updater(tick("never added"))
        gone = Dot(); gone.add_updater(tick("faded out in play 1")); self.add(gone)
        late = Dot(); late.add_updater(tick("faded in by play 2"))
        self.play(FadeOut(gone), s.animate.shift(RIGHT), run_time=0.5)           # 15 frames
        print("after play 1 (15 frames):", dict(CALLS))
        self.play(FadeIn(late), s.animate.shift(-RIGHT), run_time=0.5)          # 15 frames
        print("after play 2 (15 frames):", dict(CALLS))
        self.wait(0.5)
        print("after wait 0.5 (15 frames, not static: 'late' is time-based and in the scene):", dict(CALLS))
with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160, "pixel_height": 90,
        "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
    M().render()
