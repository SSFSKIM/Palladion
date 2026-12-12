"""Which animation of a play writes a property on each frame, and when it takes its start value
(the frame-clock plan's finding 2, rebuilt as a partition per object and property): each writer
kind in a real Scene of the pinned release, its writes logged as the release makes them.

Per case: the play's frames, then per traced animation the frames it is begun at (`begin`, where
a Transform takes its starting copy), the frames it is interpolated at (a write of every
property its interpolation sets) with the alpha passed, the frame it is finished at (`finish`,
interpolate(1)) and cleaned up at; then per frame the object's centre (x, y) and fill opacity
after that frame's update, and whether it is on the scene. Frame N (after the play's last,
N - 1) is the first frame of the next play (a 0.1 s shift of another object): what the play's
clean-up left. An event logged at frame k happens before frame k is drawn.

Writers are Transforms to a copy of the object, or `.animate` builders, each made when the play
is written (as authors write them). Absolute targets where several writers chain on one object
(two `.animate` builders on one object share its `target`: cases A and B).

Sections: 1, writer kinds; 2, both directions (a later-listed writer that stops writing while an
earlier-listed one still writes); 3, the re-review's repros R3, R4, R6 and the gap case; 4,
clock wrappers (ChangeSpeed around a writer, around a group holding one; lag ratios); 5,
`.animate` builders on one object (V10's cases A and B; a builder on a submobject or on a
parent); 6, a Transform that changes nothing of a co-writer's property (the hypothesis that it
holds its begin copy there); 7, the set of properties each class writes: each class of the owner's
co-writer pairs beside a probe that writes the centre alone (MoveAlongPath) or the fill opacity alone
(UpdateFromAlphaFunc setting it), in both list orders, one 0.5 s play: where the probe is listed
first and the class writes that property, the probe never shows; 8, what a later writer holds of the
centre it does not move: each class as a Succession member beginning at 0.2 s (frame 6) beside the
centre probe, in both list orders: its begin copy (the probe's centre there, held), or the value its
target was made with (the centre at construction, 0), or the probe's (it does not write the centre).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I writers_partition.py"""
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


unclamped = lambda t: t  # noqa: E731

# ---- 1. writer kinds ------------------------------------------------------------------------------
print("# 1. writer kinds")
for rate_name, rate in (("smooth (clamped)", smooth), ("f(t) = t (unclamped)", unclamped)):
    def b(sc, rate=rate):
        a, z = obj(sc)
        beside(sc, z, to(a, x=1, r=0.5, rate=rate, label="leaf"))
        return a
    run(f"1a top-level leaf, 0.5 s, {rate_name}, in a 1 s play", b, ["leaf"])


def b(sc):
    a, z = obj(sc)
    beside(sc, z, trace(Succession(Wait(0.3), to(a, x=1, r=0.3, label="member"), Wait(0.4)), "Succession"))
    return a
run("1b Succession member, Succession(Wait(0.3), to x=1 in 0.3, Wait(0.4))", b, ["member", "Succession"])

for kind, make in (("AnimationGroup lag 1", lambda *m: AnimationGroup(*m, lag_ratio=1)),
                   ("LaggedStart lag 0.5", lambda *m: LaggedStart(*m, lag_ratio=0.5))):
    def b(sc, make=make):
        a, z = obj(sc)
        beside(sc, z, trace(make(Wait(0.2), to(a, x=1, r=0.3, label="member"), Wait(0.4)), "group"))
        return a
    run(f"1c {kind} member, (Wait(0.2), to x=1 in 0.3, Wait(0.4))", b, ["member", "group"])


def b(sc):
    a, z = obj(sc)
    beside(sc, z, Succession(Wait(0.2), trace(AnimationGroup(to(a, x=1, r=0.3, label="member"), Wait(0.1)), "group"),
                             Wait(0.3)))
    return a
run("1d group inside a Succession, Succession(Wait(0.2), AnimationGroup(to x=1 in 0.3, Wait(0.1)), Wait(0.3))", b,
    ["member", "group"])


def b(sc):
    a, z = obj(sc)
    beside(sc, z, AnimationGroup(trace(Succession(Wait(0.2), to(a, x=1, r=0.3, label="member")), "Succession"),
                                 Wait(0.8)))
    return a
