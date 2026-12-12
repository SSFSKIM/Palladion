"""A play with one writer of an object that is not on the scene (C3's ruling of 2026-12-12, item 5: facts
only). The release adds the mobject of every animation that is not an introducer to the scene when the play
begins (Scene.add_mobjects_from_animations), a member of a Succession included, so it is drawn from the
play's first frame. Two scenes at 10 fps; a is a red square of side 1 at (0, 0), filled, no stroke, never
added by the scene; one play of the Succession named, then a 0.1 s play of another object.
Per frame k (after frame k's update): a on or off the scene, its centre, its points' box and its fill
opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B absent_writer.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import Scene, Square, Triangle, Succession, Wait, FadeOut, Indicate, RED, UP, tempconfig

r9 = lambda v: round(float(v), 9)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
BLOCKS = {"Succession(Wait(0.5), FadeOut(a))": lambda a: Succession(Wait(0.5), FadeOut(a)),
          "Succession(Wait(0.5), Indicate(a))": lambda a: Succession(Wait(0.5), Indicate(a))}
for name, make in BLOCKS.items():
    rows = []

    class S(Scene):
        def construct(self):
            z = Triangle().shift(3 * UP)
            self.a = Square(side_length=1, color=RED, fill_opacity=1, stroke_width=0)
            self.add(z)
            self.play(make(self.a))
            self.play(z.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 10, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            a = sc.a
            pts = a.points
            box = tuple(r9(v) for v in (pts[:, 0].min(), pts[:, 1].min(), pts[:, 0].max(), pts[:, 1].max()))
            rows.append((a in sc.get_mobject_family_members(), tuple(r9(v) for v in a.get_center()[:2]), box,
                         r9(a.get_fill_opacity())))
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}: covered a never added; the play above, then the 0.1 s play")
    for k, (on, ctr, box, op) in enumerate(rows):
        print(f"  frame {k}: red {'on' if on else 'off'} centre {ctr} box {box} opacity {op}")
