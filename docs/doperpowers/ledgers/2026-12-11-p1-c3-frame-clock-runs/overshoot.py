"""Past an item's own end inside a longer play (F1's alpha after the leaf's end): does the release draw
rate(alpha > 1)? Each item is 0.2 s (or a group of 0.2 s members) under a rate function not clamped to
[0, 1] (f(t) = t as a lambda), beside a 1 s Indicate of another object (30 frames), then a 0.1 s play.
Kinds: three leaves (`.animate.shift`, a FadeIn read by its fill opacity, an UpdateFromAlphaFunc that
moves the object by its alpha), a Succession member, an AnimationGroup member and a LaggedStart member
(group rate linear, the members' own rate the lambda). Printed: the read value per frame at frames 0, 5,
6, 7, 12, 20, 29, 30 (the next play's first frame) and 31.
The FadeIn's fill opacity above 1 is the attribute the release writes; Cairo clamps it when drawing, and so
does the engine's evaluator, which clamps every opacity to [0, 1] in the frame snapshot
(cpp/eval/src/frame_snapshot.cpp:315-317, :336-340), so the drawn frames agree.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I overshoot.py"""
import tempfile
from manim import (Scene, Square, Triangle, Indicate, FadeIn, UpdateFromAlphaFunc, Succession, AnimationGroup,
                   LaggedStart, RIGHT, UP, tempconfig)

FPS = 30
f = lambda t: t  # noqa: E731
X = lambda m: round(float(m.get_center()[0]), 9)  # noqa: E731
KINDS = {
    "leaf .animate.shift": (lambda a, b: a.animate(run_time=0.2, rate_func=f).shift(RIGHT), lambda a, b: X(a)),
    "leaf FadeIn (fill opacity)": (lambda a, b: FadeIn(a, run_time=0.2, rate_func=f),
                                   lambda a, b: round(float(a.get_fill_opacity()), 9)),
    "leaf UpdateFromAlphaFunc": (lambda a, b: UpdateFromAlphaFunc(a, lambda m, t: m.move_to(t * RIGHT),
                                                                  run_time=0.2, rate_func=f), lambda a, b: X(a)),
    "Succession member (b, the last)": (
        lambda a, b: Succession(a.animate(run_time=0.2, rate_func=f).shift(RIGHT),
                                b.animate(run_time=0.2, rate_func=f).shift(RIGHT)), lambda a, b: (X(a), X(b))),
    "AnimationGroup member (a 0.2 s, b 0.4 s)": (
        lambda a, b: AnimationGroup(a.animate(run_time=0.2, rate_func=f).shift(RIGHT),
                                    b.animate(run_time=0.4, rate_func=f).shift(RIGHT)), lambda a, b: (X(a), X(b))),
    "LaggedStart member (0.2 s each, lag 0.5)": (
        lambda a, b: LaggedStart(a.animate(run_time=0.2, rate_func=f).shift(RIGHT),
                                 b.animate(run_time=0.2, rate_func=f).shift(RIGHT), lag_ratio=0.5),
        lambda a, b: (X(a), X(b))),
}
for kind, (make, read) in KINDS.items():
    rows = []

    class S(Scene):
        def construct(self):
            a, b, z, c = Square().set_fill(opacity=1.0), Square().shift(2 * UP), Triangle(), Square()
            self.add(a, b, z, c)
            self.ab = (a, b)
            self.play(make(a, b), Indicate(z, run_time=1))
            self.play(c.animate.shift(UP), run_time=0.1)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.append(read(*sc.ab)); return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{kind}:")
    for k in (0, 5, 6, 7, 12, 20, 29, 30, 31):
        print(f"  frame {k}: {rows[k]}")