run("1e Succession inside a group, AnimationGroup(Succession(Wait(0.2), to x=1 in 0.3), Wait(0.8))", b,
    ["member", "Succession"])

for kind, make in (("Homotopy (x + t)", lambda a: Homotopy(lambda x, y, z, t: (x + t, y, z), a, run_time=0.5)),
                   ("UpdateFromAlphaFunc (move_to(t RIGHT))",
                    lambda a: UpdateFromAlphaFunc(a, lambda m, t: m.move_to(t * RIGHT), run_time=0.5))):
    def b(sc, make=make):
        a, z = obj(sc)
        beside(sc, z, trace(make(a), "writer"))
        return a
    run(f"1f own-clip writer, {kind}, 0.5 s, in a 1 s play", b, ["writer"])

UPD = []


def b(sc):
    a, z = obj(sc)
    a.add_updater(lambda m, dt: (UPD.append(FRAME[0]), m.shift(dt * UP)))
    beside(sc, z, to(a, x=1, r=0.5, label="leaf"))
    return a
UPD.clear()
run("1g a property an updater steps (a dt updater shifting a up), beside a 0.5 s leaf on a", b, ["leaf"])
print(f"  updater called at frames: {sorted(set(UPD))}")


def b(sc):
    a, z = obj(sc)
    sc.remove(a)
    beside(sc, z, trace(Succession(Wait(0.2), trace(FadeIn(a, run_time=0.2), "FadeIn"),
                                   trace(FadeOut(a, run_time=0.2), "FadeOut"), Wait(0.2)), "Succession"))
    return a
run("1h presence, Succession(Wait(0.2), FadeIn(a, 0.2), FadeOut(a, 0.2), Wait(0.2))", b,
    ["FadeIn", "FadeOut", "Succession"])

# ---- 2. both directions ---------------------------------------------------------------------------
print("# 2. both directions: a later-listed writer stops writing while an earlier-listed one still writes")
for kind, later in (("a Succession member that finishes",
                     lambda a: Succession(Wait(0.3), to(a, y=1, r=0.2, label="later"), Wait(0.5))),
                    ("an AnimationGroup member that finishes",
                     lambda a: AnimationGroup(Wait(0.3), to(a, y=1, r=0.2, label="later"), Wait(0.5), lag_ratio=1)),
                    ("a LaggedStart member that finishes",
                     lambda a: LaggedStart(Wait(0.6), to(a, y=1, r=0.2, label="later"), Wait(0.6), lag_ratio=0.5)),
                    ("a leaf shorter than the play (it cannot finish before it)",
                     lambda a: to(a, y=1, r=0.5, label="later"))):
    def b(sc, later=later):
        a, z = obj(sc)
        sc.play(to(a, x=1, r=1.0, rate=linear, label="earlier"), later(a))
        sc.play(z.animate.shift(UP), run_time=0.1)
        return a
    run(f"2 earlier-listed: to x=1 in 1 s, linear; later-listed: {kind}", b, ["earlier", "later"])

# ---- 3. the re-review's repros and the gap case -------------------------------------------------
print("# 3. the re-review's repros")


def b(sc):
    a, z = obj(sc)
    beside(sc, z, to(a, x=1, r=0.2, label="leaf"),
           Succession(Wait(0.3), to(a, y=1, r=0.2, label="member"), Wait(0.5)))
    return a
run("R3 a 0.2 s leaf to x=1, listed before Succession(Wait(0.3), to y=1 in 0.2, Wait(0.5))", b, ["leaf", "member"])


def b(sc):
    a, z = obj(sc)
    sc.play(to(a, x=1, r=0.5, rate=unclamped, label="leaf"),
            Succession(Wait(16 / 30), to(a, y=1, r=0.5, label="member")))
    sc.play(z.animate.shift(UP), run_time=0.1)
    return a
run("R4 a 0.5 s leaf to x=1 under f(t) = t, listed before Succession(Wait(16/30), to y=1 in 0.5)", b,
    ["leaf", "member"])

