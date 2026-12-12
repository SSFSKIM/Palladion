"""The Succession turns table (the frame-clock plan's section 10; C3's cut of 2026-12-12): for each row, a
pair of direct members of one Succession that write one object in turn, a real Scene of the pinned
release run with the owner's typical schedule for that pair (V10's writers record, family_count.py), and
what the run covered. The build's frames for the same scenes are compared with these, frame for frame,
N and visibility included, by test_frame_clock.py's table tests.
Each block is one scene at 30 fps: the subject (red) and the block's play, then a 0.1 s play of another
object (its first frame, N, is the first frame after the block's play). Per frame k (drawn after frame
k's update) and per subject: on or off the scene, its centre, its points' box (x0, y0, x1, y1) and its
opacity (the fill's for a filled subject, the stroke's for Circumscribe's frame). Every enclosing group's
rate is linear and every Succession's lag_ratio is 1 (their defaults); each member's rate is named.
Also, for the fixture of a zero-length member (the review's P2-10): Succession(Wait(0.2), a dot along
(0, 0)->(1, 1) in 0 s, Wait(0.2)), whose one writer's finish is the only thing that moves the dot.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B succession_turns.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import numpy as np

import manim
from manim import (Scene, Square, Dot, Line, Triangle, Succession, LaggedStart, FadeIn, FadeOut, MoveAlongPath,
                   Circumscribe, Wait, RED, BLUE, GREEN, RIGHT, UP, rate_functions, tempconfig)

FPS = 30
r9 = lambda v: round(float(v), 9)
smooth, linear, ease_in_quad = rate_functions.smooth, rate_functions.linear, rate_functions.ease_in_quad
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
along = lambda d, a, b, r, rate=linear: MoveAlongPath(d, Line([*a, 0], [*b, 0]), run_time=r, rate_func=rate)
sq = lambda c=RED: Square(side_length=0.5, color=c, fill_opacity=1, stroke_width=0)
dot = lambda c=RED: Dot(color=c)


BLOCKS = {}


def block(name, covered):
    def put(make):
        BLOCKS[name] = (make, covered)
        return make
    return put


@block("Create->FadeOut, Circumscribe alone",
       "Circumscribe(fade_out=True, run_time=1.4, stroke_width=0.01): Create then FadeOut of its frame, 0.7 s each, "
       "smooth; a blue square, its frame red")
def b1(sc):
    a = sq(BLUE)
    sc.add(a)
    c = Circumscribe(a, fade_out=True, run_time=1.4, stroke_width=0.01, color=RED)
    return [c], {"red": c.animations[0].mobject}


@block("Create->FadeOut, two Circumscribes in a LaggedStart",
       "LaggedStart(Circumscribe(a, fade_out=True, run_time=1.2), the same of b, lag_ratio=0.5), linear: Create "
       "then FadeOut of each frame, 0.6 s each, smooth; squares green, frames red (a's) and blue (b's)")
def b2(sc):
    a, b = sq(GREEN), sq(GREEN).shift(2 * RIGHT)
    sc.add(a, b)
    ca = Circumscribe(a, fade_out=True, run_time=1.2, stroke_width=0.01, color=RED)
    cb = Circumscribe(b, fade_out=True, run_time=1.2, stroke_width=0.01, color=BLUE)
    return [LaggedStart(ca, cb, lag_ratio=0.5)], {"red": ca.animations[0].mobject, "blue": cb.animations[0].mobject}


@block("FadeIn->FadeOut", "Succession(FadeIn(a, 0.1 s), Wait(1.35), FadeOut(a, 0.15 s)), each smooth; a filled square")
def b3(sc):
    a = sq()
    return [Succession(FadeIn(a, run_time=0.1), Wait(1.35), FadeOut(a, run_time=0.15))], {"red": a}


@block("MoveAlongPath->FadeOut",
       "Succession(a dot along (-1, 0)->(1, 0) in 1.1 s, linear; Wait(0.25); FadeOut(dot, 0.15 s), smooth)")
def b4(sc):
    d = dot()
    sc.add(d)
    return [Succession(along(d, (-1, 0), (1, 0), 1.1), Wait(0.25), FadeOut(d, run_time=0.15))], {"red": d}


@block("FadeIn->MoveAlongPath",
       "Succession(FadeIn(dot, 0.1 s), smooth; the dot along (-1, 0)->(1, 0) in 1.1 s, linear)")
def b5(sc):
    d = dot()
    return [Succession(FadeIn(d, run_time=0.1), along(d, (-1, 0), (1, 0), 1.1))], {"red": d}


@block("FadeIn->MoveAlongPath->FadeOut, the owner's shape",
       "Succession(FadeIn(dot, 0.1 s), smooth; along (-1, 0)->(1, 0) in 1.1 s, linear; Wait(0.25); FadeOut(dot, "
       "0.15 s), smooth): the three pairs of the rows above in one Succession")
def b6(sc):
    d = dot()
    return [Succession(FadeIn(d, run_time=0.1), along(d, (-1, 0), (1, 0), 1.1), Wait(0.25),
                       FadeOut(d, run_time=0.15))], {"red": d}


@block("FadeIn->MoveAlongPath->FadeOut, two in a LaggedStart",
       "LaggedStart(Succession(FadeIn(d, 0.08 s), along (-1, 0)->(1, 0) in 0.56 s, FadeOut(d, 0.08 s)), the same of "
       "e along (-1, -1)->(1, -1), lag_ratio=0.45), linear; d red, e blue")
def b7(sc):
    d, e = dot(), dot(BLUE)
    s1 = Succession(FadeIn(d, run_time=0.08), along(d, (-1, 0), (1, 0), 0.56), FadeOut(d, run_time=0.08))
    s2 = Succession(FadeIn(e, run_time=0.08), along(e, (-1, -1), (1, -1), 0.56), FadeOut(e, run_time=0.08))
    return [LaggedStart(s1, s2, lag_ratio=0.45)], {"red": d, "blue": e}


@block("builder->FadeOut, ease_in_quad",
       "Succession(a.animate(run_time=0.383, rate_func=ease_in_quad).shift(RIGHT), FadeOut(a, run_time=0.067), "
       "smooth); a filled square")
def b8(sc):
    a = sq()
    sc.add(a)
    return [Succession(a.animate(run_time=0.383, rate_func=ease_in_quad).shift(RIGHT),
                       FadeOut(a, run_time=0.067))], {"red": a}


@block("builder->FadeOut, smooth",
       "Succession(a.animate(run_time=1.0).shift(RIGHT), smooth; FadeOut(a, run_time=0.2), smooth); a filled square")
def b9(sc):
    a = sq()
    sc.add(a)
    return [Succession(a.animate(run_time=1.0).shift(RIGHT), FadeOut(a, run_time=0.2))], {"red": a}


@block("zero-length member",
       "Succession(Wait(0.2), a dot along (0, 0)->(1, 1) in 0 s, Wait(0.2)), linear")
def bz(sc):
    d = dot()
    sc.add(d)
    return [Succession(Wait(0.2), along(d, (0, 0), (1, 1), 0), Wait(0.2))], {"red": d}


def read(m, sc, stroke):
    on = m in sc.get_mobject_family_members()
    pts = m.points
    box = tuple(r9(v) for v in (pts[:, 0].min(), pts[:, 1].min(), pts[:, 0].max(), pts[:, 1].max())) \
        if len(pts) else None
    op = m.get_stroke_opacity() if stroke else m.get_fill_opacity()
    return on, tuple(r9(v) for v in m.get_center()[:2]), box, r9(op)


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
        stroke = name.startswith("Create")

        def add_frame(frame, num_frames=1):
            rows.append({c: read(m, sc, stroke) for c, m in sc.subjects.items()})
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}: covered {covered}")
    for k, row in enumerate(rows):
        print(f"  frame {k}: " + "; ".join(f"{c} {'on' if on else 'off'} centre {ctr} box {box} opacity {op}"
                                            for c, (on, ctr, box, op) in row.items()))
