"""Lagged parts against the release, the release's side of a both-clock check (C3's ruling of 2026-12-12 on
the fourth read: part 1 answers only for what the option creates; a difference the default clock shows
identically belongs to trunk). Four cases at 10 fps, each a 1 s play (0.5 s for the fourth) and then a 0.1 s
play of another object (its first frame is N); f(t) = t * (2 - t). Squares of side 0.5, filled, no stroke.
- "group": AnimationGroup(FadeOut(a, b, e, lag_ratio=0.5), FadeOut(c, d, lag_ratio=0.5, rate f)); a, b, e,
  c, d at x = -2, -1, 0, 1, 2 (y 0), d filled at 0.4, the others at 1. Per frame: each fill opacity.
- "tfc": TransformFromCopy(VGroup(a, b), VGroup(c, d), lag_ratio=-0.5, rate f); a at (0, 0) and b at (0, 1)
  on the scene, c at (2, 0) and d at (2, 1) not. Per frame: c's and d's centres.
- "dashes": FadeOut(p, q, lag_ratio=-0.1, rate f), p and q DashedVMobject(Line, num_dashes=8) from x -2 to 2
  at y 0 and y 1, on the scene. Per frame: each dash's stroke opacity, p's then q's.
- "lag_subalpha": FadeOut(a, b, run_time=0.5, lag_ratio=0.5, rate f), a at (0, 0), b at (0, 1) (as
  lag_subalpha.out). Per frame: each fill opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B lag_both_clocks.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Line, Triangle, VGroup, DashedVMobject, AnimationGroup, FadeOut,
                   TransformFromCopy, RED, UP, tempconfig)

f = lambda t: t * (2 - t)
r3 = lambda v: round(float(v), 3)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
sq = lambda x, y, op=1.0: Square(side_length=0.5, color=RED, fill_opacity=op, stroke_width=0).move_to([x, y, 0])


def group(sc):
    a, b, e, c, d = sq(-2, 0), sq(-1, 0), sq(0, 0), sq(1, 0), sq(2, 0, 0.4)
    sc.add(a, b, e, c, d)
    return AnimationGroup(FadeOut(a, b, e, lag_ratio=0.5), FadeOut(c, d, lag_ratio=0.5, rate_func=f)), \
        lambda: " ".join(f"{n}={r3(m.get_fill_opacity())}" for n, m in zip("abecd", (a, b, e, c, d)))


def tfc(sc):
    a, b, c, d = sq(0, 0), sq(0, 1), sq(2, 0), sq(2, 1)
    sc.add(a, b)
    return TransformFromCopy(VGroup(a, b), VGroup(c, d), lag_ratio=-0.5, rate_func=f), \
        lambda: " ".join(f"{n}=({r3(m.get_center()[0])}, {r3(m.get_center()[1])})" for n, m in (("c", c), ("d", d)))


def dashes(sc):
    p = DashedVMobject(Line([-2, 0, 0], [2, 0, 0], color=RED), num_dashes=8)
    q = DashedVMobject(Line([-2, 1, 0], [2, 1, 0], color=RED), num_dashes=8)
    sc.add(p, q)
    return FadeOut(p, q, lag_ratio=-0.1, rate_func=f), \
        lambda: " | ".join(" ".join(str(r3(m.get_stroke_opacity())) for m in g.submobjects) for g in (p, q))


def lag_subalpha(sc):
    a, b = sq(0, 0), sq(0, 1)
    sc.add(a, b)
    return FadeOut(a, b, run_time=0.5, lag_ratio=0.5, rate_func=f), \
        lambda: f"a={r3(a.get_fill_opacity())} b={r3(b.get_fill_opacity())}"


for name, make in (("group", group), ("tfc", tfc), ("dashes", dashes), ("lag_subalpha", lag_subalpha)):
    rows = []

    class S(Scene):
        def construct(self):
            z = Triangle().shift(3 * UP)
            self.add(z)
            anim, self.read = make(self)
            self.play(anim)
            self.play(z.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": 10, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.append(sc.read())
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}:")
    for k, row in enumerate(rows):
        print(f"  frame {k}: {row}")