for order in ("leaf, group", "group, leaf"):
    def b(sc, order=order):
        a, z = obj(sc)
        leaf = to(a, x=1, r=0.5, label="leaf")
        group = AnimationGroup(Succession(Wait(0.5), to(a, y=1, r=0.5, label="member")))
        beside(sc, z, *((leaf, group) if order == "leaf, group" else (group, leaf)))
        return a
    run(f"R6 a 0.5 s leaf to x=1 and AnimationGroup(Succession(Wait(0.5), to y=1 in 0.5)) [{order}]", b,
        ["leaf", "member"])

for rate_name, rate in (("f(t) = t", unclamped), ("smooth", smooth)):
    def b(sc, rate=rate):
        a, z = obj(sc)
        beside(sc, z, to(a, x=1, r=0.5, rate=rate, label="leaf"),
               Succession(Wait(0.6), to(a, y=1, r=0.4, label="member")))
        return a
    run(f"gap: a 0.5 s leaf to x=1 under {rate_name}, listed before Succession(Wait(0.6), to y=1 in 0.4)", b,
        ["leaf", "member"])

# ---- 4. clock wrappers ----------------------------------------------------------------------------
print("# 4. clock wrappers")


def b(sc):
    a, z = obj(sc)
    beside(sc, z, to(a, y=1, r=0.4, label="earlier"),
           trace(ChangeSpeed(to(a, x=1, r=0.6, rate=linear, label="writer"), speedinfo={0: 1, 0.5: 3}), "ChangeSpeed"))
    return a
run("4a ChangeSpeed(to x=1 in 0.6 linear, {0: 1, 0.5: 3}) listed after to y=1 in 0.4", b,
    ["earlier", "writer", "ChangeSpeed"])


def b(sc):
    a, z = obj(sc)
    beside(sc, z, to(a, y=1, r=0.2, label="earlier"),
           trace(ChangeSpeed(Succession(Wait(0.2), to(a, x=1, r=0.4, rate=linear, label="member")), speedinfo={0: 2}),
                 "ChangeSpeed"))
    return a
run("4b ChangeSpeed(Succession(Wait(0.2), to x=1 in 0.4), {0: 2}) listed after to y=1 in 0.2", b,
    ["earlier", "member", "ChangeSpeed"])

for lag in (0.25, 1.5):
    def b(sc, lag=lag):
        a, z = obj(sc)
        beside(sc, z, LaggedStart(to(a, x=1, r=0.4, label="first"), to(a, y=1, r=0.4, label="second"),
                                  lag_ratio=lag))
        return a
    run(f"4c LaggedStart(to x=1 in 0.4, to y=1 in 0.4, lag_ratio={lag})", b, ["first", "second"])

# ---- 5. .animate builders on one object ----------------------------------------------------------
print("# 5. .animate builders on one object")


def b(sc):
    a = Square(1.0, fill_opacity=0.5)
    z = Triangle().shift(3 * RIGHT)
    sc.add(a, z)
    sc.obj = a
    first, second = a.animate(run_time=0.3, rate_func=linear).shift(RIGHT), \
        a.animate(run_time=0.4, rate_func=smooth).shift(0.5 * UP)
    sc.play(trace(first.build(), "RIGHT"), trace(second.build(), "UP"))  # built once both are written, as play does
    sc.play(z.animate.shift(UP), run_time=0.1)
    return a
run("A two top-level .animate builders of one Square(1.0): shift RIGHT 0.3 s linear, shift 0.5 UP 0.4 s smooth", b,
    ["RIGHT", "UP"])


def b(sc):
    a = Square(1.0, fill_opacity=0.5)
    z = Triangle().shift(3 * RIGHT)
    sc.add(a, z)
    sc.obj = a
    first, second = a.animate(run_time=0.3, rate_func=linear).shift(RIGHT), \
        a.animate(run_time=0.3, rate_func=linear).shift(0.5 * UP)
    sc.play(Succession(trace(first.build(), "RIGHT"), trace(second.build(), "UP")))
    sc.play(z.animate.shift(UP), run_time=0.1)
    return a
run("B Succession of two .animate builders of one Square(1.0): shift RIGHT 0.3 s, shift 0.5 UP 0.3 s", b,
    ["RIGHT", "UP"])

