"""Does a play of Manim's Add (run_time 0) make frames, and do updaters see a boundary?
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I instant.py"""
import tempfile
from manim import Scene, Dot, Square, Add, RIGHT, tempconfig
rows = []
class S(Scene):
    def construct(self):
        d, s, e = Dot(), Square(), Dot()
        d.add_updater(lambda m, dt: rows.append(("dt", float(dt))))
        self.add(d, s)
        self.play(s.animate.shift(RIGHT), run_time=0.1); rows.append(("-- after play 0.1",))
        try:
            self.play(Add(e)); rows.append(("-- after play(Add(e))",))
        except Exception as x:
            rows.append(("play(Add(e)) raised", type(x).__name__, str(x)[:120]))
        self.add(e); rows.append(("-- after self.add(e)",))
        self.play(s.animate.shift(-RIGHT), run_time=0.1)
with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 30, "pixel_width": 160, "pixel_height": 90,
        "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR", "progress_bar": "none"}):
    sc = S(); r = sc.renderer; orig = r.add_frame
    def add_frame(frame, num_frames=1):
        rows.append(("frame", num_frames)); return orig(frame, num_frames=num_frames)
    r.add_frame = add_frame
    sc.render()
for x in rows: print(x)
