"""Two .animate builders of one object in one play, in the pinned release: whether a method called on the
earlier builder after the later builder was made applies to the one target they share (the creation stamp's
premise, partition page v2). Case 1: `b1 = a.animate; b2 = a.animate; b1.shift(RIGHT); b2.shift(UP);
play(b1, b2)`. Case 2, its control: `play(a.animate.shift(RIGHT), a.animate.shift(UP))`. Each builder 1 s,
smooth. Frame k is drawn after frame k's update; frame N (30) is the first frame after the play returns (a
0.1 s play of another object follows). Per frame, a's centre (x, y), width, fill opacity, on the scene or off.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I builders_order.py"""
import tempfile
import numpy as np
from manim import (Scene, Square, Triangle, Dot, Line, AnimationGroup, LaggedStart, Succession, Transform, FadeIn,
                   FadeOut, MoveAlongPath, Rotate, linear, there_and_back, tempconfig, ORIGIN, PI, RIGHT, UP)

FPS = 30
r6 = lambda v: round(float(v), 6)  # noqa: E731
LOG, FRAME, WATCH = [], [0], {}


def trace(anim, label):
    """Log `anim`'s begin (with the watched objects' state just after it), interpolate (alpha), finish and
    clean-up, at the frame they happen before."""
    for name in ("begin", "interpolate", "finish", "clean_up_from_scene"):
        orig = getattr(anim, name)

        def wrapped(*args, _orig=orig, _name=name):
            out = _orig(*args)
            after = {n: state(m) for n, m in WATCH.items()} if _name == "begin" else None
            LOG.append((FRAME[0], label, _name, args[0] if _name == "interpolate" else None, after))
            return out
        setattr(anim, name, wrapped)
    return anim


def state(m):
    c = m.get_center()
    return f"centre ({r6(c[0])}, {r6(c[1])}), width {r6(m.width)}, fill {r6(m.get_fill_opacity())}"


def run(title, build, frames=None, calls_at=()):
    LOG.clear(); FRAME[0] = 0; WATCH.clear()
    rows = []

    class S(Scene):
        def construct(self):
            build(self)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            for _ in range(num_frames):
                fam = sc.get_mobject_family_members()
                rows.append({n: state(m) + ("" if m in fam else ", off") for n, m in WATCH.items()})
                FRAME[0] += 1
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{title}:")
    for f, lab, name, alpha, after in LOG:
        if name == "begin":
            print(f"  begin {lab} (before frame {f}): " + "; ".join(f"{n} {s}" for n, s in after.items()))
    for k in calls_at:
        seq = [f"{lab}({r6(a)})" for f, lab, name, a, _ in LOG if f == k and name == "interpolate"]
        print(f"  frame {k} interpolate calls in order: {', '.join(seq)}")
    N = len(rows)
    for k, row in enumerate(rows):
        if frames is None or k in frames or k >= N - 3:
            print(f"  frame {k}: " + "; ".join(f"{n} {s}" for n, s in row.items()))


def observer(sc):
    z = Triangle().shift(3 * RIGHT + 2 * UP)
    sc.add(z)
    return z


def after_play(sc, z, readd=None):
    if readd is not None:
        sc.add(readd)
    sc.play(z.animate.shift(UP), run_time=0.1)




def b(sc):
    a = Square(side_length=1.0).set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
    b1 = a.animate
    b2 = a.animate
    b1.shift(RIGHT)
    b2.shift(UP)
    sc.play(b1, b2)
    after_play(sc, z)
run("1 b1 = a.animate; b2 = a.animate; b1.shift(RIGHT); b2.shift(UP); play(b1, b2)", b)


def b(sc):
    a = Square(side_length=1.0).set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
    sc.play(a.animate.shift(RIGHT), a.animate.shift(UP))
    after_play(sc, z)
run("2 (control) play(a.animate.shift(RIGHT), a.animate.shift(UP))", b)
