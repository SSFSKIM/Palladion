"""A lagged animation over several parts feeds each part's progress past 1 (and below 0) to its rate
function, in the pinned release (the review's P2-4; C3's cut (d)): Animation.get_sub_alpha returns
rate_func(alpha * full_length - index * lag_ratio), unclipped, with full_length = 1 + (n - 1) * lag_ratio over
the n family members with points. So the first part reaches progress full_length > 1 at the play's last
frame (alpha 1), for any class that interpolates by parts. Shown at 10 fps on two squares a (red) and b
(blue), run_time 0.5 s, lag_ratio 0.5, under f(t) = t * (2 - t) (undecorated: it falls past 1) and under
smooth (decorated with unit_interval: it holds 1 past 1), for FadeOut(a, b), FadeIn(a, b) and
VGroup(a, b).animate.shift(RIGHT); then a 0.1 s play of another object (frame 5 is the play's end, N).
Per frame: each square's fill opacity and centre x, on or off the scene.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B lag_subalpha.py"""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Triangle, VGroup, FadeIn, FadeOut, RED, BLUE, RIGHT, UP, rate_functions,
                   tempconfig)

print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
r6 = lambda v: round(float(v), 6)
RATES = {"t(2-t)": lambda t: t * (2 - t), "smooth": rate_functions.smooth}
KINDS = {
    "FadeOut(a, b)": lambda a, b, rf: FadeOut(a, b, run_time=0.5, lag_ratio=0.5, rate_func=rf),
    "FadeIn(a, b)": lambda a, b, rf: FadeIn(a, b, run_time=0.5, lag_ratio=0.5, rate_func=rf),
    "VGroup(a, b).animate.shift(RIGHT)": lambda a, b, rf: VGroup(a, b).animate(run_time=0.5, lag_ratio=0.5,
                                                                              rate_func=rf).shift(RIGHT),
}
for kind, make in KINDS.items():
    for rname, rf in RATES.items():
        rows = []

        class S(Scene):
            def construct(self):
                a = Square(side_length=0.5, color=RED, fill_opacity=1, stroke_width=0)
                b = Square(side_length=0.5, color=BLUE, fill_opacity=1, stroke_width=0).shift(UP)
                z = Triangle().shift(3 * UP)
                self.add(z)
                if not kind.startswith("FadeIn"):
                    self.add(a, b)
                self.a, self.b = a, b
                self.play(make(a, b, rf))
                self.play(z.animate.shift(UP), run_time=0.1)
        with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 10, "pixel_width": 160,
                "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
                "verbosity": "ERROR", "progress_bar": "none"}):
            sc = S(); r = sc.renderer; orig = r.add_frame

            def add_frame(frame, num_frames=1):
                fam = sc.get_mobject_family_members()
                rows.append([(m in fam, r6(m.get_fill_opacity()), r6(m.get_center()[0])) for m in (sc.a, sc.b)])
                return orig(frame, num_frames=num_frames)
            r.add_frame = add_frame
            sc.render()
        print(f"{kind} under {rname}:")
        for k, row in enumerate(rows):
            print(f"  frame {k}: " + "; ".join(f"{c} {'on' if on else 'off'} opacity {op} x {x}"
                                                for c, (on, op, x) in zip("ab", row)))
