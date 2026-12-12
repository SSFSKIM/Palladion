"""What frame N shows where a play's finishers share its edge (the frame-clock plan's partition, the
narrow form's frame-N question): in the pinned release a play ends with, per animation in list order,
finish() (interpolate(1)) then clean_up_from_scene (a remover's: removed, then interpolate(0), its begin
copy, on everything it writes). Section C: a ChangeSpeed shorter than its play, the only writer, in
writers_partition.py's 4a construction and in V10's writers-golden construction, and their crossings
(speedinfo with and without a key at 0, a linear or a smooth inner rate), with the ChangeSpeed's run time and
the inner rate function's value at 1 once wrapped. Per case: the play's frames and frame N (the next play's first frame),
then, where the case says so, what an Add of the object after the play or the next play's write on it
shows. Columns as writers_partition.py's (centre, fill opacity, on the scene or off). Run in the pinned
release's venv (tests/parity/README.md), from this directory: python -I writers_edge.py"""
import tempfile
import numpy as np
from manim import (Scene, Square, Triangle, Circle, VGroup, Dot, Line, Succession, AnimationGroup, LaggedStart,
                   Transform, Wait, FadeIn, FadeOut, Homotopy, UpdateFromAlphaFunc, Indicate, ChangeSpeed, MoveAlongPath,
                   Rotate, Create, Write, linear, smooth, ORIGIN, PI, RIGHT, UP, tempconfig)

FPS = 30
r9 = lambda v: round(float(v), 9)  # noqa: E731
LOG = []
FRAME = [0]


def trace(anim, label):
    """Log `anim`'s begin, interpolate, finish and clean-up, at the frame they happen before."""
    for name in ("begin", "interpolate", "finish", "clean_up_from_scene"):
        orig = getattr(anim, name)

        def wrapped(*args, _orig=orig, _name=name):
            LOG.append((FRAME[0], label, _name, args[0] if _name == "interpolate" else None))
            return _orig(*args)
        setattr(anim, name, wrapped)
    return anim


def summary(label):
    ev = [(f, n, a) for f, l, n, a in LOG if l == label]
    out = []
    for kind in ("begin", "finish", "clean_up_from_scene"):
        fs = [f for f, n, _ in ev if n == kind]
        if fs:
            out.append(f"{kind.replace('clean_up_from_scene', 'clean-up')} f{','.join(map(str, fs))}")
    calls = [(f, a) for f, n, a in ev if n == "interpolate"]
    runs, cur = [], []
    for f, a in calls:
        if cur and f != cur[-1][0] + 1 and f != cur[-1][0]:
            runs.append(cur); cur = []
        cur.append((f, a))
    if cur:
        runs.append(cur)
    for run in runs:
        (f0, a0), (f1, a1) = run[0], run[-1]
        out.append(f"interpolate f{f0}-f{f1} ({len(run)} calls, alpha {r9(a0)} .. {r9(a1)})")
    return "; ".join(out) if out else "never called"


def run(title, build, traced_labels):
    """`build(scene)` adds the objects, makes and traces the writers and plays; it returns the
    object read. Prints the case."""
    LOG.clear(); FRAME[0] = 0
    rows = []

    class S(Scene):
        def construct(self):
            self.obj = build(self)
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": FPS, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            m = sc.obj
            for _ in range(num_frames):
                rows.append((tuple(r9(v) for v in m.get_center()[:2]), r9(m.get_fill_opacity()),
                             m in sc.get_mobject_family_members()))
                FRAME[0] += 1
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{title}:")
    for lab in traced_labels:
        print(f"  {lab}: {summary(lab)}")
    for k, (c, op, on) in enumerate(rows):
        print(f"  frame {k}: centre {c}, fill opacity {op}{'' if on else ', off'}")


def obj(sc, opacity=0.5):
    a, z = Square().set_fill(opacity=opacity), Triangle().shift(3 * RIGHT)
    sc.add(a, z)
    sc.obj = a
    return a, z


def to(a, x=None, y=None, opacity=None, r=0.5, rate=smooth, label=None):
    """A Transform of `a` to a copy made now with the centre and/or fill opacity given."""
    t = a.copy()
    if x is not None or y is not None:
        c = a.get_center()
        t.move_to([c[0] if x is None else x, c[1] if y is None else y, 0])
    if opacity is not None:
        t.set_fill(opacity=opacity)
    anim = Transform(a, t, run_time=r, rate_func=rate)
    return trace(anim, label) if label else anim


def beside(sc, z, *anims, length=1.0):
    """The anims in one play beside a `length` s Indicate of z, then a 0.1 s play of z."""
    sc.play(*anims, Indicate(z, run_time=length))
    sc.play(z.animate.shift(UP), run_time=0.1)




def fo(a, r=1.0, label=None):
    return trace(FadeOut(a, run_time=r), label) if label else FadeOut(a, run_time=r)


def mv(a, r=1.0, label=None, **kw):
    b = a.animate(run_time=r, rate_func=smooth)
    b = b.set_fill(opacity=kw["opacity"]) if "opacity" in kw else b.shift(RIGHT)
    return trace(b.build(), label) if label else b


