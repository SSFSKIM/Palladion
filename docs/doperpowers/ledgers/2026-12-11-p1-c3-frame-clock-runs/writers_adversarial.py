"""The adversarial read's counter-cases to the partition page (F1-F6), each through a real Scene of the pinned
release, once. Frame k is drawn after frame k's update; frame N is the first frame after the play returns (a
0.1 s play of another object, z, follows each case, so row N shows what the play's finish and clean-up left).
Per frame, each named object's centre (x, y), width, fill opacity, and whether it is on the scene. Where a case
asks, the order of `interpolate` calls on a frame (the last one is the frame's writer), and an object's state
right after each animation's `begin`. Run in the pinned release's venv (tests/parity/README.md), from this
directory: python -I writers_adversarial.py"""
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


# F1
for form in ("two top-level items", "one AnimationGroup"):
    def b(sc, form=form):
        a = Square().set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
        fo = trace(FadeOut(a), "FadeOut"); tr = trace(Transform(a, a.copy().shift(RIGHT)), "Transform")
        if form == "two top-level items":
            sc.play(fo, tr)
        else:
            sc.play(trace(AnimationGroup(fo, tr), "group"))
        after_play(sc, z, readd=a)
    run(f"F1 FadeOut(a), Transform(a, a.copy().shift(RIGHT)), {form}; a re-added after the play", b, frames={0, 15, 29})


# F2a
def b(sc):
    a = Square().set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
    sc.play(trace(LaggedStart(trace(Transform(a, a.copy().shift(RIGHT)), "Transform"),
                              trace(MoveAlongPath(a, Line(2 * RIGHT, 3 * RIGHT)), "MoveAlongPath"), lag_ratio=1),
                  "LaggedStart"))
    after_play(sc, z)
run("F2a LaggedStart(Transform(a, a.copy().shift(RIGHT)), MoveAlongPath(a, Line(2 RIGHT, 3 RIGHT)), lag_ratio=1)", b,
    frames={0, 1, 29, 30, 31, 59}, calls_at=(0, 1, 30))


# F2b
def b(sc):
    a = Square().set_fill(opacity=0.6); z = observer(sc); sc.add(a); WATCH["a"] = a
    sc.play(trace(FadeIn(a), "FadeIn"), trace(FadeOut(a), "FadeOut"))
    after_play(sc, z, readd=a)
run("F2b FadeIn(a), FadeOut(a), a's fill 0.6; a re-added after the play", b, frames={0, 15, 29}, calls_at=(0,))


# F2c
def b(sc):
    a = Line(ORIGIN, RIGHT); z = observer(sc); sc.add(a); WATCH["a"] = a
    sc.play(trace(LaggedStart(trace(Rotate(a, PI / 2), "first"), trace(Rotate(a, PI / 2), "second"), lag_ratio=1,
                              rate_func=there_and_back), "LaggedStart"))
    after_play(sc, z)
run("F2c LaggedStart(Rotate(a, PI/2), Rotate(a, PI/2), lag_ratio=1, rate_func=there_and_back), a a Line, 2 s", b,
    frames={0, 15, 47}, calls_at=(0, 15, 47))


# F3
def b(sc):
    p = Line(ORIGIN, 2 * RIGHT); dot = Dot(); z = observer(sc); sc.add(p, dot); WATCH["p"] = p; WATCH["dot"] = dot
    sc.play(trace(Rotate(p, PI / 2, about_point=ORIGIN, rate_func=linear), "Rotate+"),
            trace(MoveAlongPath(dot, p, rate_func=linear), "MoveAlongPath"),
            trace(Rotate(p, -PI / 2, about_point=ORIGIN, rate_func=linear), "Rotate-"))
    after_play(sc, z)
run("F3 line p ORIGIN to 2 RIGHT; Rotate(p, PI/2, about ORIGIN), MoveAlongPath(dot, p), Rotate(p, -PI/2, about ORIGIN), linear",
    b, frames={0, 15, 29})


# F4
def b(sc):
    a = Square(side_length=2).set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
    sc.play(a.animate(rate_func=linear).scale(2), MoveAlongPath(a, Line(ORIGIN, RIGHT), rate_func=linear))
    after_play(sc, z)
run("F4 width-2 square: a.animate.scale(2), then MoveAlongPath(a, Line(ORIGIN, RIGHT)), linear, top-level", b,
    frames={0, 15, 29})


# F5a
def b(sc):
    a = Square(side_length=2).set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
    sc.play(Succession(Rotate(a, PI), a.animate(rate_func=linear).set_fill(opacity=0.8)))
    after_play(sc, z)
run("F5a width-2 square: Succession(Rotate(a, PI), a.animate(rate_func=linear).set_fill(opacity=0.8)), 1 s + 1 s", b,
    frames={0, 15, 29, 30, 45, 59})


# F5b
def b(sc):
    a = Square().set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
    sc.play(trace(FadeIn(a), "FadeIn"), trace(a.animate(rate_func=linear).set_fill(opacity=1).build(), "animate"))
    after_play(sc, z)
run("F5b a's fill 0.5: FadeIn(a) with a parallel a.animate(rate_func=linear).set_fill(opacity=1)", b, frames={0, 15, 29})


# F6
def b(sc):
    a = Square().set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
    sc.play(Succession(AnimationGroup(a.animate.shift(RIGHT)), a.animate.shift(UP)))
    after_play(sc, z)
run("F6 Succession(AnimationGroup(a.animate.shift(RIGHT)), a.animate.shift(UP)), 1 s + 1 s", b,
    frames={0, 29, 30, 45, 59})
