"""A short item that lags several parts (the fourth read's finding 4; C3's ruling of 2026-12-12; G4): the
release applies a leaf shorter than its play past its end on each frame to the play's end, each part at its
own progress rate(alpha * full - i * lag), unclipped. Under a positive lag and a rate function that holds its
ends every part holds its end; under a negative lag (or a rate that does not hold) a part does not. Scenes at
10 fps: squares of side 0.5, filled, no stroke, a red at (0, 0) and b blue at (0, 1), on the scene; one play of
the form named beside Wait(1); then a 0.1 s play of another object (frame 10 is N). f(t) = t * (2 - t).
Per frame k (after frame k's update) and per square: on or off the scene, its centre, its points' box and
its fill opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B short_lagged.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Triangle, AnimationGroup, Succession, FadeOut, Wait, RED, BLUE, UP,
                   rate_functions, tempconfig)

FPS = 10
r9 = lambda v: round(float(v), 9)
f = lambda t: t * (2 - t)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
sq = lambda c, x, y: Square(side_length=0.5, color=c, fill_opacity=1, stroke_width=0).move_to([x, y, 0])
BLOCKS = {}


def form(name, wrap, lag, rate, rname):
    def make(sc):
        a, b = sq(RED, 0, 0), sq(BLUE, 0, 1)
        sc.add(a, b)
        return [wrap(FadeOut(a, b, run_time=0.5, lag_ratio=lag, rate_func=rate)), Wait(1)], {"red": a, "blue": b}
    BLOCKS[name] = (make, f"play(the form beside Wait(1)): FadeOut(a, b, 0.5 s, "
                          f"lag_ratio {lag}, {rname})")


for g, wrap in (("AnimationGroup", lambda x: AnimationGroup(x)), ("Succession", lambda x: Succession(x))):
    for lag in (-0.5, -1):
        form(f"{g}(FadeOut(a, b, lag {lag}, t(2-t)))", wrap, lag, f, "t(2-t)")
form("FadeOut(a, b, lag 0.5, smooth)", lambda x: x, 0.5, rate_functions.smooth, "smooth")


def read(m, sc):
    on = m in sc.get_mobject_family_members()
    pts = m.points
    box = tuple(r9(v) for v in (pts[:, 0].min(), pts[:, 1].min(), pts[:, 0].max(), pts[:, 1].max())) \
        if len(pts) else None
    return on, tuple(r9(v) for v in m.get_center()[:2]), box, r9(m.get_fill_opacity())


for name, (make, covered) in BLOCKS.items():
    rows = []

    class S(Scene):
        def construct(self):
            z = Triangle().shift(3 * UP)
            self.add(z)
            items, self.subjects = make(self)
            self.play(*items)
            self.play(z.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.append({c: read(m, sc) for c, m in sc.subjects.items()})
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}: covered {covered}")
    for k, row in enumerate(rows):
        print(f"  frame {k}: " + "; ".join(f"{c} {'on' if on else 'off'} centre {ctr} box {box} opacity {op}"
                                            for c, (on, ctr, box, op) in row.items()))
