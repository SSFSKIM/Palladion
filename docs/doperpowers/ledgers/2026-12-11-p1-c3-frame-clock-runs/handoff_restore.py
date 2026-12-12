"""The remover restored at a Succession hand-off, the release's side (section 10's known differences): a
FadeOut member that ends before its Succession keeps its end state until the Succession's clean-up removes
its object. One scene at 10 fps: a red square of side 1 at (0, 0), filled, no stroke, on the scene; one play
of Succession(FadeOut(a, run_time=0.5), Wait(0.5)); then a 0.1 s play of another object (frame 10 is N).
Per frame k (after frame k's update): a on or off the scene and its fill opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B handoff_restore.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import Scene, Square, Triangle, Succession, FadeOut, Wait, RED, UP, tempconfig

r9 = lambda v: round(float(v), 9)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
rows = []


class S(Scene):
    def construct(self):
        z = Triangle().shift(3 * UP)
        self.a = Square(side_length=1, color=RED, fill_opacity=1, stroke_width=0)
        self.add(z, self.a)
        self.play(Succession(FadeOut(self.a, run_time=0.5), Wait(0.5)))
        self.play(z.animate.shift(UP), run_time=0.1)


with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 10, "pixel_width": 160, "pixel_height": 90,
        "dry_run": True, "disable_caching": True, "media_dir": media, "verbosity": "ERROR",
        "progress_bar": "none"}):
    sc = S(); r = sc.renderer; orig = r.add_frame

    def add_frame(frame, num_frames=1):
        rows.append((sc.a in sc.get_mobject_family_members(), r9(sc.a.get_fill_opacity())))
        return orig(frame, num_frames=num_frames)
    r.add_frame = add_frame
    sc.render()
print("Succession(FadeOut(a, 0.5 s), Wait(0.5)):")
for k, (on, op) in enumerate(rows):
    print(f"  frame {k}: a {'on' if on else 'off'} opacity {op}")