def after(sc, a, z, mode):
    """What follows the play: an Add of a (then a play of z), the next play's write on a, or a play of z."""
    if mode == "add":
        sc.add(a)
        sc.play(z.animate.shift(UP), run_time=0.1)
    elif mode == "write":
        sc.play(a.animate.shift(0.5 * UP), run_time=0.1)
    else:
        sc.play(z.animate.shift(UP), run_time=0.1)


cases = [
    ("E1 FadeOut(a, 1 s) and a.animate.shift(RIGHT) 1 s", lambda a: [fo(a, label="FadeOut"), mv(a, label="animate")]),
    ("E2 FadeOut(a, 1 s) and a.animate.set_fill(opacity=1) 1 s",
     lambda a: [fo(a, label="FadeOut"), mv(a, opacity=1, label="animate")]),
    ("E3 FadeOut(a, 0.5 s) and a.animate.shift(RIGHT) 1 s", lambda a: [fo(a, 0.5, label="FadeOut"), mv(a, label="animate")]),
    ("E4 FadeIn(a, 1 s) and a.animate.shift(RIGHT) 1 s",
     lambda a: [trace(FadeIn(a, run_time=1.0), "FadeIn"), mv(a, label="animate")]),
    ("E5 Succession(FadeOut(a, 0.3 s), Wait(0.7)) and a.animate.shift(RIGHT) 1 s",
     lambda a: [Succession(fo(a, 0.3, label="FadeOut"), Wait(0.7)), mv(a, label="animate")]),
    ("E6 a.animate.shift(RIGHT) 0.5 s (unclamped f(t) = t) and Indicate(a, 1 s)",
     lambda a: [trace(a.animate(run_time=0.5, rate_func=lambda t: t).shift(RIGHT).build(), "animate"),
                trace(Indicate(a, run_time=1.0), "Indicate")]),
]
for title, make in cases:
    for order in ("listed as written", "reversed"):
        for mode in ("add", "write"):
            def b(sc, make=make, order=order, mode=mode):
                a, z = obj(sc)
                anims = make(a)
                if order == "reversed":
                    anims = anims[::-1]
                sc.play(*anims)
                after(sc, a, z, mode)
                return a
            labels = ["FadeOut", "animate", "FadeIn", "Indicate"]
            run(f"{title} [{order}], then {'an Add of a and a play of z' if mode == 'add' else 'a.animate.shift(0.5 UP) 0.1 s'}",
                b, labels)


# ---- C. a ChangeSpeed shorter than its play, the only writer of its object --------------------------------------
for title, make_inner, info in (
        ("C1 writers_partition 4a: Transform to x=1, 0.6 s, linear, speedinfo {0: 1, 0.5: 3}",
         lambda a: to(a, x=1, r=0.6, rate=linear), {0: 1, 0.5: 3}),
        ("C2 V10's: a.animate(run_time=0.35, rate_func=smooth).shift(RIGHT), speedinfo {0.5: 2}",
         lambda a: a.animate(run_time=0.35, rate_func=smooth).shift(RIGHT).build(), {0.5: 2.0}),
        ("C3 C2 under linear", lambda a: a.animate(run_time=0.35, rate_func=linear).shift(RIGHT).build(), {0.5: 2.0}),
        ("C4 C1 under smooth", lambda a: to(a, x=1, r=0.6, rate=smooth), {0: 1, 0.5: 3}),
        ("C5 C2 with a key at 0, speedinfo {0: 1, 0.5: 2}",
         lambda a: a.animate(run_time=0.35, rate_func=smooth).shift(RIGHT).build(), {0: 1, 0.5: 2.0}),
        ("C6 C1 without a key at 0, speedinfo {0.5: 3}", lambda a: to(a, x=1, r=0.6, rate=linear), {0.5: 3})):
    def b(sc, make_inner=make_inner, info=info, title=title):
        a, z = obj(sc)
        inner = trace(make_inner(a), "inner")
        cs = trace(ChangeSpeed(inner, speedinfo=info), "ChangeSpeed")
        print(f"{title[:2]}: ChangeSpeed run_time {r9(cs.run_time)}; inner rate at 1 once wrapped {r9(inner.rate_func(1.0))}, "
              f"at 0 {r9(inner.rate_func(0.0))}")
        sc.play(cs, Wait(1.0))
        sc.play(z.animate.shift(UP), run_time=0.1)
        return a
    run(f"{title}, beside Wait(1)", b, ["inner", "ChangeSpeed"])

# ---- C7, C8: the ChangeSpeed in a play of its own (the remedy's shape) -------------------------------------------
for title, rate in (("C7 C2 in a play of its own", smooth), ("C8 C3 in a play of its own", linear)):
    def b(sc, rate=rate):
        a, z = obj(sc)
        inner = trace(a.animate(run_time=0.35, rate_func=rate).shift(RIGHT).build(), "inner")
        sc.play(trace(ChangeSpeed(inner, speedinfo={0.5: 2.0}), "ChangeSpeed"))
        sc.play(z.animate.shift(UP), run_time=0.1)
        return a
    run(title, b, ["inner", "ChangeSpeed"])