for what in ("a submobject", "the parent"):
    def b(sc, what=what):
        a, c = Square(1.0, fill_opacity=0.5), Circle(0.3).shift(2 * UP)
        g = VGroup(a, c)
        z = Triangle().shift(3 * RIGHT)
        sc.add(g, z)
        sc.obj = a
        first = g.animate(run_time=0.5).shift(RIGHT) if what == "the parent" else a.animate(run_time=0.5).shift(RIGHT)
        second = a.animate(run_time=0.5).shift(0.5 * UP) if what == "the parent" else g.animate(run_time=0.5).shift(0.5 * UP)
        sc.play(trace(first.build(), "first"), trace(second.build(), "second"))
        sc.play(z.animate.shift(UP), run_time=0.1)
        sc.obj_c = c
        return a
    run(f"5c .animate on the group VGroup(a, c) and on a, first on {what}: first shift RIGHT, then shift 0.5 UP "
        "(a's centre read)", b, ["first", "second"])


def b(sc):
    a, d = Square(1.0, fill_opacity=0.5), Dot().shift(2 * UP)
    z = Triangle().shift(3 * RIGHT)
    sc.add(a, d, z)
    sc.obj = a
    first, second = a.animate(run_time=0.3).shift(RIGHT), d.animate(run_time=0.4).shift(UP)
    sc.play(trace(first.build(), "a RIGHT"), trace(second.build(), "d UP"))
    sc.play(z.animate.shift(UP), run_time=0.1)
    return a
run("5d .animate builders on two objects (a RIGHT, d UP): a's centre", b, ["a RIGHT", "d UP"])

for what in ("parent, then submobject", "submobject, then parent"):
    def b(sc, what=what):
        a, c = Square(1.0, fill_opacity=0.5), Circle(0.3).shift(2 * UP)
        g = VGroup(a, c)
        z = Triangle().shift(3 * RIGHT)
        sc.add(g, z)
        sc.obj = a
        on_parent = what.startswith("parent")
        first = (g if on_parent else a).animate(run_time=0.3, rate_func=linear).shift(RIGHT)
        second = (a if on_parent else g).animate(run_time=0.3, rate_func=linear).shift(0.5 * UP)
        sc.play(Succession(trace(first.build(), "first"), trace(second.build(), "second")))
        sc.play(z.animate.shift(UP), run_time=0.1)
        return a
    run(f"5e Succession of .animate builders on the group VGroup(a, c) and on a, {what}: shift RIGHT, then 0.5 UP "
        "(a's centre read)", b, ["first", "second"])

for kind, make in (("AnimationGroup lag 1", lambda *m: AnimationGroup(*m, lag_ratio=1)),
                   ("AnimationGroup lag 0", lambda *m: AnimationGroup(*m))):
    def b(sc, make=make):
        a = Square(1.0, fill_opacity=0.5)
        z = Triangle().shift(3 * RIGHT)
        sc.add(a, z)
        sc.obj = a
        first, second = a.animate(run_time=0.3, rate_func=linear).shift(RIGHT), \
            a.animate(run_time=0.3, rate_func=linear).shift(0.5 * UP)
        sc.play(make(trace(first.build(), "RIGHT"), trace(second.build(), "UP")))
        sc.play(z.animate.shift(UP), run_time=0.1)
        return a
    run(f"5f {kind} of two .animate builders of one Square(1.0): shift RIGHT 0.3 s, shift 0.5 UP 0.3 s", b,
        ["RIGHT", "UP"])


def b(sc):
    a = Square(1.0, fill_opacity=0.5)
    z = Triangle().shift(3 * RIGHT)
    sc.add(a, z)
    sc.obj = a
    first = a.animate(run_time=0.3, rate_func=linear).shift(RIGHT)
    sc.play(trace(first.build(), "RIGHT"))
    second = a.animate(run_time=0.3, rate_func=linear).shift(0.5 * UP)
    sc.play(trace(second.build(), "UP"))
    sc.play(z.animate.shift(UP), run_time=0.1)
    return a
run("5g two .animate builders of one Square(1.0) in two plays: shift RIGHT, then shift 0.5 UP", b, ["RIGHT", "UP"])

