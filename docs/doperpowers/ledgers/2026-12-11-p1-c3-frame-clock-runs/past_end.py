"""A short remover applied past its end (the re-read's finding 11; C3's ruling of 2026-12-12, item 4): the
release applies a leaf shorter than its play at alpha = t / run_time past 1 on each frame to the play's end
(Animation.interpolate does not clip). Under rate_functions.linear (decorated unit_interval: 1 past 1) a
FadeOut holds its end; under t -> t (undecorated) it takes its subject's opacity below 0, which draws
nothing. Two scenes at 10 fps: a red square of side 1 at (0, 0), filled, no stroke, on the scene; one play
of FadeOut(a, run_time=0.5) under the rate named beside Wait(1); then a 0.1 s play of another object (frame
10 is N). Per frame k (after frame k's update): a on or off the scene, its centre, its points' box and its
fill opacity; then, per frame, the rendered pixel at the frame's centre (red, green, blue; 160 x 90 over
black).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B past_end.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import Scene, Square, Triangle, FadeOut, Wait, RED, UP, rate_functions, tempconfig

r9 = lambda v: round(float(v), 9)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
RATES = {"linear": rate_functions.linear, "t -> t": lambda t: t}
for rname, rf in RATES.items():
    rows = []

    class S(Scene):
        def construct(self):
            z = Triangle().shift(3 * UP)
            self.a = Square(side_length=1, color=RED, fill_opacity=1, stroke_width=0)
            self.add(z, self.a)
            self.play(FadeOut(self.a, run_time=0.5, rate_func=rf), Wait(1))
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
                         r9(a.get_fill_opacity()), tuple(int(v) for v in frame[45, 80, :3])))
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"FadeOut(a, 0.5 s, {rname}) beside Wait(1): covered the play above, a red")
    for k, (on, ctr, box, op, _) in enumerate(rows):
        print(f"  frame {k}: a {'on' if on else 'off'} centre {ctr} box {box} opacity {op}")
    for k, row in enumerate(rows):
        print(f"  pixel {k}: {row[4]}")
