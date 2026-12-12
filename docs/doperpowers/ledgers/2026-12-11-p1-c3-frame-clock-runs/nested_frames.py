"""Three of the fifth read's cases in the pinned release (C3's ruling of 2026-12-12): each a play, then a 0.1 s
play of a marker (a triangle). Per block: each play's frame count (the frames the renderer adds for it), so
the marker's first frame is the first play's count and the root's end the sum, then per frame the values
named. Squares of side 0.5, filled, no stroke.
- "nested Succession": AnimationGroup(Succession(FadeToColor(VGroup(a, b), GREEN, run_time=3.7, lag_ratio=0.5,
  smooth))) at 30 fps; a at (0, 0), b at (0, 1). Per frame: nothing (the counts are the point).
- "scaled member, two members": AnimationGroup(FadeToColor(VGroup(a, b), GREEN, run_time=0.5, lag_ratio=0.5,
  smooth), Homotopy((x + t, y, z), c, run_time=0.5, linear)) beside Wait(1) at 10 fps; a (-2, -1), b (-1, -1),
  c (0, 0). Per frame: c's centre x.
- "scaled member, one member": AnimationGroup(Homotopy((x + t, y, z), VGroup(a, b), run_time=23/30,
  lag_ratio=0.5, linear)) at 30 fps; a (0, 0), b (0, 1). Per frame: a's and b's centre x.
- "..., rate lambda t: t": the two scaled-member blocks with the Homotopy's rate written `lambda t: t` (the
  fifth read's form; rate_functions.linear clips its input to [0, 1], a lambda does not).
- "rigid carrier": FadeOut(VGroup(a, b), run_time=0.5, lag_ratio=0.2, linear) beside Wait(1) at 10 fps (the
  release's equivalent of InWorld(a, b)); a (0, 0), b (0, 1). Per frame: on or off, each fill opacity.
- "rigid carrier, lag 0.4": the same at lag_ratio 0.4 (the sixth read's finding 1).
- "Succession in a group under 0.5 t": AnimationGroup(Succession(a.animate(run_time=0.5, linear).shift(UP),
  rate_func=lambda t: 0.5 * t)) beside Wait(1) at 10 fps; a at (0, 0). Per frame: a's centre y (the sixth read's
  trunk item).
Run in the pinned release's venv (tests/parity/README.md), from this directory: python -I -B nested_frames.py
(its first line names the release and the interpreter it ran)."""
import os
import sys
import tempfile

import manim
from manim import (Scene, Square, Triangle, VGroup, AnimationGroup, Succession, FadeToColor, FadeOut, Homotopy,
                   Wait, RED, GREEN, UP, rate_functions, tempconfig)

r6 = lambda v: round(float(v), 6)
print(f"manim {manim.__version__}; python {sys.version.split()[0]} at "
      f"{sys.executable.replace(os.path.expanduser('~'), '~', 1)}")
sq = lambda x, y: Square(side_length=0.5, color=RED, fill_opacity=1, stroke_width=0).move_to([x, y, 0])
lin = rate_functions.linear
shift_x = lambda x, y, z, t: (x + t, y, z)


def nested(sc):
    a, b = sq(0, 0), sq(0, 1)
    sc.add(a, b)
    return [AnimationGroup(Succession(FadeToColor(VGroup(a, b), GREEN, run_time=3.7, lag_ratio=0.5,
                                                  rate_func=rate_functions.smooth)))], lambda: ""


def two(sc, lin=lin):
    a, b, c = sq(-2, -1), sq(-1, -1), sq(0, 0)
    sc.add(a, b, c)
    return [AnimationGroup(FadeToColor(VGroup(a, b), GREEN, run_time=0.5, lag_ratio=0.5, rate_func=rate_functions.smooth),
                           Homotopy(shift_x, c, run_time=0.5, rate_func=lin)), Wait(1)], \
        lambda: f"c x {r6(c.get_center()[0])}"


def one(sc, lin=lin):
    a, b = sq(0, 0), sq(0, 1)
    sc.add(a, b)
    return [AnimationGroup(Homotopy(shift_x, VGroup(a, b), run_time=23 / 30, lag_ratio=0.5, rate_func=lin))], \
        lambda: f"a x {r6(a.get_center()[0])} b x {r6(b.get_center()[0])}"


def carrier(sc, lag=0.2):
    a, b = sq(0, 0), sq(0, 1)
    sc.add(a, b)
    return [FadeOut(VGroup(a, b), run_time=0.5, lag_ratio=lag, rate_func=lin), Wait(1)], \
        lambda: " ".join(f"{n} {'on' if m in sc.get_mobject_family_members() else 'off'} {r6(m.get_fill_opacity())}"
                         for n, m in (("a", a), ("b", b)))


def half(sc):
    a = sq(0, 0)
    sc.add(a)
    return [AnimationGroup(Succession(a.animate(run_time=0.5, rate_func=lin).shift(UP), rate_func=lambda t: 0.5 * t)),
            Wait(1)], lambda: f"a y {r6(a.get_center()[1])}"


ident = lambda t: t
for name, make, fps in (("nested Succession", nested, 30), ("scaled member, two members", two, 10),
                        ("scaled member, one member", one, 30),
                        ("scaled member, two members, rate lambda t: t", lambda sc: two(sc, ident), 10),
                        ("scaled member, one member, rate lambda t: t", lambda sc: one(sc, ident), 30),
                        ("rigid carrier", carrier, 10), ("rigid carrier, lag 0.4", lambda sc: carrier(sc, 0.4), 10),
                        ("Succession in a group under 0.5 t", half, 10)):
    rows, counts = [], []

    class S(Scene):
        def construct(self):
            z = Triangle().shift(3 * UP)
            self.add(z)
            items, self.read = make(self)
            self.play(*items)
            counts.append(len(rows))
            self.play(z.animate.shift(UP), run_time=0.1)
            counts.append(len(rows))
    with tempfile.TemporaryDirectory() as media, tempconfig({"frame_rate": fps, "pixel_width": 160,
            "pixel_height": 90, "dry_run": True, "disable_caching": True, "media_dir": media,
            "verbosity": "ERROR", "progress_bar": "none"}):
        sc = S(); r = sc.renderer; orig = r.add_frame

        def add_frame(frame, num_frames=1):
            rows.append(sc.read())
            return orig(frame, num_frames=num_frames)
        r.add_frame = add_frame
        sc.render()
    print(f"{name}: marker start {counts[0]}, root end {counts[1]}")
    if name != "nested Succession":
        for k, row in enumerate(rows):
            print(f"  frame {k}: {row}")
