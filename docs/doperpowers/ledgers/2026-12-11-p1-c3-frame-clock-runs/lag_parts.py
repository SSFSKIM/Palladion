"""Which parts the release lags (the re-read's findings 5 and 6; C3's ruling of 2026-12-12, item 3). A leaf
of the release that interpolates by parts gives part i of n the progress rate(alpha * full - i * lag), with
full = 1 + (n - 1) * lag (Animation.get_sub_alpha, unclipped), over the n family members with points of its
own mobject after any alignment: a FadeTransform's Group(m, t.copy()), a ReplacementTransform's source aligned
to its target's members, a TransformMatchingShapes' Transform of the matched pieces. A class that overrides
interpolate_mobject (MoveAlongPath) applies rate(alpha) to the whole object once. A negative lag keeps each
part's progress in [0, 1] while full >= 0 (lag >= -1 / (n - 1)) and leaves it below that.
Each block at 10 fps: a 0.5 s play (rate f(t) = t * (2 - t), which falls past 1 and is negative below 0,
unless named) and then a 0.1 s play of another object (frame 5 is N). Squares of side 0.5, filled, no
stroke: a red at (0, 0), b blue at (0, 1). Per frame k (after frame k's update) and per part named: on or off
the scene, its centre, its points' box and its fill opacity.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B lag_parts.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Circle, Triangle, VGroup, Line, FadeOut, FadeTransform, ReplacementTransform,
                   TransformMatchingShapes, MoveAlongPath, RED, BLUE, GREEN, LEFT, RIGHT, UP, tempconfig)

FPS = 10
r9 = lambda v: round(float(v), 9)
tt = lambda t: t * (2 - t)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
sq = lambda c, x, y: Square(side_length=0.5, color=c, fill_opacity=1, stroke_width=0).move_to([x, y, 0])
BLOCKS = {}


def block(name, covered):
    def put(make):
        BLOCKS[name] = (make, covered)
        return make
    return put


@block("FadeTransform(a, c), lag_ratio 0.5",
       "a red square at (0, 0) on the scene, c a green circle of radius 0.25 at (1, 0) not; parts: the group's "
       "members with points (a, then c's copy)")
def l1(sc):
    a, c = sq(RED, 0, 0), Circle(radius=0.25, color=GREEN, fill_opacity=1, stroke_width=0).move_to([1, 0, 0])
    sc.add(a)
    x = FadeTransform(a, c, run_time=0.5, lag_ratio=0.5, rate_func=tt)
    return [x], lambda: {f"part{i}": m for i, m in enumerate(x.mobject.family_members_with_points())}


@block("ReplacementTransform(a, VGroup(c, d)), lag_ratio 0.5",
       "a red square at (0, 0) on the scene; c a red square at (1, 0), d a red square at (1, 1), not; parts: a's "
       "members with points once aligned with the target's two")
def l2(sc):
    a, c, d = sq(RED, 0, 0), sq(RED, 1, 0), sq(RED, 1, 1)
    sc.add(a)
    x = ReplacementTransform(a, VGroup(c, d), run_time=0.5, lag_ratio=0.5, rate_func=tt)
    return [x], lambda: {f"part{i}": m for i, m in enumerate(a.family_members_with_points())}


@block("TransformMatchingShapes(VGroup(a, b), VGroup(c, d)), lag_ratio 0.5",
       "a and b squares at (0, 0) and (0, 1) on the scene, c and d squares at (1, 0) and (1, 1) not, all red; "
       "parts: the matched pieces' Transform's members with points")
def l3(sc):
    a, b, c, d = sq(RED, 0, 0), sq(RED, 0, 1), sq(RED, 1, 0), sq(RED, 1, 1)
    sc.add(a, b)
    x = TransformMatchingShapes(VGroup(a, b), VGroup(c, d), run_time=0.5, lag_ratio=0.5, rate_func=tt)
    return [x], lambda: {f"part{i}": m for i, m in enumerate(x.animations[0].mobject.family_members_with_points())}


@block("FadeOut(a, b), lag_ratio -0.5",
       "a red at (0, 0), b blue at (0, 1), on the scene; parts a and b (full = 0.5)")
def l4(sc):
    a, b = sq(RED, 0, 0), sq(BLUE, 0, 1)
    sc.add(a, b)
    return [FadeOut(a, b, run_time=0.5, lag_ratio=-0.5, rate_func=tt)], lambda: {"red": a, "blue": b}


@block("FadeOut(a, b), lag_ratio -2",
       "a red at (0, 0), b blue at (0, 1), on the scene; parts a and b (full = -1)")
def l5(sc):
    a, b = sq(RED, 0, 0), sq(BLUE, 0, 1)
    sc.add(a, b)
    return [FadeOut(a, b, run_time=0.5, lag_ratio=-2, rate_func=tt)], lambda: {"red": a, "blue": b}


@block("MoveAlongPath(VGroup(a, b), path), lag_ratio 0.5",
       "a red at (0, 0), b blue at (0, 1), on the scene; the group along (-1, 0)->(1, 0)")
def l6(sc):
    a, b = sq(RED, 0, 0), sq(BLUE, 0, 1)
    sc.add(a, b)
    return [MoveAlongPath(VGroup(a, b), Line(LEFT, RIGHT), run_time=0.5, lag_ratio=0.5, rate_func=tt)], \
        lambda: {"red": a, "blue": b}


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
            rows.append({c: read(m, sc) for c, m in sc.subjects().items()})
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}: covered {covered}")
    for k, row in enumerate(rows):
        print(f"  frame {k}: " + "; ".join(f"{c} {'on' if on else 'off'} centre {ctr} box {box} opacity {op}"
                                            for c, (on, ctr, box, op) in row.items()))