# ---- 6. a Transform that changes nothing of a co-writer's property -------------------------------
print("# 6. a Transform's target value of a property it does not change")
for order in ("shift, fade", "fade, shift"):
    def b(sc, order=order):
        a, z = obj(sc)
        shift = to(a, x=1, r=0.5, label="shift")  # its target: a copy now, opacity 0.5
        fade = Succession(Wait(0.3), to(a, opacity=1.0, r=0.4, label="fade"))  # its target: a copy now, centre (0, 0)
        beside(sc, z, *((shift, fade) if order == "shift, fade" else (fade, shift)))
        return a
    run(f"6 to x=1 in 0.5 s, and Succession(Wait(0.3), to opacity 1 in 0.4) [{order}]", b, ["shift", "fade"])

# ---- 7. the set of properties each class writes ------------------------------------------------
print("# 7. the set each class writes: beside a probe of the centre alone or the fill opacity alone")
CLASSES = {  # name: (make the animation of a, on the scene from the start)
    "FadeIn": (lambda a: FadeIn(a, run_time=0.5), False),
    "FadeOut": (lambda a: FadeOut(a, run_time=0.5), True),
    ".animate.shift(UP)": (lambda a: a.animate(run_time=0.5).shift(UP), True),
    ".animate.set_fill(opacity=1)": (lambda a: a.animate(run_time=0.5).set_fill(opacity=1.0), True),
    "MoveAlongPath(up)": (lambda a: MoveAlongPath(a, Line(ORIGIN, UP), run_time=0.5), True),
    "Rotate(PI/2)": (lambda a: Rotate(a, PI / 2, run_time=0.5), True),
    "Indicate": (lambda a: Indicate(a, run_time=0.5), True),
    "Create": (lambda a: Create(a, run_time=0.5), False),
    "Write": (lambda a: Write(a, run_time=0.5), False),
}
PROBES = {
    "centre probe (MoveAlongPath to 2 RIGHT)": lambda a: MoveAlongPath(a, Line(ORIGIN, 2 * RIGHT), run_time=0.5,
                                                                        rate_func=linear),
    "fill opacity probe (0.5 to 1)": lambda a: UpdateFromAlphaFunc(a, lambda m, t: m.set_fill(opacity=0.5 + 0.5 * t),
                                                                   run_time=0.5),
}
for cname, (make, on0) in CLASSES.items():
    for pname, probe in PROBES.items():
        for order in ("probe, class", "class, probe"):
            def b(sc, make=make, on0=on0, probe=probe, order=order):
                a, z = Square().set_fill(opacity=0.5), Triangle().shift(3 * RIGHT)
                sc.add(z)
                if on0:
                    sc.add(a)
                sc.obj = a
                x, p = make(a), probe(a)
                if hasattr(x, "build"):
                    x = x.build()
                sc.play(*((p, x) if order == "probe, class" else (x, p)))
                sc.play(z.animate.shift(UP), run_time=0.1)
                return a
            run(f"7 {cname} with the {pname} [{order}]", b, [])

# ---- 8. what a later writer holds of the centre it does not move ---------------------------------
print("# 8. a Succession member's value of the centre: its begin copy, or what its target was made with")
LATER = dict(CLASSES)
LATER["Transform to a copy made at construction (fill opacity 1)"] = (
    lambda a: Transform(a, a.copy().set_fill(opacity=1.0), run_time=0.3), True)
for cname, (make, on0) in LATER.items():
    for order in ("probe, class", "class, probe"):
        def b(sc, make=make, on0=on0, order=order, cname=cname):
            a, z = Square().set_fill(opacity=0.5), Triangle().shift(3 * RIGHT)
            sc.add(z)
            if on0:
                sc.add(a)
            sc.obj = a
            p = PROBES["centre probe (MoveAlongPath to 2 RIGHT)"](a)
            x = make(a)
            if hasattr(x, "build"):
                x = x.build()
            x.run_time = 0.3
            later = Succession(Wait(0.2), trace(x, cname))
            sc.play(*((p, later) if order == "probe, class" else (later, p)))
            sc.play(z.animate.shift(UP), run_time=0.1)
            return a
        run(f"8 the centre probe beside Succession(Wait(0.2), {cname} of 0.3 s) [{order}]", b, [cname])
