"""Two edges of part 1's page v3, in the pinned release at 10 fps. Frame k is drawn after frame k's update;
frame N is the first frame after the play returns (a 0.1 s play of another object, z, follows). Per frame, a's
centre (x, y), width, fill opacity, and whether it is on the scene.
G1, the gap with S = N: a 0.5 s a.animate(rate_func=linear).shift(RIGHT) listed before
Succession(Wait(0.96), Rotate(a, PI/2, run_time=0.04, rate_func=there_and_back)): the member's window begins
after the play's last frame (frame 9 is t = 0.9), so the leaf writes every frame of the play past its end.
G1u, its twin under an undecorated f(t) = t (the release's `linear` is decorated with `unit_interval`, which
clamps its argument to [0, 1], so G1's leaf holds x = 1 past its end).
G2 and G2c, the gap in a shape the SDK writes with one builder (two builders of one object share one target
in the release, writers_partition.out 906/924): at 30 fps, a 0.5 s a.animate.shift(RIGHT) under an undecorated
f(t) = t (G2) or smooth (G2c), listed before Succession(Wait(0.6), Rotate(a, PI/2, about_point=ORIGIN,
run_time=0.4)); the member writes a's centre from frame 18 to the play's end.
R1, a short later remover: FadeOut(a, run_time=0.5, rate_func=lambda t: t * (2 - t)) (a rate that turns back
past 1) beside a 1 s Indicate of another object; a's fill 1.
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I gap_edges.py"""
import tempfile
import numpy as np
from manim import (Scene, Square, Triangle, Dot, Line, AnimationGroup, LaggedStart, Succession, Transform, FadeIn,
                   FadeOut, MoveAlongPath, Rotate, Indicate, Wait, linear, there_and_back, smooth, tempconfig, ORIGIN, PI, RIGHT, UP)

FPS = [10]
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
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS[0], "pixel_width": 160,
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




for name, rate, label in (("G1", linear, "linear"), ("G1u", lambda t: t, "an undecorated f(t) = t")):
    def b(sc, rate=rate):
        a = Square().set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
        sc.play(trace(a.animate(run_time=0.5, rate_func=rate).shift(RIGHT).build(), "leaf"),
                trace(Succession(Wait(0.96), trace(Rotate(a, PI / 2, run_time=0.04, rate_func=there_and_back),
                                                   "Rotate")), "Succession"))
        after_play(sc, z)
    run(f"{name} a 0.5 s shift to x=1 under {label}, listed before Succession(Wait(0.96), Rotate(a, PI/2, "
        "run_time=0.04, rate_func=there_and_back)), 10 fps", b, calls_at=(9, 10))


FPS[0] = 30
for name, rate, label in (("G2", lambda t: t, "an undecorated f(t) = t"), ("G2c", smooth, "smooth")):
    def b(sc, rate=rate):
        a = Square().set_fill(opacity=0.5); z = observer(sc); sc.add(a); WATCH["a"] = a
        sc.play(trace(a.animate(run_time=0.5, rate_func=rate).shift(RIGHT).build(), "leaf"),
                Succession(Wait(0.6), trace(Rotate(a, PI / 2, about_point=ORIGIN, run_time=0.4), "Rotate")))
        after_play(sc, z)
    run(f"{name} a 0.5 s shift to x=1 under {label}, listed before Succession(Wait(0.6), Rotate(a, PI/2, "
        "about_point=ORIGIN, run_time=0.4)), 30 fps", b, frames={0, 14, 15, 16, 17, 18, 19, 20, 29}, calls_at=(18,))
FPS[0] = 10


def b(sc):
    a = Square().set_fill(opacity=1.0); z = observer(sc); w = Square().shift(3 * UP); sc.add(a, w); WATCH["a"] = a
    sc.play(trace(FadeOut(a, run_time=0.5, rate_func=lambda t: t * (2 - t)), "FadeOut"),
            trace(Indicate(w, run_time=1.0), "Indicate"))
    after_play(sc, z)
run("R1 FadeOut(a, run_time=0.5, rate_func=lambda t: t * (2 - t)) beside Indicate(w, run_time=1), a's fill 1, 10 fps",
    b, calls_at=(9, 10))
